# Gen2 QAT CPU-aware bank allocation — physical lab checkpoint

2026-12-13. Experimental, AI-assisted implementation and testing. This is a
research checkpoint, not an upstream-ready patch or production acceptance.
No new DCO sign-off or pull request is authorized by this checkpoint.

## What changed and why

The previous six-IRQ experiment only changed the fixed poll/IRQ split. This
candidate adds CPU-aware allocation for C3xxx and C62x physical functions:

- Default IRQ crypto instances = min(online CPUs, available banks).
- Each interrupt crypto instance receives its own bank and an actual CPU ID.
  CPU enumeration handles sparse IDs. Generated bank affinity is passed through
  to `bus_bind_intr`; binding failures are reported.
- Distinct, compatible polling ring pairs may share those kernel banks.
  Six native polled crypto instances and two polled compression instances remain
  available under the current `sym;dc` profile.
- Polling allocation reserves a symmetric-capable slot for a later IRQ instance.
  This prevents service enumeration order from exhausting banks prematurely.
- Polling allocation does not overwrite the bank's interrupt affinity. User
  sections remain isolated. VFs and other hardware retain the legacy allocator.
- `hw.qat_cpu_layout=0` selects legacy allocation. `hw.qat_irq_instances=0`
  selects automatic sizing; positive overrides are bounded by CPUs and banks.
  These are module-load settings, not live ring-reconfiguration controls.

Six native source files change, in `qat_common.ko`. No OpenCrypto, QAT wrapper,
kernel, ring depth, or timer changes are part of this candidate. The existing
research wrapper's balanced session placement and owner mode were retained.
Native backpressure and pending queues were disabled throughout these tests.

This is independently written FreeBSD code informed by the Linux allocation
policy. It is not a copy of GPL-only Linux implementation code.

## Intel's ring choices are meaningful

Linux Gen2 configures asymmetric request/response rings **0/8**, symmetric
**2/10**, and compression **6/14** within each bank. These pair numbers match
its default service mapping and worker-to-service arbitration configuration.
They are not bank ranges, and the choices should not be changed independently
of that mapping.

The current FreeBSD lab profile is `sym;dc`. FreeBSD generates the arbitration
map for that profile; its symmetric instance uses **0/8**, with other compatible
pairs available for polling. That is not evidence of an incorrect ring choice.
The candidate preserves the selected profile and its generated service mapping.
It does not claim a byte-for-byte port of Linux's default mixed-service layout.
Switching to Linux's literal numbers would require coordinated profile and
mapping validation, not a numeric substitution.

Linux source references:

