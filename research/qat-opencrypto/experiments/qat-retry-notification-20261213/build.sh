#!/bin/sh
set -eu
src=/build/src15/src
work=/build/qat-retry-notification-20261213
module=$src/sys/modules/qat/qat
cp "$src/sys/dev/qat/qat/qat_ocf.c" "$work/restore.c"
cp "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c" "$work/restore_pool.c"
cp "$src/sys/dev/qat/include/qat_ocf_mem_pool.h" "$work/restore.h"
restore() {
 cp "$work/restore.c" "$src/sys/dev/qat/qat/qat_ocf.c"
 cp "$work/restore_pool.c" "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c"
 cp "$work/restore.h" "$src/sys/dev/qat/include/qat_ocf_mem_pool.h"
}
trap restore EXIT HUP INT TERM
cp "$work/baseline_pool.c" "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c"
cp "$work/baseline.h" "$src/sys/dev/qat/include/qat_ocf_mem_pool.h"
build() {
 cp "$work/$1.c" "$src/sys/dev/qat/qat/qat_ocf.c"
 env MAKEOBJDIRPREFIX=/usr/obj make -C "$module" MODULE_TIED=1 clean > "$work/$1.log" 2>&1
 env MAKEOBJDIRPREFIX=/usr/obj make -C "$module" MODULE_TIED=1 -j4 >> "$work/$1.log" 2>&1
 cp /usr/obj/build/src15/src/amd64.amd64/sys/modules/qat/qat/qat.ko "$work/$1.ko"
}
build baseline
test "$(sha256 -q "$work/baseline.ko")" = 287ea467248188a29d61ca4ff381089cabefb6fcc8c6a3a2b3db29a9e5907bb8
build candidate
sha256 "$work/baseline.ko" "$work/candidate.ko"
