// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* bb-rca: the launcher's RecompAchievements account link, one line per state on stdout.
 *
 *   bb-rca status --user DIR   "linked", "unlinked" or "unavailable" (no game key)
 *   bb-rca link --user DIR     "code CODE URL URL_WITH_CODE SECONDS", then "linked NAME"
 *                                       or "failed REASON" (expired, denied, network, update, error)
 *   bb-rca unlink --user DIR   "unlinked"
 *
 * DIR is the game's user folder: the token is kept in DIR/recompachievements, where the game
 * (gpu/shim/bbport_rca.cpp) reads it. Exit status 0 on success. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "rca_setup.h"

static void pause_ms(long ms) {
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

/* "Steam Deck" on Valve's hardware, else "Linux PC": shown to the player when approving. */
static const char *device_name(void) {
    char vendor[64] = "";
    FILE *f = fopen("/sys/class/dmi/id/board_vendor", "r");
    if (f) {
        if (!fgets(vendor, sizeof vendor, f)) vendor[0] = 0;
        fclose(f);
    }
    return strncmp(vendor, "Valve", 5) == 0 ? "Steam Deck" : "Linux PC";
}

static const char *link_failure(rca_link_failure reason) {
    switch (reason) {
    case RCA_LINK_FAILURE_EXPIRED: return "expired";
    case RCA_LINK_FAILURE_DENIED: return "denied";
    case RCA_LINK_FAILURE_NETWORK: return "network";
    case RCA_LINK_FAILURE_UPDATE_REQUIRED: return "update";
    default: return "error";
    }
}

static void log_line(void *user, rca_log_level level, const char *message) {
    (void)user;
    if (level >= RCA_LOG_WARNING) fprintf(stderr, "%s\n", message);
}

static int link_account(rca_client *client) {
    if (rca_link_begin(client, device_name()) != RCA_OK) {
        printf("failed error\n");
        return 1;
    }
    for (;;) {
        rca_event ev;
        while (rca_poll(client, &ev)) {
            if (ev.type == RCA_EVENT_LINK_CODE) {
                printf("code %s %s %s %d\n", ev.data.link_code.user_code, ev.data.link_code.verification_uri,
                       ev.data.link_code.verification_uri_complete ? ev.data.link_code.verification_uri_complete
                                                                   : ev.data.link_code.verification_uri,
                       ev.data.link_code.expires_in_seconds);
            } else if (ev.type == RCA_EVENT_LINKED) {
                printf("linked %s\n", ev.data.linked.username ? ev.data.linked.username : "");
                return 0;
            } else if (ev.type == RCA_EVENT_LINK_FAILED) {
                printf("failed %s\n", link_failure(ev.data.link_failed.reason));
                return 1;
            } else if (ev.type == RCA_EVENT_UPDATE_REQUIRED) {
                printf("failed update\n");
                return 1;
            }
        }
        pause_ms(200);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *command = argc > 1 ? argv[1] : "", *user = NULL;
    for (int i = 2; i + 1 < argc; i += 2)
        if (strcmp(argv[i], "--user") == 0) user = argv[i + 1];
    if ((strcmp(command, "status") && strcmp(command, "link") && strcmp(command, "unlink")) || !user) {
        fprintf(stderr, "usage: bb-rca status|link|unlink --user DIR\n");
        return 2;
    }
    char data_dir[4096];
    rca_config config;
    rca_config_init(&config);
    if (bb_rca_data_dir(data_dir, sizeof data_dir, user) || bb_rca_configure(&config, data_dir)) {
        printf("unavailable\n");
        return strcmp(command, "status") == 0 ? 0 : 1;
    }
    config.log = log_line;
    rca_client *client = NULL;
    if (rca_client_create(&config, &client) != RCA_OK) {
        printf("unavailable\n");
        return 1;
    }
    int status = 0;
    if (strcmp(command, "status") == 0) {
        printf(rca_is_linked(client) ? "linked\n" : "unlinked\n");
    } else if (strcmp(command, "link") == 0) {
        status = rca_is_linked(client) ? (printf("linked\n"), 0) : link_account(client);
    } else {
        rca_unlink(client);
        /* The platform is asked to revoke the token: a moment for that request (the token is
           already forgotten here either way). */
        for (int i = 0; i < 25; ++i) {
            rca_event ev;
            while (rca_poll(client, &ev)) {}
            pause_ms(200);
        }
        printf("unlinked\n");
    }
    rca_client_destroy(client);
    return status;
}
