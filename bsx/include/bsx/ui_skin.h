/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_UI_SKIN_H
#define BSX_UI_SKIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* get_service(BSX_UI_SKIN_SERVICE_NAME), registered by BSX.Overlay only when
 * [Overlay] Enabled=1. Check struct_size >= sizeof(bsx_ui_skin_service_v1)
 * and api_version >= 1.
 *
 * Mod UI Skin Engine (schema "bsx.skin/1") for live restyling of retained
 * BSX.Lua.UI and native BSX.Overlay mod panels without editing mod source
 * files or changing approval hashes.
 *
 * Security and thread safety:
 * - All service entry points are thread-safe and copy their input strings.
 * - owner must be a single path segment of 1..63 ASCII characters from
 *   [A-Za-z0-9_.-], containing no "..", path separators, or drive colons.
 * - json_utf8 is bounded to BSX_UI_SKIN_MAX_JSON_BYTES (64 KiB) and validated
 *   strictly against schema "bsx.skin/1".
 * - When persist != 0, set_skin_json atomically writes
 *   <BSX_dir>/ui_skins/<owner>.json.
 *
 * Append-only ABI: never remove or reorder fields; raise api_version on
 * additions. */
#define BSX_UI_SKIN_SERVICE_NAME "BSX.UiSkin/1"
#define BSX_UI_SKIN_V1_VERSION 1u
#define BSX_UI_SKIN_SCHEMA_V1 "bsx.skin/1"
#define BSX_UI_SKIN_MAX_JSON_BYTES (64u * 1024u)
#define BSX_UI_SKIN_MAX_OWNER_LEN 63u

typedef struct bsx_ui_skin_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;

    /* Parses and activates a "bsx.skin/1" skin JSON document for owner.
     * When json_len == 0 and json_utf8 != NULL, strlen(json_utf8) is used.
     * When persist != 0, writes <BSX_dir>/ui_skins/<owner>.json atomically.
     * Returns 1 on success, 0 on validation or I/O error (writing a
     * NUL-terminated error message to err_out when err_out != NULL && err_cap > 0). */
    int (*set_skin_json)(void* context,
                         const char* owner,
                         const char* json_utf8,
                         size_t json_len,
                         int persist,
                         char* err_out,
                         size_t err_cap);

    /* Removes the active skin for owner from memory and, when delete_file != 0,
     * removes <BSX_dir>/ui_skins/<owner>.json if present.
     * Returns 1 on success, 0 on invalid owner or file deletion error. */
    int (*clear_skin)(void* context, const char* owner, int delete_file);

    /* Copies the canonical UTF-8 JSON for owner into out_utf8 (NUL-terminated).
     * When out_len != NULL, receives the UTF-8 byte length excluding NUL
     * (allocate *out_len + 1 bytes). Passing out_utf8 == NULL and out_cap == 0
     * with out_len != NULL queries the required length and returns 1 if found.
     * Returns 1 on success, 0 if invalid owner, not found, or out_cap <= length. */
    int (*get_skin_json)(void* context,
                         const char* owner,
                         char* out_utf8,
                         size_t out_cap,
                         size_t* out_len);

    /* Copies a UTF-8 JSON array describing all active skins into out_utf8:
     *   [{"owner":"...","enabled":true,"mode":"inherit"},...]
     * When out_len != NULL, receives the UTF-8 byte length excluding NUL
     * (allocate *out_len + 1 bytes). Passing out_utf8 == NULL and out_cap == 0
     * with out_len != NULL queries the required length and returns 1.
     * Returns 1 on success, 0 on invalid context or out_cap <= length. */
    int (*list_skins_json)(void* context,
                           char* out_utf8,
                           size_t out_cap,
                           size_t* out_len);
} bsx_ui_skin_service_v1;

#ifdef __cplusplus
}
#endif

#endif /* BSX_UI_SKIN_H */
