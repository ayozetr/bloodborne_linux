#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 bbport contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Yharnam Together's co-op server (shadNet, C++/Qt 6.8) for a host, in Docker (docs/YT-COOP.md).
#
#   tools/yt_server.sh build     # its image, from the release vendored (gpu/bbnetyt/vendor/VENDOR.txt)
#   tools/yt_server.sh start     # runs it (host network; data in the Docker volume bbport-yt-shadnet)
#   tools/yt_server.sh key       # the server's key, for the players' BB_SHADNET_SERVER_KEY
#   tools/yt_server.sh logs | stop | status
#
# The server is Yharnam Together's own, built with its own Dockerfile (server/hosting/Dockerfile:
# Qt 6.8 from conda-forge, QtHttpServer and protobuf from source) at the same tag as the co-op this
# port builds in, so the two always speak the same release. Nothing of it is copied into this
# repository: the checkout is kept under ${XDG_CACHE_HOME:-~/.cache}/bbport/yt-server/<tag>.
# Building downloads Ubuntu, Qt and the sources (a few GB); it runs as the unprivileged user
# 10001 in its container.
#
# Settings (environment):
#   BB_YT_SERVER_ADDRESS  the address the players reach this PC at (LAN, VPN or public): the server
#                         tells the games it for its HTTP services. Default: the first non-loopback
#                         IPv4 address.
# Ports the players need open: 31314/udp (the link), 31315/tcp and 20443/tcp.
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
VENDOR=$ROOT/gpu/bbnetyt/vendor/VENDOR.txt
NAME=bbport-yt-shadnet
VOLUME=bbport-yt-shadnet

field() { sed -n "s/^$1: //p" "$VENDOR" | head -n 1; }
TAG=$(field tag)
COMMIT=$(field commit)
REMOTE=$(field remote)
RELEASE=${TAG#v}
IMAGE=$NAME:$RELEASE
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/bbport/yt-server/$TAG
# server/externals/protobuf in Amanises-Yharnam-Together/BBSC-Yharnam-Together at v1.5.0 and main
# (checked 2026-12-15); used when the vendored tag's tree has no commit for the submodule.
PROTOBUF_REMOTE=https://github.com/shadexternals/protobuf.git
PROTOBUF_COMMIT=5917ee224a7e47383a78acc129628511fe210dff

say() { printf 'yt_server: %s\n' "$*"; }
die() { say "$*" >&2; exit 1; }

[ -n "$TAG" ] && [ -n "$COMMIT" ] && [ -n "$REMOTE" ] || die "$VENDOR names no tag, commit or remote"
command -v docker >/dev/null || die "Docker is not installed"

address() {
    if [ -n "${BB_YT_SERVER_ADDRESS:-}" ]; then
        printf '%s' "$BB_YT_SERVER_ADDRESS"
        return
    fi
    ip -4 -o addr show scope global 2>/dev/null | awk '{ sub(/\/.*/, "", $4); print $4; exit }'
}

checkout() {
    if [ ! -d "$CACHE/.git" ]; then
        mkdir -p "$(dirname -- "$CACHE")"
        say "getting Yharnam Together $TAG from $REMOTE"
        git clone --quiet --depth 1 --branch "$TAG" "$REMOTE" "$CACHE"
    fi
    local head
    head=$(git -C "$CACHE" rev-parse HEAD)
    [ "$head" = "$COMMIT" ] || die "$CACHE is at $head, not $TAG's $COMMIT (VENDOR.txt): delete it and build again"
    local proto=$CACHE/server/externals/protobuf
    if [ ! -f "$proto/CMakeLists.txt" ]; then
        # The protobuf the server builds with: the submodule's commit, or, in a tree that lost it
        # (Rijaak's Linux repository has the submodules in .gitmodules but none of their commits),
        # the one Yharnam Together's own repository pins (PROTOBUF_COMMIT).
        local pinned
        pinned=$(git -C "$CACHE" ls-tree HEAD server/externals/protobuf | awk '$2 == "commit" { print $3 }')
        pinned=${pinned:-$PROTOBUF_COMMIT}
        say "getting protobuf $pinned"
        rm -rf "${proto:?}"
        git init --quiet "$proto"
        git -C "$proto" fetch --quiet --depth 1 "$PROTOBUF_REMOTE" "$pinned"
        git -C "$proto" checkout --quiet FETCH_HEAD
        git -C "$proto" submodule update --quiet --init --depth 1 --recursive
    fi
}

# A host for friends, not a public server: no Hosted limits (a public server's rate limits, bans and
# team-only worlds, docs/HOSTED_SERVER.md there); the games' accounts are made the first time they sign
# in, as Yharnam Together's launcher makes them.
config() {
    cat <<'EOF'
[General]
Host=0.0.0.0
; Games reach the TCP port through the link's tunnel: keep it on 127.0.0.1.
TcpLocalOnly=true
Hosted=false
BloodborneSeamlessCoop=true
BloodborneWorldPath=bloodborne_worlds
BackendStore=db/backend.db
BackendFolder=backend
StatsEnabled=false
EOF
}

case ${1:-} in
build)
    checkout
    say "building $IMAGE (Yharnam Together's server/hosting/Dockerfile)"
    docker build -f "$CACHE/server/hosting/Dockerfile" -t "$IMAGE" "$CACHE"
    say "built $IMAGE"
    ;;
