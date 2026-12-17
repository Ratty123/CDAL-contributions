const LUA_KEYWORDS = new Set([
  "and",
  "break",
  "do",
  "else",
  "elseif",
  "end",
  "for",
  "function",
  "goto",
  "if",
  "in",
  "local",
  "not",
  "or",
  "repeat",
  "return",
  "then",
  "until",
  "while",
]);

const LUA_CONSTANTS = new Set(["true", "false", "nil"]);

const LUA_GLOBALS = new Set([
  "bsx",
  "game",
  "cdal",
  "config",
  "math",
  "string",
  "table",
  "bit",
  "coroutine",
  "os",
  "io",
  "tostring",
  "tonumber",
  "pairs",
  "ipairs",
  "next",
  "type",
  "pcall",
  "xpcall",
  "select",
  "assert",
  "error",
  "require",
  "print",
  "unpack",
  "_G",
]);

function escapeHtml(text: string): string {
  return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function span(cls: string, raw: string): string {
  return `<span class="${cls}">${escapeHtml(raw)}</span>`;
}

function matchLongBracket(text: string, idx: number): number {
  if (text[idx] !== "[") return -1;
  let eq = 0;
  let j = idx + 1;
  while (j < text.length && text[j] === "=") {
    eq++;
    j++;
  }
  if (j < text.length && text[j] === "[") return eq;
  return -1;
}

function findLongBracketEnd(text: string, openIdx: number, eq: number): number {
  let j = openIdx + 2 + eq;
  const closeSuffix = "=".repeat(eq) + "]";
  while (j < text.length) {
    if (text[j] === "]" && text.startsWith(closeSuffix, j + 1)) {
      return j + 1 + closeSuffix.length;
    }
    j++;
  }
  return text.length;
}

function findQuotedEnd(text: string, start: number, quote: string): number {
  let j = start + 1;
  while (j < text.length) {
    const ch = text[j];
    if (ch === "\\") {
      j += 2;
      continue;
    }
    if (ch === "\n") return j;
    if (ch === quote) return j + 1;
    j++;
  }
  return text.length;
}

function isIdentStart(ch: string): boolean {
  return (ch >= "a" && ch <= "z") || (ch >= "A" && ch <= "Z") || ch === "_";
}

function isIdentPart(ch: string): boolean {
  return isIdentStart(ch) || (ch >= "0" && ch <= "9");
}

function isDigit(ch: string): boolean {
  return ch >= "0" && ch <= "9";
}

function isHex(ch: string): boolean {
  return isDigit(ch) || (ch >= "a" && ch <= "f") || (ch >= "A" && ch <= "F");
}

export function highlightLua(text: string): string {
  let out = "";
  let i = 0;
  let afterDot = false;
  const n = text.length;

  while (i < n) {
    const ch = text[i];

    // Comments: --[[ ... ]] or -- ...
    if (ch === "-" && text[i + 1] === "-") {
      afterDot = false;
      const eq = matchLongBracket(text, i + 2);
      if (eq >= 0) {
        const end = findLongBracketEnd(text, i + 2, eq);
        out += span("tok-com", text.slice(i, end));
        i = end;
      } else {
        const nl = text.indexOf("\n", i);
        const end = nl < 0 ? n : nl;
        out += span("tok-com", text.slice(i, end));
        i = end;
      }
      continue;
    }

    // Long strings [[ ... ]] or [=[ ... ]=]
    if (ch === "[") {
      const eq = matchLongBracket(text, i);
      if (eq >= 0) {
        afterDot = false;
        const end = findLongBracketEnd(text, i, eq);
        out += span("tok-str", text.slice(i, end));
        i = end;
        continue;
      }
    }

    // Quoted strings
    if (ch === '"' || ch === "'") {
      afterDot = false;
      const end = findQuotedEnd(text, i, ch);
      out += span("tok-str", text.slice(i, end));
      i = end;
      continue;
    }

    // Numbers
    if (isDigit(ch) || (ch === "." && isDigit(text[i + 1] ?? ""))) {
      afterDot = false;
      let j = i;
      if (ch === "0" && (text[j + 1] === "x" || text[j + 1] === "X")) {
        j += 2;
        while (j < n && isHex(text[j])) j++;
        if (text[j] === ".") {
          j++;
          while (j < n && isHex(text[j])) j++;
        }
        if (text[j] === "p" || text[j] === "P") {
          j++;
          if (text[j] === "+" || text[j] === "-") j++;
          while (j < n && isDigit(text[j])) j++;
        }
      } else {
        while (j < n && isDigit(text[j])) j++;
        if (text[j] === "." && isDigit(text[j + 1] ?? "")) {
          j++;
          while (j < n && isDigit(text[j])) j++;
        } else if (text[j] === ".") {
          j++;
          while (j < n && isDigit(text[j])) j++;
        }
        if (text[j] === "e" || text[j] === "E") {
          j++;
          if (text[j] === "+" || text[j] === "-") j++;
          while (j < n && isDigit(text[j])) j++;
        }
      }
      out += span("tok-num", text.slice(i, j));
      i = j;
      continue;
    }

    // Identifiers & keywords
    if (isIdentStart(ch)) {
      let j = i + 1;
      while (j < n && isIdentPart(text[j])) j++;
      const word = text.slice(i, j);
      let k = j;
      while (k < n && (text[k] === " " || text[k] === "\t")) k++;
      const nextCh = text[k];
      const isCall = nextCh === "(" || nextCh === '"' || nextCh === "'" || nextCh === "{";

      if (LUA_KEYWORDS.has(word)) {
        out += span("tok-kw", word);
      } else if (LUA_CONSTANTS.has(word)) {
        out += span("tok-const", word);
      } else if (!afterDot && LUA_GLOBALS.has(word)) {
        out += span("tok-global", word);
      } else if (isCall) {
        out += span("tok-fn", word);
      } else if (afterDot) {
        out += span("tok-prop", word);
      } else {
        out += escapeHtml(word);
      }
      afterDot = false;
      i = j;
      continue;
    }

    // Whitespace preserves punctuation dot state? No: a newline ends dot chain, inline spaces keep it
    if (ch === " " || ch === "\t" || ch === "\r" || ch === "\n") {
      if (ch === "\n") afterDot = false;
      out += ch;
      i++;
      continue;
    }

    // Multi-char operators
    const two = text.slice(i, i + 2);
    const three = text.slice(i, i + 3);
    if (three === "...") {
      afterDot = false;
      out += span("tok-op", three);
      i += 3;
      continue;
    }
    if (two === ".." || two === "==" || two === "~=" || two === "<=" || two === ">=" || two === "::") {
      afterDot = false;
      out += span("tok-op", two);
      i += 2;
      continue;
    }

    if (ch === "." || ch === ":") {
      afterDot = true;
      out += span("tok-op", ch);
      i++;
      continue;
    }

    afterDot = false;
    if ("+-*/%^#=<>(){}[],;".includes(ch)) {
      out += span("tok-op", ch);
    } else {
      out += escapeHtml(ch);
    }
    i++;
  }
  return out;
}

export function highlightJson(text: string): string {
  let out = "";
  let i = 0;
  const n = text.length;
  while (i < n) {
    const ch = text[i];
    if (ch === '"') {
      const end = findQuotedEnd(text, i, '"');
      const raw = text.slice(i, end);
      let k = end;
      while (k < n && (text[k] === " " || text[k] === "\t")) k++;
      const cls = text[k] === ":" ? "tok-prop" : "tok-str";
      out += span(cls, raw);
      i = end;
      continue;
    }
    if (ch === "-" && isDigit(text[i + 1] ?? "") || isDigit(ch)) {
      let j = i + (ch === "-" ? 1 : 0);
      while (j < n && (isDigit(text[j]) || ".eE+-".includes(text[j]))) j++;
      out += span("tok-num", text.slice(i, j));
      i = j;
      continue;
    }
    if (isIdentStart(ch)) {
      let j = i + 1;
      while (j < n && isIdentPart(text[j])) j++;
      const word = text.slice(i, j);
      if (word === "true" || word === "false" || word === "null") {
        out += span("tok-const", word);
      } else {
        out += escapeHtml(word);
      }
      i = j;
      continue;
    }
    if ("{}[]:,".includes(ch)) {
      out += span("tok-op", ch);
    } else {
      out += escapeHtml(ch);
    }
    i++;
  }
  return out;
}

export function highlightIni(text: string): string {
  const lines = text.split("\n");
  return lines
    .map((line) => {
      const trimmed = line.trimStart();
      const lead = line.slice(0, line.length - trimmed.length);
      if (trimmed.startsWith(";") || trimmed.startsWith("#")) {
        return escapeHtml(lead) + span("tok-com", trimmed);
      }
      if (trimmed.startsWith("[")) {
        const close = trimmed.indexOf("]");
        if (close > 0) {
          return (
            escapeHtml(lead) +
            span("tok-kw", trimmed.slice(0, close + 1)) +
            escapeHtml(trimmed.slice(close + 1))
          );
        }
      }
      const eq = trimmed.indexOf("=");
      if (eq > 0) {
        const key = trimmed.slice(0, eq);
        const val = trimmed.slice(eq + 1);
        const vTrim = val.trim();
        let renderedVal = escapeHtml(val);
        if (/^-?\d+(\.\d+)?$/.test(vTrim)) {
          renderedVal = span("tok-num", val);
        } else if (vTrim === "true" || vTrim === "false") {
          renderedVal = span("tok-const", val);
        } else if (vTrim.length > 0) {
          renderedVal = span("tok-str", val);
        }
        return escapeHtml(lead) + span("tok-prop", key) + span("tok-op", "=") + renderedVal;
      }
      return escapeHtml(line);
    })
    .join("\n");
}

export function highlightLog(text: string): string {
  const tokenRe =
    /(\b\d{4}-\d{2}-\d{2}[ T]\d{2}:\d{2}:\d{2}(?:\.\d+)?Z?\b|\[\d{2}:\d{2}:\d{2}(?:\.\d+)?\]|\b(?:ERROR|FATAL|FAIL|FAILED|REFUSED|CRASH)\b|\b(?:WARN|WARNING|OFF)\b|\b(?:OK|READY|PASS|PASSED)\b|\bINFO\b|0x[0-9a-fA-F]+\b)/g;
  return text
    .split("\n")
    .map((line) => {
      let out = "";
      let last = 0;
      tokenRe.lastIndex = 0;
      let m: RegExpExecArray | null;
      while ((m = tokenRe.exec(line)) !== null) {
        if (m.index > last) out += escapeHtml(line.slice(last, m.index));
        const tok = m[0];
        let cls = "tok-com";
        if (tok.startsWith("0x") || tok.startsWith("0X")) cls = "tok-num";
        else if (/^(?:ERROR|FATAL|FAIL|FAILED|REFUSED|CRASH)$/.test(tok)) cls = "tok-err";
        else if (/^(?:WARN|WARNING|OFF)$/.test(tok)) cls = "tok-warn";
        else if (/^(?:OK|READY|PASS|PASSED)$/.test(tok)) cls = "tok-ok";
        else if (tok === "INFO") cls = "tok-global";
        out += span(cls, tok);
        last = m.index + tok.length;
      }
      if (last < line.length) out += escapeHtml(line.slice(last));
      return out;
    })
    .join("\n");
}

export function highlightCode(text: string, relPath: string): string {
  const lower = relPath.toLowerCase();
  if (lower.endsWith(".lua")) return highlightLua(text);
  if (lower.endsWith(".json")) return highlightJson(text);
  if (lower.endsWith(".ini") || lower.endsWith(".cfg") || lower.endsWith(".toml")) return highlightIni(text);
  if (lower.endsWith(".log")) return highlightLog(text);
  return escapeHtml(text);
}

/** Splits highlighted HTML into per-line fragments while balancing any multiline <span class="..."> tokens. */
export function highlightCodeLines(text: string, relPath: string): string[] {
  const html = highlightCode(text.replace(/\r\n?/g, "\n"), relPath);
  const raw = html.split("\n");
  const out: string[] = [];
  let openTag = "";
  for (const line of raw) {
    const cur = openTag ? `${openTag}${line}` : line;
    const opens = cur.match(/<span class="[^"]+">/g) ?? [];
    const closes = cur.match(/<\/span>/g) ?? [];
    if (opens.length > closes.length) {
      openTag = opens[opens.length - 1];
      out.push(`${cur}</span>`);
    } else {
      openTag = "";
      out.push(cur);
    }
  }
  return out;
}

/**
 * Simple two-space Lua formatter: strips comments/strings before tracking
 * block openers (`function`, `then`, `do`, `repeat`, `{`) and closers (`end`, `until`, `else`, `elseif`, `}`).
 */
export function formatLua(src: string): string {
  const normalized = src.replace(/\r\n?/g, "\n");
  const lines = normalized.split("\n");
  const out: string[] = [];
  let indent = 0;
  let inLongEq = -1;

  for (let idx = 0; idx < lines.length; idx++) {
    const rawLine = lines[idx];
    if (inLongEq >= 0) {
      out.push(rawLine.replace(/[ \t]+$/, ""));
      const closeMarker = "]" + "=".repeat(inLongEq) + "]";
      const pos = rawLine.indexOf(closeMarker);
      if (pos >= 0) {
        inLongEq = -1;
      }
      continue;
    }

    const stripped = rawLine.trim();
    if (!stripped) {
      out.push("");
      continue;
    }

    // Tokenize stripped line for block depth tracking.
    const tokens: string[] = [];
    let i = 0;
    const len = stripped.length;
    while (i < len) {
      const ch = stripped[i];
      if (ch === "-" && stripped[i + 1] === "-") {
        const eq = matchLongBracket(stripped, i + 2);
        if (eq >= 0) {
          const closePos = stripped.indexOf("]" + "=".repeat(eq) + "]", i + 4 + eq);
          if (closePos < 0) {
            inLongEq = eq;
          } else {
            i = closePos + 2 + eq;
            continue;
          }
        }
        break;
      }
      if (ch === "[") {
        const eq = matchLongBracket(stripped, i);
        if (eq >= 0) {
          const closePos = stripped.indexOf("]" + "=".repeat(eq) + "]", i + 2 + eq);
          if (closePos < 0) {
            inLongEq = eq;
            break;
          }
          i = closePos + 2 + eq;
          continue;
        }
      }
      if (ch === '"' || ch === "'") {
        i = findQuotedEnd(stripped, i, ch);
        continue;
      }
      if (isIdentStart(ch)) {
        let j = i + 1;
        while (j < len && isIdentPart(stripped[j])) j++;
        tokens.push(stripped.slice(i, j));
        i = j;
        continue;
      }
      if (ch === "{" || ch === "}") {
        tokens.push(ch);
      }
      i++;
    }

    let preClose = 0;
    const first = tokens[0];
    if (first === "end" || first === "until" || first === "else" || first === "elseif" || first === "}") {
      preClose = 1;
    }
    const lineIndent = Math.max(0, indent - preClose);
    out.push("  ".repeat(lineIndent) + stripped);

    let delta = 0;
    for (const tok of tokens) {
      if (tok === "function" || tok === "then" || tok === "do" || tok === "repeat" || tok === "{") {
        delta++;
      } else if (tok === "end" || tok === "until" || tok === "}") {
        delta--;
      } else if (tok === "elseif") {
        // `elseif ... then` closes the preceding `if`/`elseif` branch; `then` adds +1 back.
        delta--;
      }
    }
    indent = Math.max(0, indent + delta);
  }

  while (out.length > 0 && out[out.length - 1] === "") {
    out.pop();
  }
  return out.length ? out.join("\n") + "\n" : "";
}

export function formatJson(src: string): string {
  const parsed = JSON.parse(src);
  return JSON.stringify(parsed, null, 2) + "\n";
}
