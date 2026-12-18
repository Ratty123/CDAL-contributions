// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "text_override_runtime.hpp"
#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#ifdef CDAL_HAS_HOOKS
#include <cdal/hooks.hpp>
#endif
#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace bsx::lua::text_override_runtime {
#ifdef CDAL_HAS_HOOKS
namespace {

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

constexpr uint8_t kMaxLocalizationCategory = 0x3Cu;
constexpr std::size_t kMaxInternPoolBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxOverrideEntries = 32768u;

class SrwSharedGuard {
    SRWLOCK& lock_;
public:
    explicit SrwSharedGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockShared(&lock_); }
    ~SrwSharedGuard() { ReleaseSRWLockShared(&lock_); }
    SrwSharedGuard(const SrwSharedGuard&) = delete;
    SrwSharedGuard& operator=(const SrwSharedGuard&) = delete;
};

class SrwExclusiveGuard {
    SRWLOCK& lock_;
public:
    explicit SrwExclusiveGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(&lock_); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(&lock_); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

struct Slot {
    uint64_t key = 0;
    const char* text = nullptr;
    uint8_t category = 0xFFu;
};

inline uint64_t mix_key(uint8_t category, uint64_t key) noexcept {
    uint64_t x = key ^ (static_cast<uint64_t>(category) * 0x9E3779B97F4A7C15ULL);
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBULL;
    x ^= x >> 31;
    return x;
}

using GetTextFn = const char*(__fastcall*)(const void* self);

struct TextRuntimeState {
    SRWLOCK init_lock = SRWLOCK_INIT;
    SRWLOCK table_lock = SRWLOCK_INIT;
    bool hook_attempted = false;
    bool hook_installed = false;
    std::string hook_error;
    cdal::hooks::FunctionHook<GetTextFn> get_text_hook;

    // Process-lifetime interned UTF-8 string pool: returned const char* pointers
    // remain valid even across script pause, reload, unload, or language switches.
    std::deque<std::string> intern_storage;
    std::unordered_map<std::string_view, const char*> intern_index;
    std::size_t intern_bytes = 0;

    std::vector<Slot> slots;
    std::size_t mask = 0;
    uint32_t active_count = 0;

