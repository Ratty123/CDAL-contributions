// cdal-dump: copies the running game's main module out of memory into a file
// that static tools (cdal resolve, IDA, Ghidra) can read. Denuvo-protected code
// is only fully present in memory, so this is the input for a new game build.
//
//   cdal-dump                         dump CrimsonDesert.exe, wait for it if not running
//   cdal-dump --process Foo.exe       another process name
//   cdal-dump --pid 1234 -o out.cddump
//   cdal-dump --delay 45              seconds to wait after the process appears
//   cdal-dump --verify-disk CrimsonDesert.exe [--canary RVA ...] [--timeout 300]
//             [--dump-if-diff out.cddump] [--json verify.json]
//                                     compare the running game with the exe on disk; dump only if they differ
//
// The output keeps loaded layout: every section's file offset equals its RVA,
// and ImageBase is set to where the module was loaded.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include <cdal/cdal.hpp>
#include "mapped_dump.hpp"
#include "verify_disk.hpp"

#include <psapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

struct Args {
    std::wstring process = L"CrimsonDesert.exe";
    DWORD pid = 0;
    std::wstring out;
    int delay = -1;  // -1: 30 s if we had to wait for the process, else 0
    std::wstring verify_disk;   // --verify-disk: the exe on disk to compare with
    std::vector<std::uint32_t> canaries;
    int timeout = 300;
    std::wstring dump_if_diff;  // where --verify-disk writes the dump when memory and disk differ
    std::wstring json;
};

void usage() {
    std::fwprintf(stderr,
                  L"usage: cdal-dump [--process NAME.exe | --pid N] [-o FILE] [--delay SECONDS]\n"
                  L"       cdal-dump [--process NAME.exe | --pid N] --verify-disk DISK.exe [--canary HEX-RVA...]\n"
                  L"                 [--timeout SECONDS] [--dump-if-diff FILE.cddump] [--json FILE.json]\n"
                  L"Dumps the main module of a running process in loaded layout. With --verify-disk, compares its\n"
                  L"PE header and every .pdata code page with DISK.exe instead, and dumps only when they differ.\n");
}

bool parse(int argc, wchar_t** argv, Args& a) {
    for (int i = 1; i < argc; ++i) {
        std::wstring k = argv[i];
        auto next = [&]() -> const wchar_t* { return i + 1 < argc ? argv[++i] : nullptr; };
        const wchar_t* v = nullptr;
        if (k == L"--process" && (v = next())) a.process = v;
        else if (k == L"--pid" && (v = next())) a.pid = static_cast<DWORD>(std::wcstoul(v, nullptr, 10));
        else if ((k == L"-o" || k == L"--out") && (v = next())) a.out = v;
        else if (k == L"--delay" && (v = next())) a.delay = static_cast<int>(std::wcstol(v, nullptr, 10));
        else if (k == L"--verify-disk" && (v = next())) a.verify_disk = v;
        else if (k == L"--timeout" && (v = next())) a.timeout = static_cast<int>(std::wcstol(v, nullptr, 10));
        else if (k == L"--dump-if-diff" && (v = next())) a.dump_if_diff = v;
        else if (k == L"--json" && (v = next())) a.json = v;
        else if (k == L"--canary" && i + 1 < argc) {
            // One or more RVAs in hex (0x optional), up to the next option.
            while (i + 1 < argc && argv[i + 1][0] != L'-') {
                wchar_t* end = nullptr;
                const unsigned long rva = std::wcstoul(argv[++i], &end, 16);
                if (!end || *end) return false;
                a.canaries.push_back(static_cast<std::uint32_t>(rva));
            }
        } else return false;
    }
    return true;
}

DWORD find_process(const std::wstring& name) {
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof pe;
    DWORD pid = 0;
    for (BOOL ok = ::Process32FirstW(snap, &pe); ok; ok = ::Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, name.c_str()) == 0) {
            pid = pe.th32ProcessID;
            break;
        }
    }
    ::CloseHandle(snap);
    return pid;
}

std::wstring win32_error_text(DWORD err) {
    wchar_t* buf = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD n = ::FormatMessageW(flags, nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::wstring msg;
    if (n && buf) {
        msg.assign(buf, n);
        while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) msg.pop_back();
    }
    if (buf) ::LocalFree(buf);
    return msg;
}

bool main_module_psapi(HANDLE proc, std::uintptr_t& base, std::size_t& size, std::wstring& name, DWORD& last_err) {
    for (int attempt = 0; attempt < 15; ++attempt) {
        HMODULE mod = nullptr;
        DWORD needed = 0;
        if (::EnumProcessModulesEx(proc, &mod, sizeof mod, &needed, LIST_MODULES_ALL) && mod) {
            MODULEINFO mi{};
            if (::GetModuleInformation(proc, mod, &mi, sizeof mi)) {
                base = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
                size = static_cast<std::size_t>(mi.SizeOfImage);
                wchar_t buf[MAX_PATH]{};
                const DWORD len = ::GetModuleBaseNameW(proc, mod, buf, MAX_PATH);
                name = len ? std::wstring(buf, len) : L"main";
                return true;
            }
        }
        last_err = ::GetLastError();
        if (last_err != ERROR_PARTIAL_COPY && last_err != ERROR_BAD_LENGTH && last_err != ERROR_ACCESS_DENIED)
            break;
        ::Sleep(100);
    }
    return false;
}

