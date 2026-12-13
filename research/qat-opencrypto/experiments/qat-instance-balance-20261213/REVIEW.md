# QAT session instance selection experiment — 2026-12-13

## Observed problem

The complete OCF baseline selects `cyInstHandles[PCPU_GET(cpuid) % numCyInstances]`
at session creation. A daemon creating many independent sessions on one CPU can
concentrate them on one hardware queue pair. This does not establish that all
QAT latency or retransmissions have the same cause.

On physical Edge 680 A, a low-rate DTrace probe of `qat_ocf_process` identified
14 distinct active tunnel sessions on one instance and two on the other.
The probe emitted only session/instance identities and counts, no keys or data.
Evidence: `../qat-retry-wakeup-20261213/session-placement.txt` and `.d`.
An earlier loaded sample showed QAT interrupt threads at 99.06% and 10.15%.
No performance measurements from the packet-tracing interval are used.

## Candidate

The default remains creator-CPU placement (`hw.qat_balance_sessions=0`).
Mode 1 selects the instance with the fewest active/retiring OCF sessions;
equal counts use a rotating starting point. Selection and count changes share
the existing `state_mtx`. Allocation failures do not increment counters.
Immediate and deferred reclamation decrement only after hardware contexts are
removed. The retired record remains allocated until its instance is accounted.
Existing sessions never migrate. No per-packet selection or additional packet
path lock is introduced. `dev.qat_ocf.0.instance_sessions` exposes a locked
snapshot for validation; formatting occurs after releasing the locks.

Session count is a proxy, not a measurement of packet load. Unequal rates and
alternating inbound/outbound SA creation can still produce unequal utilization.
The candidate needs directional tunnel validation before acceptance.

Linux's `qat_crypto_get_instance_node()` similarly chooses an instance using
reference counts after device/NUMA selection. This experiment changes only
instance selection inside FreeBSD's already-selected OCF device, not NUMA or
device selection. Reference:
https://raw.githubusercontent.com/torvalds/linux/master/drivers/crypto/intel/qat/qat_common/qat_crypto.c

## Build and physical correctness

The exact FreeBSD 15.1 wakeup baseline was reproduced:
`bcc442659a145631b9d1c0b2ef571e04d09e4ec88c268b93fac4abb91174a328`.
Candidate:
`287ea467248188a29d61ca4ff381089cabefb6fcc8c6a3a2b3db29a9e5907bb8`.
See `build.sh`, build logs, `placement-only.patch`, and `a-stage.txt`.
Runtime-only A deployment; boot module and B/3400 are unchanged.

`instance-balance-reference-20261213-144928` creates 32 independent sessions
sequentially with the creator pinned to CPU 0, then restores its full affinity
before starting reference workers. Old/new/old/new, both AES-128/256-GCM:

* Original placement: 32/0 every time.
* Candidate placement: 16/16 every time.
* 30,720 encrypt/decrypt operations matched independent OpenSSL references.
* 1,024 deliberately corrupted tags were rejected.
* Both per-instance counts and active sessions returned to zero after each phase.
* No QAT heartbeat failures.

## Unpinned tunnel return control

`a-instance-placement-20261213-145033` ran four 40-second unpaced forward
tests, recreating A's eight child SAs each time, same module/core/affinities.
B and the 3400 were unchanged. All 16 child SAs were up for each trial.

| Selector | A session counts | A Gb/s | B Gb/s | Aggregate Gb/s | A p95 ms |
|---|---|---:|---:|---:|---:|
| Creator CPU | 10/6 | 3.627 | 3.275 | 6.902 | 22.9 |
| Least sessions | 8/8 | 3.563 | 3.263 | 6.826 | 47.8 |
| Creator CPU | 14/2 | 0.101 | 3.238 | 3.339 | 2306 |
| Least sessions | 8/8 | 3.269 | 3.252 | 6.520 | 43.1 |

The 14/2 placement reproduced the earlier collapse; the 10/6 control was
already competitive. This is avoidance of a pathological configuration, not
evidence that all balanced workloads run faster. SPI/flow hashing changes
with recreated SAs, so a pinned-creator return control follows. The final
balanced trial lost one of 120 A latency probes, while the collapsed trial
lost two B probes; do not describe saturation as loss-free. The first trial
had 23 router IPv4/ESP queue drops; the other three had zero. No new observed
ESP authentication/replay failures or physical 680 receive misses.

The severe overload collapse with concentrated sessions also requires a
native-backpressure/compatibility comparison on the same SAs. Balancing does
not remove the obligation to handle one hot instance sensibly.

### Pinned-creator control

`a-instance-placement-pinned-20261213-145446` pins only charon during SA
creation, then restores its full CPU mask **before** traffic. Network workers,
interrupt affinity and traffic endpoints are unchanged. This reproduces a
daemon creating all sessions on one CPU without restricting its runtime work.

| Selector | A sessions | A Gb/s | B Gb/s | Aggregate Gb/s | A p95 ms |
|---|---|---:|---:|---:|---:|
| Creator CPU | 16/0 | 0.0788 | 3.2383 | 3.3171 | 2491 |
| Least sessions | 8/8 | 3.3678 | 3.2505 | 6.6183 | 103 |
| Creator CPU | 16/0 | 0.0652 | 3.2513 | 3.3165 | 5882 |
| Least sessions | 8/8 | 3.7089 | 3.2622 | 6.9710 | 35.8 |

All 120 latency probes per peer returned in each trial. Retransmissions were
2308/23646/3810/16837; the collapsed cases carry far less traffic, so their
lower retransmission counts are not evidence of better delivery. The final
balanced case had 620 router IPv4/ESP queue drops; the first three had zero.
There were no observed ESP authentication/replay errors or 680 receive-ring
misses. These are exact lab configuration results, not device-wide ceilings.

The original-policy concentration is real, but the severity may involve our
experimental native OpenCrypto path. The next comparison retains the same
16/0 sessions while switching only native versus EAGAIN compatibility handling.

The matching FreeBSD 16 QAT build reproduced the installed pfSense module
`0edf1876812e77bd68a84e4029608fb63ccc9380a3efaf38008004993719c446`.
The compiled, not-yet-deployed 16 candidate is
`50a676caf64b65fe8b811b4a27251448fd0272afdda8bbabd9a06a9b24f21808`.
This does not establish that a public OpenCrypto kernel is safe for pfSense;
only this previously validated QAT-module build environment was reproduced.

No upstream submission or general performance claim is authorized by these
experiments. Broader physical validation is still in progress.