    std::atomic<bool> active{false};
    std::atomic<uint64_t> hits{0};
};

TextRuntimeState g_text;

// Plain POD SEH helper reading pa::LocalizationStringBase / pa::DialogStringBase:
// +0x10 uint64_t key (serialized .paloc entry id)
// +0x1C uint8_t  category (0..0x3C, e.g. 7 = Item, 9 = Knowledge)
bool seh_read_loc_entry(const void* self, uint64_t& out_key, uint8_t& out_cat) noexcept {
    __try {
        const auto* bytes = reinterpret_cast<const uint8_t*>(self);
        out_key = *reinterpret_cast<const uint64_t*>(bytes + 0x10);
        out_cat = *(bytes + 0x1C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const char* lookup_override(uint8_t category, uint64_t key) noexcept {
    SrwSharedGuard guard(g_text.table_lock);
    if (g_text.slots.empty()) return nullptr;
    const std::size_t m = g_text.mask;
    std::size_t idx = static_cast<std::size_t>(mix_key(category, key)) & m;
    for (;;) {
        const Slot& s = g_text.slots[idx];
        if (!s.text) return nullptr;
        if (s.key == key && s.category == category) return s.text;
        idx = (idx + 1u) & m;
    }
}

const char* __fastcall detour_get_text(const void* self) {
    if (g_text.active.load(std::memory_order_acquire) &&
        is_canon_ptr(reinterpret_cast<std::uintptr_t>(self))) {
        uint64_t key = 0;
        uint8_t cat = 0xFFu;
        if (seh_read_loc_entry(self, key, cat) &&
            cat <= kMaxLocalizationCategory && key != 0) {
            if (const char* hit = lookup_override(cat, key)) {
                g_text.hits.fetch_add(1u, std::memory_order_relaxed);
                return hit;
            }
        }
    }
    return g_text.get_text_hook.original()(self);
}

bool ensure_hook_installed(std::string& error) {
    SrwExclusiveGuard init_guard(g_text.init_lock);
    if (g_text.hook_installed) return true;
    if (g_text.hook_attempted) {
        error = g_text.hook_error.empty()
            ? "LocalizationStringBase::GetText hook unavailable"
            : g_text.hook_error;
        return false;
    }
    g_text.hook_attempted = true;
    if (!cdal_build_supports(cdal::ids::LocalizationStringBase::GetText, 0) ||
        cdal_address(cdal::ids::LocalizationStringBase::GetText) == 0) {
        g_text.hook_error = "LocalizationStringBase::GetText unavailable on this build";
        error = g_text.hook_error;
        return false;
    }
    std::string h_err;
    if (!g_text.get_text_hook.install(cdal::ids::LocalizationStringBase::GetText,
                                      &detour_get_text,
                                      {"BSX.Lua.TextOverrides", 0}, &h_err)) {
        g_text.hook_error = h_err.empty()
            ? "failed hooking LocalizationStringBase::GetText"
            : h_err;
        error = g_text.hook_error;
        return false;
    }
    g_text.hook_installed = true;
    return true;
}

const char* intern_string_locked(std::string_view text, std::string& error) {
    const auto it = g_text.intern_index.find(text);
    if (it != g_text.intern_index.end()) return it->second;
    const std::size_t add_bytes = text.size() + 1u;
    if (add_bytes > kMaxInternPoolBytes || g_text.intern_bytes > kMaxInternPoolBytes - add_bytes) {
        error = "localized text override intern pool limit (16 MiB) exceeded";
        return nullptr;
    }
    g_text.intern_storage.emplace_back(text);
    const std::string& stored = g_text.intern_storage.back();
    g_text.intern_index.emplace(std::string_view(stored), stored.c_str());
    g_text.intern_bytes += add_bytes;
    return stored.c_str();
}

} // namespace

bool publish(const std::vector<TextOverrideEntry>& entries, std::string& error) {
    error.clear();
    if (entries.size() > kMaxOverrideEntries) {
        error = "localized text override limit (32768) exceeded";
        return false;
    }
    if (!entries.empty()) {
        if (!ensure_hook_installed(error)) return false;
    } else if (!g_text.hook_installed) {
        g_text.active.store(false, std::memory_order_release);
        return true;
    }

    SrwExclusiveGuard guard(g_text.table_lock);
    if (entries.empty()) {
        g_text.slots.clear();
        g_text.mask = 0;
        g_text.active_count = 0;
        g_text.active.store(false, std::memory_order_release);
        return true;
    }

    std::size_t cap = 16u;
    const std::size_t needed = entries.size() * 2u + 2u;
    while (cap < needed) cap <<= 1u;
    std::vector<Slot> next_slots(cap);
    const std::size_t next_mask = cap - 1u;
    uint32_t inserted = 0;

    for (const auto& e : entries) {
        if (e.category > kMaxLocalizationCategory || e.key == 0) continue;
        const char* ptr = intern_string_locked(e.text, error);
        if (!ptr) return false;
        std::size_t idx = static_cast<std::size_t>(mix_key(e.category, e.key)) & next_mask;
        for (;;) {
            Slot& s = next_slots[idx];
            if (!s.text) {
                s.key = e.key;
                s.category = e.category;
                s.text = ptr;
                ++inserted;
                break;
            }
            if (s.key == e.key && s.category == e.category) {
                s.text = ptr;
                break;
            }
            idx = (idx + 1u) & next_mask;
        }
    }

    g_text.slots = std::move(next_slots);
    g_text.mask = next_mask;
    g_text.active_count = inserted;
    g_text.active.store(inserted > 0, std::memory_order_release);
    return true;
}

bool status(TextOverrideStatus& out) {
    out = {};
    const bool id_ok = cdal_build_supports(cdal::ids::LocalizationStringBase::GetText, 0) &&
                       cdal_address(cdal::ids::LocalizationStringBase::GetText) != 0;
    {
        SrwSharedGuard init_guard(g_text.init_lock);
        out.hook_installed = g_text.hook_installed;
        out.available = g_text.hook_installed || (id_ok && !g_text.hook_attempted);
        if (!out.available) {
            out.reason = !g_text.hook_error.empty()
                ? g_text.hook_error
                : "LocalizationStringBase::GetText unavailable on this build";
        }
    }
    {
        SrwSharedGuard table_guard(g_text.table_lock);
        out.active_count = g_text.active_count;
    }
    out.hits = g_text.hits.load(std::memory_order_relaxed);
    return true;
}

#else

bool publish(const std::vector<TextOverrideEntry>&, std::string& error) {
    error = "localized text overrides require CDAL hooks";
    return false;
}

bool status(TextOverrideStatus& out) {
    out = {};
    out.available = false;
    out.reason = "localized text overrides require CDAL hooks";
    return true;
}

#endif
} // namespace bsx::lua::text_override_runtime
