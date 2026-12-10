// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* The trophies -> RecompAchievements table (gpu/rca/achievement_map.h): every base-game trophy
 * but the platinum earns one achievement, the endings also HUNT_ENDED, nothing else earns any,
 * and no achievement comes from two trophies. */
#include <stdio.h>
#include <string.h>

#include "rca/achievement_map.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

int main(void) {
    const char *names[2];
    CHECK(bb_achievements_for_trophy(0, names) == 0);  /* the platinum */
    for (int id = 1; id <= 33; ++id) CHECK(bb_achievements_for_trophy(id, names) >= 1);
    for (int id = 34; id < 64; ++id) CHECK(bb_achievements_for_trophy(id, names) == 0);  /* DLC */
    CHECK(bb_achievements_for_trophy(-1, names) == 0);
    for (int id = 1; id <= 3; ++id) {
        CHECK(bb_achievements_for_trophy(id, names) == 2);
        CHECK(strcmp(names[1], "HUNT_ENDED") == 0);
    }
    CHECK(bb_achievements_for_trophy(14, names) == 1 && strcmp(names[0], "BOSS_GASCOIGNE") == 0);
    CHECK(bb_achievements_for_trophy(5, names) == 1 && strcmp(names[0], "ALL_WEAPONS") == 0);
    CHECK(bb_achievements_for_trophy(6, names) == 1 && strcmp(names[0], "ALL_TOOLS") == 0);
    /* 33 trophies, 34 distinct achievements (HUNT_ENDED three times). */
    const char *seen[40];
    int distinct = 0;
    for (int id = 1; id <= 33; ++id) {
        const int n = bb_achievements_for_trophy(id, names);
        for (int k = 0; k < n; ++k) {
            int found = 0;
            for (int i = 0; i < distinct; ++i) found |= strcmp(seen[i], names[k]) == 0;
            if (!found && distinct < 40) seen[distinct++] = names[k];
            else CHECK(strcmp(names[k], "HUNT_ENDED") == 0);
        }
    }
    CHECK(distinct == 34);
    if (failures) return 1;
    puts("RCA_MAP_PASS");
    return 0;
}
