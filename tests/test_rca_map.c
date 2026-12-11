// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* The trophies -> RecompAchievements table (gpu/rca/achievement_map.h): every base-game trophy
 * but the platinum earns one achievement, the endings also HUNT_ENDED, nothing else earns any,
 * and no achievement comes from two trophies. And what a character save tells (gpu/rca/save_scan.h):
 * the highest weapon level, carried or stored, and a Chalice Dungeon's last chalice. */
#include <stdio.h>
#include <string.h>

#include "rca/achievement_map.h"
#include "rca/save_scan.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

/* A save with nothing but "FACE" at 0x10000 and every carried and stored entry empty. */
static unsigned char save[100000];
static BbSaveLists lists;

static void empty_save(void) {
    memset(save, 0, sizeof save);
    memcpy(save + 0x10000, "FACE", 4);
    lists.items = 0x10000 - BB_SAVE_FACE_TO_ITEMS;
    lists.key_items = lists.items - BB_SAVE_NAME_TO_ITEMS + BB_SAVE_NAME_TO_KEY_ITEMS;
    lists.storage = lists.items + BB_SAVE_ITEMS_TO_STORAGE;
    for (int n = 0; n < BB_SAVE_ENTRIES; ++n) {
        memset(save + lists.items + n * BB_SAVE_ENTRY + 8, 0xFF, 4);
        memset(save + lists.storage + n * BB_SAVE_ENTRY + 8, 0xFF, 4);
    }
}

static void put(size_t list, int n, uint32_t first, uint32_t second) {
    unsigned char *e = save + list + (size_t)n * BB_SAVE_ENTRY;
    for (int b = 0; b < 4; ++b) {
        e[4 + b] = (unsigned char)(first >> 8 * b);
        e[8 + b] = (unsigned char)(second >> 8 * b);
        e[12 + b] = b == 0;
    }
}

static void save_scan(void) {
    unsigned char none[64] = {0};
    CHECK(bb_save_max_weapon_level(none, sizeof none) == -1);
    CHECK(bb_save_cleared_chalice_dungeon(none, sizeof none) == -1);
    empty_save();
    CHECK(bb_save_max_weapon_level(save, sizeof save) == 0);
    CHECK(bb_save_cleared_chalice_dungeon(save, sizeof save) == 0);
    CHECK(bb_save_max_weapon_level(save, lists.storage + 16) == -1); /* cut short */
    put(lists.items, 0, 0x80800000u, 1000000u);                       /* the fists */
    put(lists.items, 1, 0x80800001u, 2000000u);                       /* Chikage +0 */
    put(lists.items, 2, 0x10000000u | 1100u, 0x10000000u | 1100u);   /* armor, ids like +10 */
    put(lists.items, 3, 0xB0000000u | 6109u, 0x40000000u | 6109u);   /* the Pthumeru Chalice */
    put(lists.items, 4, 0xB0000000u | 6429u, 0x40000000u | 6429u);   /* the Ailing Loran Chalice */
    put(lists.items, 5, 0xB0000000u | 6539u, 0x40000000u | 6539u);   /* the Great Isz Chalice */
    put(lists.items, 6, 0xB0000000u | 6200u, 0x40000000u | 6200u);   /* a root chalice */
    CHECK(bb_save_max_weapon_level(save, sizeof save) == 0);
    CHECK(bb_save_cleared_chalice_dungeon(save, sizeof save) == 0);
    put(lists.storage, 9, 0x80800002u, 2010300u);                     /* an Uncanny +3, stored */
    CHECK(bb_save_max_weapon_level(save, sizeof save) == 3);
    put(lists.items, 7, 0x80800003u, 2001000u);                       /* +10, carried */
    CHECK(bb_save_max_weapon_level(save, sizeof save) == 10);
    put(lists.key_items, 0, 0xB0000000u | 6209u, 0x40000000u | 6209u); /* Central Pthumeru */
    CHECK(bb_save_cleared_chalice_dungeon(save, sizeof save) == 1);
    CHECK(bb_save_dungeon_chalice(6401) && bb_save_dungeon_chalice(6529));
    CHECK(!bb_save_dungeon_chalice(6109) && !bb_save_dungeon_chalice(6530));
}

int main(void) {
    save_scan();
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
