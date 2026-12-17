"""Layout check for patch day: struct offsets that an ID's description gives, read again on the new build.

The value audit proves where an ID lands. It can't read the description, so a description that says
"dereference once, +0x08 is the row count" stays as it was when the game moves that field: on 1.0.0.3663
`CharacterInfoManager::sInstance` (52) still resolved to the right global while the count moved to +0x28,
and nothing on patch day said so (docs/pitfalls/README.md, PF-001).

This check takes the offsets a description names (`+0x08`, `+8`, `[rcx+0x28]`) and the code that uses the ID
on both builds, and lists each offset the previous build's code used and the new build's code no longer does:

- a data ID: the instructions that load the global (`mov r, [rip+g]` or `lea r, [rip+g]`), then the memory
  operands based on that register in the next instructions, until the register is overwritten;
- a function ID: the memory operands in the function (stack operands left out);
- a code ID: the same, in the function the site is in.

An offset the old code never used (a position in a function, a slot number written as an offset) is not
looked at. A description that already names the new build ("On 1.0.0.3663 ...") counts as re-read for it.
"""

from __future__ import annotations

import re
from collections import Counter
from dataclasses import dataclass

from . import pe

# `+0x28`, `+ 0x28`, `+8`: what the descriptions write for a field of a struct or an object.
_OFFSET = re.compile(r"\+\s?(0x[0-9A-Fa-f]+|[0-9]+)(?![0-9A-Za-z_.])")
# How far after the load of a global its fields are looked for, in instructions.
WINDOW = 16
# A data ID's offset also counts as moved when at least 4 loads used it and fewer than a quarter as many (as a
# share of all loads) use it on the new build.
DROP = 4
STACK = ("rsp", "esp", "rbp", "ebp", "rip")


@dataclass
class Drift:
    id: int
    name: str
    kind: str
    gone: list[int]                     # offsets from the description the old code used and the new one doesn't
    users: tuple[int, int]              # readers (data) or 1 (function, code) on the old and the new build
    evidence: str


def offsets(description: str) -> list[int]:
    """The struct offsets a description names, in order, each once. Zero is left out (every load reads +0)."""
    out: list[int] = []
    for m in _OFFSET.finditer(description):
        t = m.group(1)
        v = int(t, 16) if t.lower().startswith("0x") else int(t)
        if 0 < v < 0x100000 and v not in out:
            out.append(v)
    return out


def names_build(description: str, build: str) -> bool:
    """The description already says something about `build` (written after someone re-read it there).
    "not re-checked on <build>" doesn't count: it says the opposite."""
    description = re.sub(r"(?i)\bnot (?:yet )?re-?checked on (?:[0-9]+\.)*[0-9]+", "", description)
    if build in description:
        return True
    short = build.rsplit(".", 1)[-1]  # "3663" for "1.0.0.3663", as the descriptions often write it
    return (short.isdigit() and len(short) >= 3
            and re.search(rf"(?<![0-9A-Fa-fx]){short}(?![0-9A-Fa-f])", description) is not None)


def contract_offsets(sym) -> list[int]:
    """The struct offsets an ID's structured `contract` names (docs/reference/FORMAT.md), as numbers."""
    c = getattr(sym, "contract", None) or {}
    return [int(o, 16) for o in c.get("offsets", []) if isinstance(o, str)]


def _mem(insn):
    """(base register name, displacement) of each memory operand of `insn`."""
    import capstone.x86 as x86

    for op in insn.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base:
            yield insn.reg_name(op.mem.base), op.mem.disp


def _writes(insn, reg: str) -> bool:
    try:
        _, written = insn.regs_access()
    except Exception:  # capstone without detail for this instruction
        return False
    return any(_family(insn.reg_name(r)) == _family(reg) for r in written)


def _family(reg: str) -> str:
    """rax, eax, ax and al are one register; r8, r8d, r8w and r8b too."""
    reg = reg.lower()
    if reg[0] == "r" and reg[1:2].isdigit():
        return reg.rstrip("dwb")
    return _LEGACY.get(reg, reg)


_LEGACY = {r: f for f, names in {
    "rax": "rax eax ax al ah", "rbx": "rbx ebx bx bl bh", "rcx": "rcx ecx cx cl ch", "rdx": "rdx edx dx dl dh",
    "rsi": "rsi esi si sil", "rdi": "rdi edi di dil", "rsp": "rsp esp sp spl", "rbp": "rbp ebp bp bpl"}.items()
    for r in names.split()}


def field_reads(md, img: pe.Image, value: int, refs: list[tuple[int, int, int, bool]]) -> tuple[Counter, int]:
    """For a global at `value`: how many of the instructions that load it are followed by a read or write of
    each field offset off the loaded register, and how many such loads there are."""
    from .match import rip_target

    seen: Counter = Counter()
    loads = 0
    for at, _off, length, branch in refs:
        if branch:
            continue
        insn = next(md.disasm(img.data[at:at + 15], at, 1), None)
        if insn is None or rip_target(insn) != value or insn.mnemonic not in ("mov", "lea") or not insn.operands:
            continue
        import capstone.x86 as x86

        dst = insn.operands[0]
        if dst.type != x86.X86_OP_REG:
            continue
        reg = insn.reg_name(dst.reg)
        loads += 1
        used: set[int] = set()
        nxt = at + insn.size
        for x in md.disasm(img.data[nxt:nxt + 15 * WINDOW], nxt, WINDOW):
            for base, disp in _mem(x):
                if _family(base) == _family(reg) and disp > 0:
                    used.add(disp)
            if _writes(x, reg) or x.mnemonic in ("ret", "jmp", "call"):
                break
        seen.update(used)
    return seen, loads