bool main_module(HANDLE proc, DWORD pid, std::uintptr_t& base, std::size_t& size, std::wstring& name, DWORD& last_err) {
    // TH32CS_SNAPMODULE routinely returns ERROR_BAD_LENGTH or ERROR_PARTIAL_COPY while a newly started
    // process is still initializing its loader/protector tables; retry before falling back to PSAPI.
    for (int attempt = 0; attempt < 30; ++attempt) {
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me{};
            me.dwSize = sizeof me;
            const bool ok = ::Module32FirstW(snap, &me) != FALSE;  // the first module is the executable
            last_err = ok ? ERROR_SUCCESS : ::GetLastError();
            if (ok) {
                base = reinterpret_cast<std::uintptr_t>(me.modBaseAddr);
                size = me.modBaseSize;
                name = me.szModule;
            }
            ::CloseHandle(snap);
            if (ok) return true;
        } else {
            last_err = ::GetLastError();
        }
        if (last_err != ERROR_BAD_LENGTH && last_err != ERROR_PARTIAL_COPY && last_err != ERROR_ACCESS_DENIED)
            break;
        ::Sleep(100);
    }
    return main_module_psapi(proc, base, size, name, last_err);
}

bool write_file(const std::wstring& path, const void* data, std::size_t n) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    const bool ok = std::fwrite(data, 1, n, f) == n;
    return std::fclose(f) == 0 && ok;
}

