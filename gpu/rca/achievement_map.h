// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* The game's trophies (their ids in sce_sys/trophy, as listed for NPWR05818_00) and the
 * RecompAchievements achievements each one earns (the set "bbport: Bloodborne", by api name).
 * Every ending also earns HUNT_ENDED. The set's FIRST_DREAM, FIRST_CHALICE_DUNGEON and
 * FIRST_WEAPON_UPGRADE have no trophy (FIRST_DREAM comes from the player's area, the other two
 * from the character save: gpu/shim/bbport_rca.cpp, rca/save_scan.h); the DLC's trophies (34-39)
 * have no achievements yet. */
#ifndef BB_ACHIEVEMENT_MAP_H
#define BB_ACHIEVEMENT_MAP_H

#include <stddef.h>

typedef struct BbAchievementTrophy {
    int trophy;
    const char *names[2];
} BbAchievementTrophy;

static const BbAchievementTrophy bb_achievement_trophies[] = {
    {1, {"ENDING_SUNRISE", "HUNT_ENDED"}},  /* Yharnam Sunrise */
    {2, {"ENDING_GEHRMAN", "HUNT_ENDED"}},  /* Honoring Wishes */
    {3, {"HIDDEN_ENDING", "HUNT_ENDED"}},   /* Childhood's Beginning */
    {4, {"BOSS_PTHUMERIAN_QUEEN", 0}},
    {5, {"ALL_WEAPONS", 0}},                /* Hunter Essence: every hunter weapon */
    {6, {"ALL_TOOLS", 0}},                  /* Hunter Craft: every hunter tool */
    {7, {"WEAPON_MAX", 0}},
    {8, {"BLOOD_GEM_MASTER", 0}},
    {9, {"RUNE_MASTER", 0}},
    {10, {"AREA_CAINHURST", 0}},
    {11, {"AREA_UPPER_CATHEDRAL_WARD", 0}}, /* The Choir */
    {12, {"AREA_OLD_WORKSHOP", 0}},         /* Source of the Dream */
    {13, {"AREA_LECTURE_BUILDING", 0}},
    {14, {"BOSS_GASCOIGNE", 0}},
    {15, {"BOSS_VICAR_AMELIA", 0}},
    {16, {"BOSS_SHADOWS_OF_YHARNAM", 0}},
    {17, {"BOSS_ROM", 0}},
    {18, {"BOSS_ONE_REBORN", 0}},
    {19, {"BOSS_MICOLASH", 0}},
    {20, {"BOSS_WET_NURSE", 0}},
    {21, {"BOSS_CLERIC_BEAST", 0}},
    {22, {"BOSS_BLOOD_STARVED_BEAST", 0}},
    {23, {"BOSS_WITCH_OF_HEMWICK", 0}},
    {24, {"BOSS_DARKBEAST_PAARL", 0}},
    {25, {"BOSS_AMYGDALA", 0}},
    {26, {"BOSS_MARTYR_LOGARIUS", 0}},
    {27, {"BOSS_CELESTIAL_EMISSARY", 0}},
    {28, {"BOSS_EBRIETAS", 0}},
    {29, {"BLOOD_GEM_CONTACT", 0}},
    {30, {"RUNE_CONTACT", 0}},
    {31, {"CHALICE_PTHUMERU", 0}},
    {32, {"CHALICE_LORAN", 0}},
    {33, {"CHALICE_ISZ", 0}},
};

/* The achievements trophy `id` earns (`out` gets up to 2 names); returns how many, 0 for none. */
static inline int bb_achievements_for_trophy(int id, const char *out[2]) {
    for (size_t i = 0; i < sizeof bb_achievement_trophies / sizeof bb_achievement_trophies[0]; ++i) {
        if (bb_achievement_trophies[i].trophy != id) continue;
        int n = 0;
        for (int k = 0; k < 2; ++k)
            if (bb_achievement_trophies[i].names[k]) out[n++] = bb_achievement_trophies[i].names[k];
        return n;
    }
    return 0;
}

#endif