def _moved(a: Counter, na: int, b: Counter, nb: int) -> str:
    """For a global's object: the fields most of its readers use, when most of them are gone on the new build.
    Says nothing when fewer than two fields qualify (too little to tell a layout change from a code change)."""
    def top(c: Counter, n: int) -> list[int]:
        return [d for d, k in c.most_common() if k >= max(2, n // 20)]

    old, new = top(a, na), top(b, nb)
    lost = [d for d in old if not b[d]]
    if len(old) < 2 or len(lost) * 2 <= len(old):
        return ""
    show = lambda ds: ", ".join(f"+0x{d:X}" for d in ds)  # noqa: E731
    return f"the fields most loads of it read moved: {show(old)} on the old build, {show(new) or 'none'} now"


def _start(view, kind: str, v: int) -> int | None:
    """Where the function a function or code ID is (in) starts, past the protector's entry thunks."""
    return view.entry(v) if kind == "function" else view.funcs.containing(v)


def _function_reads(md, view, start: int) -> Counter | None:
    """The non-stack memory displacements in the function at `start`."""
    from .match import instructions

    seen: Counter = Counter()
    for insn in instructions(md, view.img, view.funcs, start):
        for base, disp in _mem(insn):
            if base not in STACK and disp > 0:
                seen[disp] += 1
    return seen


def check(db, values: dict[int, int], prev, old_view, new_view, build: str, skip: set[int] = frozenset(),
          log=None, shared=None) -> list[Drift]:
    """Every ID with a value on both builds whose description gives struct offsets: the offsets the old code
    used and the new code doesn't. `skip`: IDs the audit already flagged (they get looked at anyway)."""
    from .pack import cached_references
    from .request import _disassembler

    md = _disassembler()
    ids = db.by_id()
    todo = []
    for sid in sorted(values):
        sym = ids.get(sid)
        if sym is None or sid in skip or sid not in prev.values or sym.kind not in ("data", "function", "code"):
            continue
        offs = sorted(set(offsets(sym.description or "")) | set(contract_offsets(sym)))
        if offs and build not in (sym.rechecked_builds or []) and not names_build(sym.description or "", build):
            todo.append((sid, sym, offs))
    old_data = {prev.values[sid].value for sid, sym, _ in todo if sym.kind == "data"}
    new_data = {values[sid] for sid, sym, _ in todo if sym.kind == "data"}
    old_cache = shared.refs_cache(old_view.img) if shared is not None and hasattr(shared, "refs_cache") else None
    new_cache = shared.refs_cache(new_view.img) if shared is not None and hasattr(shared, "refs_cache") else None
    old_refs = cached_references(md, old_view.img, old_data, old_cache) if old_data else {}
    new_refs = cached_references(md, new_view.img, new_data, new_cache) if new_data else {}
    old_fr = old_view.funcs.__dict__.setdefault("layout_field_reads", {}) if shared is not None else None
    new_fr = new_view.funcs.__dict__.setdefault("layout_field_reads", {}) if shared is not None else None
    old_fn = old_view.funcs.__dict__.setdefault("layout_func_reads", {}) if shared is not None else None
    new_fn = new_view.funcs.__dict__.setdefault("layout_func_reads", {}) if shared is not None else None
    out: list[Drift] = []
    for sid, sym, offs in todo:
        ov, nv = prev.values[sid].value, values[sid]
        if sym.kind == "data":
            if old_fr is not None and ov in old_fr:
                a, na = old_fr[ov]
            else:
                a, na = field_reads(md, old_view.img, ov, old_refs.get(ov, []))
                if old_fr is not None:
                    old_fr[ov] = (a, na)
            if new_fr is not None and nv in new_fr:
                b, nb = new_fr[nv]
            else:
                b, nb = field_reads(md, new_view.img, nv, new_refs.get(nv, []))
                if new_fr is not None:
                    new_fr[nv] = (b, nb)
            if not na or not nb:
                continue
            gone = [d for d in offs if a[d] and (not b[d] or (a[d] >= 4 and b[d] * DROP * na < a[d] * nb))]
            ev = ", ".join(f"+0x{d:X} after {a[d]} of {na} loads, now {b[d]} of {nb}" for d in gone)
            moved = _moved(a, na, b, nb)
            if moved:
                ev = "; ".join(x for x in (ev, moved) if x)
                gone = gone or [0]
            users = (na, nb)
        else:
            fa, fb = _start(old_view, sym.kind, ov), _start(new_view, sym.kind, nv)
            if fa is None or fb is None or old_view.body(fa) == new_view.body(fb):
                continue  # the same code: nothing it reads can have moved
            if old_fn is not None and fa in old_fn:
                a = old_fn[fa]
            else:
                a = _function_reads(md, old_view, fa)
                if old_fn is not None:
                    old_fn[fa] = a
            if new_fn is not None and fb in new_fn:
                b = new_fn[fb]
            else:
                b = _function_reads(md, new_view, fb)
                if new_fn is not None:
                    new_fn[fb] = b
            if a is None or b is None:
                continue
            gone = [d for d in offs if a[d] and not b[d]]
            ev = ", ".join(f"+0x{d:X} read {a[d]} times by the old function, not by the new one" for d in gone)
            users = (1, 1)
        if gone:
            out.append(Drift(sid, sym.name, sym.kind, gone, users, ev))
            if log:
                log(f"  layout {sid:>6} {sym.name:<48} {ev}")
    return out