// --verify-disk: the header and .pdata pages of the running module against the exe on disk. Exit 0 when the
// check finished (dumped or not), 1 when it could not (unreadable pages, a dump that failed).
int verify(const Args& a, HANDLE proc, std::uintptr_t base, std::size_t size) {
    std::vector<std::uint8_t> disk;
    std::string err;
    if (!cdal_pe::load_image(std::filesystem::path(a.verify_disk), disk, err)) {
        std::fwprintf(stderr, L"%ls: %hs\n", a.verify_disk.c_str(), err.c_str());
        return 1;
    }
    cdal_dump::VerifyOptions opt;
    opt.canaries = a.canaries;
    opt.timeout = std::chrono::milliseconds(static_cast<long long>(a.timeout > 0 ? a.timeout : 0) * 1000);
    if (!a.canaries.empty())
        std::fwprintf(stderr, L"waiting up to %d s for %zu canary RVAs to settle\n", a.timeout, a.canaries.size());
    const auto r = cdal_dump::verify_disk(proc, base, std::move(disk), opt);
    std::wprintf(L"header       %ls (memory 0x%08X/0x%X early, 0x%08X/0x%X late; disk 0x%08X/0x%X)\n",
                 r.header_match ? L"matches disk" : L"DIFFERS from disk", r.early.pe_timestamp, r.early.size_of_image,
                 r.late.pe_timestamp, r.late.size_of_image, r.disk.pe_timestamp, r.disk.size_of_image);
    std::wprintf(L"code pages   %zu of %zu .pdata pages differ, %zu unreadable (compared in %.2f s)\n",
                 r.pdata_pages_diff, r.pdata_pages_total, r.unreadable_pages, r.diff_s);
    if (!r.canaries_ready) std::wprintf(L"canaries     not settled after %d s\n", a.timeout);
    bool dumped = false;
    int rc = 0;
    if (r.needs_dump()) {
        if (a.dump_if_diff.empty()) {
            std::wprintf(L"dump         needed (memory differs from disk); pass --dump-if-diff FILE to write one\n");
        } else {
            std::vector<std::uint8_t> img;
            std::size_t unreadable = 0;
            if (!cdal_dump::read_image(proc, base, size, img, unreadable) || !cdal_dump::fix_headers(img, base)) {
                std::fwprintf(stderr, L"memory differs from disk, but the image could not be dumped (%zu unreadable "
                                      L"pages)\n", unreadable);
                rc = 1;
            } else if (!write_file(a.dump_if_diff, img.data(), img.size())) {
                std::fwprintf(stderr, L"cannot write %ls\n", a.dump_if_diff.c_str());
                rc = 1;
            } else {
                dumped = true;
                std::wprintf(L"wrote        %ls (%zu MB)\n", a.dump_if_diff.c_str(), img.size() >> 20);
            }
        }
    } else if (r.unreadable_pages) {
        std::fwprintf(stderr, L"%zu .pdata pages could not be read: memory was not fully checked\n", r.unreadable_pages);
        rc = 1;
    } else {
        std::wprintf(L"dump         not needed: memory matches %ls\n", a.verify_disk.c_str());
    }
    if (!a.json.empty()) {
        const std::string doc = cdal_dump::verify_json(r, dumped);
        if (!write_file(a.json, doc.data(), doc.size())) {
            std::fwprintf(stderr, L"cannot write %ls\n", a.json.c_str());
            rc = 1;
        }
    }
    return rc;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Args a;
    if (!parse(argc, argv, a)) {
        usage();
        return 2;
    }

    bool waited = false;
    DWORD pid = a.pid;
    if (!pid) {
        pid = find_process(a.process);
        if (!pid) std::fwprintf(stderr, L"waiting for %ls to start...\n", a.process.c_str());
        while (!pid) {
            ::Sleep(1000);
            pid = find_process(a.process);
            waited = true;
        }
    }
    // --verify-disk waits for its canaries instead of a fixed delay.
    const int delay = a.delay >= 0 ? a.delay : (waited && a.verify_disk.empty() ? 30 : 0);
    if (delay > 0) {
        std::fwprintf(stderr, L"process %lu found; waiting %d s for it to finish starting\n", pid, delay);
        ::Sleep(static_cast<DWORD>(delay) * 1000);
    }

    HANDLE proc = nullptr;
    DWORD open_err = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 15; ++attempt) {
        proc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (proc) break;
        open_err = ::GetLastError();
        if (open_err != ERROR_ACCESS_DENIED && open_err != ERROR_PARTIAL_COPY) break;
        ::Sleep(200);
    }
    if (!proc) {
        const auto txt = win32_error_text(open_err);
        std::fwprintf(stderr, L"OpenProcess(%lu) failed: error %lu%ls%ls\n", pid, open_err,
                      txt.empty() ? L"" : L" (", txt.empty() ? L"" : (txt + L")").c_str());
        return 1;
    }
    std::uintptr_t base = 0;
    std::size_t size = 0;
    std::wstring modname;
    DWORD mod_err = ERROR_SUCCESS;
    if (!main_module(proc, pid, base, size, modname, mod_err)) {
        const auto txt = win32_error_text(mod_err);
        std::fwprintf(stderr, L"cannot list modules of process %lu: error %lu%ls%ls\n", pid, mod_err,
                      txt.empty() ? L"" : L" (", txt.empty() ? L"" : (txt + L")").c_str());
        ::CloseHandle(proc);
        return 1;
    }

    if (!a.verify_disk.empty()) {
        const int rc = verify(a, proc, base, size);
        ::CloseHandle(proc);
        return rc;
    }

    std::vector<std::uint8_t> img;
    std::size_t unreadable = 0;
    const bool complete = cdal_dump::read_image(proc, base, size, img, unreadable);
    ::CloseHandle(proc);
    if (!complete) {
        std::fwprintf(stderr, L"incomplete image: %zu unreadable pages of %zu; no dump written. Use a resolver JSON report.\n",
                      unreadable, (size + cdal_dump::page_size - 1) / cdal_dump::page_size);
        return 1;
    }

    std::string err;
    auto parsed = cdal::Image::from_mapped(img.data(), img.size(), &err);
    if (!parsed) {
        std::fwprintf(stderr, L"module header is not a valid PE32+ image: %hs\n", err.c_str());
        return 1;
    }
    if (!cdal_dump::fix_headers(img, base)) {
        std::fwprintf(stderr, L"could not rewrite section headers\n");
        return 1;
    }

    wchar_t name[64];
    std::swprintf(name, 64, L"%08X-%X.cddump", parsed->timestamp(), parsed->size_of_image());
    const std::wstring out = a.out.empty() ? name : a.out;
    FILE* f = _wfopen(out.c_str(), L"wb");
    if (!f || std::fwrite(img.data(), 1, img.size(), f) != img.size()) {
        std::fwprintf(stderr, L"cannot write %ls\n", out.c_str());
        if (f) std::fclose(f);
        return 1;
    }
    std::fclose(f);

    std::wprintf(L"module       %ls at 0x%llX\n", modname.c_str(), static_cast<unsigned long long>(base));
    std::wprintf(L"fingerprint  pe_timestamp 0x%08X, size_of_image 0x%X\n", parsed->timestamp(),
                 parsed->size_of_image());
    std::wprintf(L"sections     %zu, unreadable pages %zu of %zu\n", parsed->sections().size(), unreadable,
                 (size + cdal_dump::page_size - 1) / cdal_dump::page_size);
    std::wprintf(L"wrote        %ls (%zu MB)\n", out.c_str(), img.size() >> 20);
    std::wprintf(L"next         python -m cdal_tools resolve \"%ls\" --build <version>\n", out.c_str());
    return 0;
}