- [Gen2 instance and ring configuration](https://github.com/torvalds/linux/blob/master/drivers/crypto/intel/qat/qat_common/adf_gen2_config.c)
- [Default Gen2 service map](https://github.com/torvalds/linux/blob/master/drivers/crypto/intel/qat/qat_common/adf_gen2_hw_data.h)
- [Crypto instance selection](https://github.com/torvalds/linux/blob/master/drivers/crypto/intel/qat/qat_common/qat_crypto.c)

One interrupt bank per assigned CPU does not mean one packet in flight, one
hardware engine per CPU, or exclusive CPU ownership of all submissions.
Each ring is still a queue. Existing QAT wrapper sessions are balanced across
instances; submitting threads can run on different CPUs. More banks do not
create more acceleration engines or prove an OpenCrypto wakeup-race fix.

## Compilation and allocator validation

Native FreeBSD 15.1 and the existing pfSense-compatible FreeBSD 16 build
environments both built the baseline and candidate. Baseline common-module
hashes reproduced the installed baselines exactly. The 16 build needed the
previously established Clang 21 / MODULE_TIED=1 flags; an initial toolchain
mismatch was corrected before deployment. Build source files were restored.

| Module | FreeBSD 15 | FreeBSD 16 |
|---|---|---|
| Baseline common | `c2affa1cf1a3114e44538d5a54ce1e2d5b7e15170199ddcab7a4cca9f1c41fce` | `fc0cf2c96faeed87e5a36acb0180f38c5786529916df2aa873ae561007500253` |
| Candidate common | `7e3b609e768d47a065463e7b738915160d8a425be74ca63d7965d9c03bb24890` | `f4e535ea22efa2154b77813d24f2e8ada6ab140d09d2117bbd2d889bff59c90e` |
| Existing wrapper used | `02b2357ca018eb4df5a497a37a7294c85b75679e698dcbb0b1caab7a59936304` | `d73ca9df8d4eaacfac940eae25c2f8a6e63ecf364faff854e1c6de9626563347` |

The fixture extracts actual allocator/assignment functions and supplies
synthetic bank resources. ASan/UBSan and `-Wall -Wextra -Werror` passed 44
service/count/order layouts, sparse CPU selection, pair uniqueness, affinity
preservation, exhaustion, user isolation, and legacy rejection. It caught the
poll-before-IRQ reservation defect, fixed before physical deployment. A separate
fixture expectation incorrectly assumed native asym-only IRQ allocation; that
expectation was corrected because the native asym-only profile is polled.
This fixture is not a substitute for kernel concurrency/lifecycle testing.

## Physical correctness

Edge 680 A and B: Atom C3958, C3xxx, FreeBSD 15.1. Edge 3400: Xeon D-2145NT,
C62x, pfSense/FreeBSD 16. All three exposed 16 IRQ crypto instances, with actual
IRQ affinities verified as CPU 0 through 15. Generated configuration retained
22 total crypto instances, two compression instances, and 10,000 ns timers.
The timer values here are generated configuration, not new all-bank CSR readback.

On **each** physical appliance:

- AES-128-GCM: 32 sessions/threads, 3,840 reference-verified encrypt/decrypt
  operations; 128 deliberately invalid tags rejected; zero errors.
- AES-256-GCM: the same counts and zero errors.
- Creator pinned to CPU 0: 32 sessions placed evenly, two per each of 16 instances.
- CBC/HMAC reference fixture: 1,000 verified operations, zero errors.
- Active sessions returned to zero after direct correctness tests.
- QAT heartbeat-failure counter remained zero.

Harness corrections: B needed `cryptodev` loaded after its boot; the placement
line was on stderr and needed combined capture. Correctness runs were repeated
with placement assertions. The 3400 unload script was corrected to tolerate
dependent modules being automatically unloaded after `qat`; its first failed
attempt restored the original stack before the successful attempt.

## Controlled 3400 direct comparison

Same candidate common module and existing wrapper/kernel; sequence **2 → 16 →
2 → 16** IRQ instances using clean unload/reload with zero live sessions.
Each phase passed a GCM reference check before measurement. AES-256-GCM,
1,400-byte operations, one outstanding operation per benchmark thread,
three seconds per measurement. No IPsec service ran during these trials.

Means of two measurements per count (raw samples retained):

| Threads | 2 instances Gb/s | 16 instances Gb/s | 2 instances p99 µs | 16 instances p99 µs |
|---:|---:|---:|---:|---:|
| 1 | 0.525 | 0.523 | 43.36 | 42.98 |
| 8 | 4.342 | 4.320 | 23.25 | 24.21 |
| 32 | 9.523 | 10.304 | 52.81 | 66.62 |

At 32 threads the observed aggregate bandwidth increased **8.2%**, while median
request latency improved and p99 worsened. Benchmark process CPU time rose from
15.07 to 27.99 CPU-seconds per approximately three-second run, across all threads.
That is about 86% more process CPU time, or 72% more per byte. It is not total
system CPU accounting and excludes some interrupt work. These short samples
show a throughput/CPU/tail-latency tradeoff, not a universal performance win or
proof of why CPU time changed. One/eight-thread rates were effectively unchanged.
All benchmark results reported zero errors. The final state restored 16 instances.

The separate A direct smoke measurements are candidate-only, not an A/B gain:
0.629 / 4.486 / 6.430 Gb/s at 1 / 8 / 32 threads respectively.

## IPsec acceptance and remaining limits

Sixteen AES-256-GCM child SAs were restored: eight to each 680, with the 3400
using 32 crypto sessions spread two per instance; each 680 used 16 sessions
spread one per instance. Encryption endpoints were only the three Edge boxes.
The existing VM generated/received plaintext traffic.

Fifteen-second, sixteen-flow unpaced TCP acceptance trials, route MTU 1440:

| Direction | Aggregate received Gb/s | TCP retransmissions | 3400 ESP queue-full drops |
|---|---:|---:|---:|
| 3400 encrypts, 680s decrypt | 7.554 | 4,476 | 0 |
| 680s encrypt, 3400 decrypts | 7.649 | 8,599 | 314 |

The reverse IPv4 input-queue drop counter also advanced by 314; these are
potentially overlapping accounting of the same drops, not 628 distinct drops.
Both 680s had zero measured input-queue drops, receive-missed packets, outer
fragmentation, authentication failures, or replay rejections in these trials.
These are candidate acceptance results, **not** a controlled network improvement
comparison. Retransmissions and reverse queue drops remain unresolved; this
change does not establish that the original delivery problem is fixed.

No crash or heartbeat failure was observed during this bounded validation.
This does not establish long-duration stability. Mixed polling/IRQ allocation
was exercised by configuration and synthetic tests, but simultaneous real
compression/asymmetric workloads, SR-IOV, CPU hotplug, and other hardware are
not physically validated here.

## State and next decision

Both 680s use temporary boot environments with previous fallbacks retained.
The 3400 uses runtime-loaded modules; its boot files and kernel were untouched.
Lab tunnels are restored and production isolation remains in place.

Keep this as an experimental option. A useful next controlled matrix would
compare 2/4/8/16 instances with identical established SAs, throughput, system
CPU accounting, latency, and queue/retransmission counters. Do not interpret
automatic maximum bank allocation as an already proven production optimum.
