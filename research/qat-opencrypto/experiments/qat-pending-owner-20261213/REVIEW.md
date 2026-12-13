# Exclusive QAT owner and bounded inline drain

AI-assisted experimental development, December 13, 2026. No new DCO/PR.
No OpenCrypto modifications. Built on the retained ring-credit candidate.

## Acceptance result

The independent cryptographic checks passed on both 680s and the 3400.
Direct same-candidate controls show modest 32-request gains on the 680s and
mixed results on the 3400. These do not establish an overall IPsec gain.
The inline drain failed the forward return control (8.75% lower A delivery)
and is disabled. Rekey integration passed crypto/lifetime checks but produced
bounded-queue admission drops, so the prototype has not passed zero-loss or
production acceptance. See [INLINE.md](INLINE.md), [NETWORK.md](NETWORK.md),
and the reproducible [test protocol](PROTOCOL.md).

## Separate controls

* `hw.qat_pending_inline=0`: retain worker handoff behavior.
* `hw.qat_pending_inline=8`: direct owner drains at most eight additional
  waiting requests; never waits for a future packet. Maximum accepted budget64.
* `hw.qat_owner_nolock=0`: retain cyInstMtx for Intel DP API accesses.
* `hw.qat_owner_nolock=1`: immutable module-load option. Force every submission
  through the per-instance owner, even if pending_enable is zero. An off/on
  pending_enable trial is therefore NOT a queue-disabled control in this mode.

The producer/admission mutex remains, as do cookie-pool locks, lifecycle locks,
DMA synchronization, and transport atomic accounting. “No lock” names only
the omitted redundant API mutex. This is not a formally lock-free algorithm.
The owner can move between CPUs under the admission mutex's ordering.

## Ownership and lifetime

One pending_busy/pending_running owner covers initialization, session update,
submission and bounded draining. The worker recognizes an already active
inline owner. New arrivals cannot bypass the owner or older queued requests.
Completion may happen before enqueue returns; successful paths never touch
the submitted request/cookie afterward.

Session retirement is a second Intel API caller and cannot be ignored.
It claims the same instance owner or defers without blocking a callback.
Waiting retirement sets a gate that makes the submitter yield at its next
request boundary and schedules the reclaim task with an earliest one-tick
deadline. New data remains bounded in the pending queue. After the retirement
attempt, the gate releases and data is kicked again, even when firmware still
has callbacks outstanding and retirement itself must retry later.

The mode is fixed while loaded, preventing compatibility writers from
appearing concurrently with mutex-free submission. Runtime mode changes use
quiescence, session drain, module unload/reload and explicit readback. Boot
modules remain unchanged. Kernel environment overrides are removed afterward.

## Intel source relationship

See the pinned Linux/Intel review. FreeBSD's existing Intel DP enqueue API
already relies on external serialization. This change adapts the BSD OCF
wrapper to exclusive ownership; it does not copy GPL-only Linux code or
install the modern qatlib binary on unsupported C3xxx/C62x hardware.
Doorbell batching remains a separate future experiment.

## Build and validation checkpoint

The 15.1 control reproduces the prior credit module hash
`ae63af87a449e1e9e6eff398b77623eba9a5887970d7a2d79da194f6e632417d`.
The revised owner module is
`02b2357ca018eb4df5a497a37a7294c85b75679e698dcbb0b1caab7a59936304`.
No compiler warnings/errors were emitted.

The earlier preliminary owner module dd081483... passed the 33,360-operation
reference matrix with its API mutex retained. Before enabling lock elision,
source review added the retirement-priority gate to avoid starvation under
continuous traffic; that creates the revised artifact above. Those preliminary
results are not represented as testing the revised module.

The retained pfSense control also reproduced
`0edf1876812e77bd68a84e4029608fb63ccc9380a3efaf38008004993719c446`;
the corresponding 16 build is
`d73ca9df8d4eaacfac940eae25c2f8a6e63ecf364faff854e1c6de9626563347`.
This module has also passed the physical C62x correctness matrix described below.

On physical Edge 680 A with the unmodified 15.1 kernel, revised mode1/inline8
passed `pending-correctness-a-20261213-175546`: 33,360 reference operations,
1,112 invalid-tag rejections, expected EIO injection, cap-induced ENOBUFS,
recovery, and disable/re-enable. Sessions and pending work drained; heartbeat
failure count stayed zero. In this mode the test phases called off/on refer
only to the requested pending_enable selector: ownership remains mandatory
throughout. They are not locked/unlocked performance comparisons.

`pending-cbc-a-20261213-175733` passed 2,000 AES-128/256-CBC and SHA-256 HMAC
reference comparisons. The selector's same mode1 qualification applies.
No hardware-reset recovery or production-readiness claim follows.

The revised artifact also passed the same 33,360-operation / 1,112-invalid-tag
matrix on physical B (`pending-correctness-b-20261213-180218`) and the 3400
(`pending-correctness-3400-20261213-180641`). CBC/HMAC added 2,000 reference
operations on each: `pending-cbc-b-20261213-180411` and
`pending-cbc-3400-20261213-181029`. Each retained the same mode1 qualification.
Both 680s use the stock 15.1 kernel; the 3400 uses its unchanged pfSense kernel.

The first C62x staging attempt incorrectly expected eight interrupt instances.
The retained baseline has two interrupt instances feeding eight acceleration
engines, with other configured instances polled. The stage assertion was
corrected before crypto testing; no instance-count tuning was performed and
this harness failure was not a hardware crash. Runtime QAT unload/reload can
reattach dependencies and reset firmware counters, so counters are compared
only within each loaded-module interval.

Direct physical performance controls alternate immutable owner mode1/0/1/0
through module reloads with sessions drained. Queue enable, inline budget8,
credit threshold32, native0, stock kernel and exercise binary remain fixed.
AES128/256-GCM, 1400-byte buffers, 1/8/32 threads, encrypt/decrypt, three seconds
per case. The existing benchmark explicitly selects qat_ocf0 through
CIOCFINDDEV. This separates API mutex cost from IPsec RSS/SPI changes, but its
synchronous per-thread requests do not prove high-depth network behavior.

Per-device direct results and raw cases are in `DIRECT-A.md`, `DIRECT-B.md`,
`DIRECT-3400.md`, and the adjacent `direct-*-measurements.json` files.
Mode0 retains the API mutex but otherwise uses the same candidate queue and
inline path. It is not the original stock QAT driver. The change percentages
measure only this experiment's mutex omission, not the entire patch series.
