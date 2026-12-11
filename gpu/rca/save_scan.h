// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* What a character save (SPRJ0005/userdataNNNN, as the game writes it) tells the achievements
 * no trophy earns: FIRST_WEAPON_UPGRADE (a weapon at +1 or more) and FIRST_CHALICE_DUNGEON (a
 * chalice only a Chalice Dungeon's last boss gives). gpu/shim/bbport_rca.cpp reads the save
 * the game uses whenever the game writes it.
 *
 * The layout, from Noxde's Bloodborne save editor (github.com/Noxde/Bloodborne-save-editor,
 * GPL-3.0; src-tauri/src/data_handling/constants.rs, offsets.rs, inventory.rs, article.rs):
 *  - "FACE" (the appearance) after 0xF000; the carried items start 34028 bytes before it, the
 *    character's name 469 bytes before those; the key items at name + 32201 and the storage box
 *    at items + 34268. 1984 entries of 16 bytes each in the items and the box.
 *  - An entry: +4 u32 first part, +8 u32 second part, +12 u32 count. Goods: bytes +7 = 0xB0 and
 *    +11 = 0x40, the item id in +8..+10. Armor: +11 = 0x10. Otherwise a weapon: the second part is
 *    its id, base + imprint (10000 Uncanny, 20000 Lost) + 100 * level. Empty: +8 = 0xFFFFFFFF.
 * Checked against the editor's ten test saves (levels +0 to +10, carried and stored) and two of
 * ours. The weapon ids run from 900000 to 38020000 (the editor's weapons.json). */
#ifndef BB_RCA_SAVE_SCAN_H
#define BB_RCA_SAVE_SCAN_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    BB_SAVE_ENTRY = 16,
    BB_SAVE_ENTRIES = 1984,
    BB_SAVE_KEY_ENTRIES = 128,
    BB_SAVE_FACE_FROM = 0xF000,
    BB_SAVE_FACE_TO_ITEMS = 34028,
    BB_SAVE_NAME_TO_ITEMS = 469,
    BB_SAVE_NAME_TO_KEY_ITEMS = 32201,
    BB_SAVE_ITEMS_TO_STORAGE = 34268,
};

typedef struct BbSaveLists {
    size_t items, key_items, storage;
} BbSaveLists;

static inline uint32_t bb_save_u32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Where the lists are; 0 when `data` is no character save (or one too short for them). */
static inline int bb_save_lists(const unsigned char *data, size_t size, BbSaveLists *out) {
    for (size_t i = BB_SAVE_FACE_FROM; i + 4 <= size; ++i) {
        if (memcmp(data + i, "FACE", 4) != 0) continue;
        if (i < BB_SAVE_FACE_TO_ITEMS + BB_SAVE_NAME_TO_ITEMS) return 0;
        out->items = i - BB_SAVE_FACE_TO_ITEMS;
        out->key_items = out->items - BB_SAVE_NAME_TO_ITEMS + BB_SAVE_NAME_TO_KEY_ITEMS;
        out->storage = out->items + BB_SAVE_ITEMS_TO_STORAGE;
        return out->storage + (size_t)BB_SAVE_ENTRIES * BB_SAVE_ENTRY <= size;
    }
    return 0;
}

/* The highest upgrade level of the weapons carried or stored (0 with none upgraded), -1 when
 * `data` is no character save. */
static inline int bb_save_max_weapon_level(const unsigned char *data, size_t size) {
    BbSaveLists at;
    if (!bb_save_lists(data, size, &at)) return -1;
    const size_t lists[2] = {at.items, at.storage};
    int best = 0;
    for (int l = 0; l < 2; ++l) {
        for (int n = 0; n < BB_SAVE_ENTRIES; ++n) {
            const unsigned char *e = data + lists[l] + (size_t)n * BB_SAVE_ENTRY;
            if ((e[7] == 0xB0 && e[11] == 0x40) || e[11] == 0x10) continue;
            const uint32_t id = bb_save_u32(e + 8);
            if (id == 0xFFFFFFFFu) continue; /* empty */
            if (id < 900000u || id >= 38030000u) continue;
            const int level = (int)(id % 10000u / 100u);
            if (level <= 10 && level > best) best = level;
        }
    }
    return best;
}

/* A ritual chalice only a Chalice Dungeon's last boss gives: those ending in 9 (not the root
 * chalices, found in a dungeon's chests) but those three bosses of Yharnam give: the Pthumeru
 * (6109, the Blood-starved Beast), Ailing Loran (6429, Amygdala) and Great Isz (6539, Ebrietas)
 * Chalices; and the Defiled Chalice (6401). Ids from the editor's items.json. */
static inline int bb_save_dungeon_chalice(uint32_t id) {
    if (id == 6401) return 1;
    return id >= 6100 && id < 6600 && id % 10 == 9 && id != 6109 && id != 6429 && id != 6539;
}

/* 1 when the character holds such a chalice (a Chalice Dungeon cleared), 0 when not, -1 when
 * `data` is no character save. */
static inline int bb_save_cleared_chalice_dungeon(const unsigned char *data, size_t size) {
    BbSaveLists at;
    if (!bb_save_lists(data, size, &at)) return -1;
    const size_t lists[3] = {at.items, at.key_items, at.storage};
    const int counts[3] = {BB_SAVE_ENTRIES, BB_SAVE_KEY_ENTRIES, BB_SAVE_ENTRIES};
    for (int l = 0; l < 3; ++l) {
        for (int n = 0; n < counts[l]; ++n) {
            const unsigned char *e = data + lists[l] + (size_t)n * BB_SAVE_ENTRY;
            if (e[7] != 0xB0 || e[11] != 0x40) continue;
            const uint32_t id = (uint32_t)e[8] | (uint32_t)e[9] << 8 | (uint32_t)e[10] << 16;
            if (bb_save_dungeon_chalice(id)) return 1;
        }
    }
    return 0;
}
#endif
