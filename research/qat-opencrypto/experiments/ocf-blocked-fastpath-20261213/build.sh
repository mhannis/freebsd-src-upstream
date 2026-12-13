#!/bin/sh
set -eu
src=/build/src15-opencrypto/usr/src
work=/build/ocf-blocked-fastpath-20261213
cp "$src/sys/opencrypto/crypto.c" "$work/restore.c"
trap 'cp "$work/restore.c" "$src/sys/opencrypto/crypto.c"' EXIT HUP INT TERM
cp "$work/candidate.c" "$src/sys/opencrypto/crypto.c"
env MAKEOBJDIRPREFIX=/build/obj make -C "$src" -DNO_MODULES -j4 buildkernel KERNCONF=GENERIC > "$work/build.log" 2>&1
cp /build/obj/build/src15-opencrypto/usr/src/amd64.amd64/sys/GENERIC/kernel "$work/kernel"
sha256 "$work/kernel"
