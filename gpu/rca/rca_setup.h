// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* RecompAchievements (recompachievements.org, librecompachievements): the client settings the
 * game (gpu/shim/bbport_rca.cpp) and the launcher's link tool (bb-rca) share,
 * so both use the same player token.
 *
 * The game's ID is the platform's for "bbport: Bloodborne" (bbport-pc); its key comes from the
 * build (cmake -DBB_RCA_GAME_KEY=..., release builds only; the key is never committed). A build
 * without the key plays without achievements. For tests, BB_RCA_API_URL points at the SDK's mock server (or a local copy of the
 * platform), and only then BB_RCA_GAME_ID / BB_RCA_GAME_KEY replace the built-in ones. */
#ifndef BB_RCA_SETUP_H
#define BB_RCA_SETUP_H

#include <rca/rca.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BB_RCA_GAME_ID "01a1f106-6070-7f79-a406-22a19c0d3523"
#ifndef BB_RCA_GAME_KEY
#define BB_RCA_GAME_KEY ""
#endif
#ifndef BB_RCA_VERSION
#define BB_RCA_VERSION ""
#endif

/* The folder for the SDK's files (player token, unsent unlocks): <user>/recompachievements, so
 * each save profile links its own account. */
static inline int bb_rca_data_dir(char *out, size_t size, const char *user_dir) {
    if (!user_dir || !*user_dir) return -1;
    const int n = snprintf(out, size, "%s/recompachievements", user_dir);
    return n < 0 || (size_t)n >= size ? -1 : 0;
}

/* Fills `config` (after rca_config_init) for this build; `data_dir` must outlive the client.
 * Returns 0, or -1 when this build has no game ID or key (nothing to connect to). */
static inline int bb_rca_configure(rca_config *config, const char *data_dir) {
    const char *url = getenv("BB_RCA_API_URL");
    const char *id = BB_RCA_GAME_ID, *key = BB_RCA_GAME_KEY;
    if (url && *url) {
        const char *test_id = getenv("BB_RCA_GAME_ID"), *test_key = getenv("BB_RCA_GAME_KEY");
        config->api_base_url = url;
        if (test_id && *test_id) id = test_id;
        if (test_key && *test_key) key = test_key;
    }
    if (!*id || !*key) return -1;
    config->game_id = id;
    config->game_key = key;
    config->game_version = BB_RCA_VERSION;
    config->data_dir = data_dir;
    return 0;
}

#endif
