/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef BB_RUNTIME_MAP_H
#define BB_RUNTIME_MAP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { float x, y, z, yaw; uint32_t block; int valid; } BbMapLocation;
typedef struct { int supported, top_level, selected; } BbMapMenu;
void runtime_map_bind(void *image, uint64_t size);
/* bbport: reads `bytes` of the game's memory at `at` without faulting; 1 on success. */
int runtime_map_read(uintptr_t at, void *out, uint64_t bytes);
int runtime_map_location(BbMapLocation *out);
/* bbport: whether the player's character is in an area (1.09's image at `image`; no bind needed). */
int runtime_map_player_in_world(uintptr_t image);
/* bbport: the player's location from 1.09's image at `image`, without the bind (RecompAchievements'
 * area checks, gpu/shim/bbport_rca.cpp); 0 outside an area. */
int runtime_map_location_in(uintptr_t image, BbMapLocation *out);
int runtime_map_menu_open(void);
int runtime_map_menu_state(BbMapMenu *out);
uint32_t runtime_map_confirm_button(void);
#ifdef __cplusplus
}
#endif
#endif
