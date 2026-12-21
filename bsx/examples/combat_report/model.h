/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef COMBAT_REPORT_MODEL_H
#define COMBAT_REPORT_MODEL_H
#include <bsx/reload.h>

enum { report_capacity = 32 };
typedef struct Hit { uint32_t skill, target; } Hit;
typedef struct Report {
    Hit recent[report_capacity]; /* newest first */
    uint32_t count;
    char title[48], detail[96];
    float fraction;
} Report;
BSX_RELOAD_MODEL(Report, 1);
#endif
