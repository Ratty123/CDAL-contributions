// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "model.h"
#include <cstdio>

// Longest consecutive run on one target. Unknown keys break a run.
static int summarize(Report* r) {
    if (r->count > report_capacity) return 0;
    uint32_t previous = 0, leader = 0, best = 0, run = 0;
    for (uint32_t i = 0; i < r->count; ++i) {
        const auto key = r->recent[i].target;
        run = !key ? 0 : key == previous ? run + 1 : 1;
        previous = key;
        if (run > best) {
            best = run;
            leader = key;
        }
    }
    std::snprintf(r->title, sizeof(r->title), "Target focus");
    if (best)
        std::snprintf(r->detail, sizeof(r->detail), "Target %u reached %u in a row out of %u hits",
                      leader, best, r->count);
    else
        std::snprintf(r->detail, sizeof(r->detail), "Waiting for a known target");
    r->fraction = r->count ? static_cast<float>(best) / static_cast<float>(r->count) : 0.f;
    return 1;
}
BSX_RELOAD_EXPORT(summarize)
