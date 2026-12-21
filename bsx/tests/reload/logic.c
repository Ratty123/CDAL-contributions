/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include <bsx/reload.h>
#ifdef TEST_revision
BSX_RELOAD_MODEL(uint32_t, 2);
#else
BSX_RELOAD_MODEL(uint32_t, 1);
#endif
static int update(uint32_t* value) {
#ifdef TEST_declined
    *value = 999999;
    return 0;
#else
    ++*value;
    return 1;
#endif
}
BSX_RELOAD_EXPORT(update)