start)
    docker image inspect "$IMAGE" >/dev/null 2>&1 || die "no $IMAGE yet: tools/yt_server.sh build"
    if [ -n "$(docker ps -q --filter "name=^$NAME\$")" ]; then
        say "already running"
        exit 0
    fi
    docker rm "$NAME" >/dev/null 2>&1 || true
    host=$(address)
    [ -n "$host" ] || die "no address for the players: set BB_YT_SERVER_ADDRESS"
    # The config travels in an environment variable and is written by a one-off shell in the
    # container (the image's entrypoint copies SHADNET_CONFIG at every start).
    docker run -d --name "$NAME" --network host --restart unless-stopped \
        -v "$VOLUME:/data" \
        -e BB_RELEASE_VERSION="$RELEASE" -e SHADNET_BACKEND_ADDRESS="$host" \
        -e SHADNET_CONFIG=/data/bbport-shadnet.cfg -e BBPORT_SHADNET_CFG="$(config)" \
        -e QT_LOGGING_RULES='*.debug=false' \
        --entrypoint /bin/sh "$IMAGE" -c \
        'printf "%s\n" "$BBPORT_SHADNET_CFG" > /data/bbport-shadnet.cfg && exec /usr/bin/tini -- /opt/shadnet/entrypoint.sh' \
        >/dev/null
    say "started $IMAGE for players at $host (release $RELEASE)"
    say "the players' settings: BB_SHADNET_SERVER=$host:31314 BB_SHADNET_WEBAPI=http://$host:31315 and the key below"
    for _ in $(seq 1 30); do
        sleep 1
        if "$0" key >/dev/null 2>&1; then
            "$0" key
            exit 0
        fi
    done
    say "the server has not said its key yet: tools/yt_server.sh logs"
    ;;
key)
    # shadNet says its link's public key at every start (link_server.cpp: "Link: the server's public
    # key (the launcher's server key): <64 hex digits>"); it lives in link_key.bin in the volume.
    key=$(docker logs "$NAME" 2>&1 | grep "the server's public key" | grep -oE '[0-9a-f]{64}' | tail -n 1)
    [ -n "$key" ] || die "no key in the server's log yet"
    printf 'BB_SHADNET_SERVER_KEY=%s\n' "$key"
    ;;
logs)
    docker logs --tail "${2:-100}" "$NAME"
    ;;
stop)
    docker stop "$NAME" >/dev/null && say "stopped (its data stays in the volume $VOLUME)"
    ;;
status)
    docker ps -a --filter "name=^$NAME\$" --format '{{.Names}}: {{.Status}} ({{.Image}})'
    ;;
*)
    sed -n '4,21p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
