#!/bin/sh
set -eu
src=/build/src
work=/build/qat-instance-balance-16-20261213
module=$src/sys/modules/qat/qat
object=/usr/obj/build/src/amd64.amd64/sys/modules/qat/qat/qat.ko
cp "$src/sys/dev/qat/qat/qat_ocf.c" "$work/original.c"
cp "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c" "$work/original_pool.c"
cp "$src/sys/dev/qat/include/qat_ocf_mem_pool.h" "$work/original_pool.h"
restore() {
 cp "$work/original.c" "$src/sys/dev/qat/qat/qat_ocf.c"
 cp "$work/original_pool.c" "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c"
 cp "$work/original_pool.h" "$src/sys/dev/qat/include/qat_ocf_mem_pool.h"
}
trap restore EXIT HUP INT TERM
cp "$work/baseline_pool.c" "$src/sys/dev/qat/qat/qat_ocf_mem_pool.c"
build() {
 env MAKEOBJDIRPREFIX=/usr/obj make -C "$module" clean > "$work/$1.log" 2>&1
 env MAKEOBJDIRPREFIX=/usr/obj make -C "$module" -j4 >> "$work/$1.log" 2>&1
 cp "$object" "$work/$1.ko"
}
cp "$work/baseline.c" "$src/sys/dev/qat/qat/qat_ocf.c"
cp "$work/baseline.h" "$src/sys/dev/qat/include/qat_ocf_mem_pool.h"
build baseline
actual=$(sha256 -q "$work/baseline.ko")
test "$actual" = 0edf1876812e77bd68a84e4029608fb63ccc9380a3efaf38008004993719c446
cp "$work/candidate.c" "$src/sys/dev/qat/qat/qat_ocf.c"
cp "$work/candidate.h" "$src/sys/dev/qat/include/qat_ocf_mem_pool.h"
build candidate
sha256 "$work/baseline.ko" "$work/candidate.ko"
