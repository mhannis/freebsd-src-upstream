# Native retry notification contention — 2026-12-13

This is a correction under investigation in **our experimental native
backpressure extension**, not a claim that stock QAT has this exact defect.

## Controlled reproduction

With the placement candidate loaded but creator-CPU selection enabled, pinning
charon only during creation places all 16 A crypto sessions on instance zero.
Its full CPU affinity is restored before testing. Same sessions/module/core,
native on/off/on/off (`a-forward-native-max-20261213-145943`):

| Native backpressure | Aggregate Gb/s | A p95 ms | TCP retransmits |
|---|---:|---:|---:|
| On | 3.3016 | 6685 | 1927 |
| Off (EAGAIN compatibility) | 6.1514 | 7.77 | 169756 |
| On | 3.3283 | 2207 | 2059 |
| Off (EAGAIN compatibility) | 6.1367 | 7.31 | 171432 |

B remained the unchanged simultaneous peer. No router IPv4/ESP queue drops
were measured in these four trials. Large retransmission counts in compatibility
mode remain a problem; falling back is not a complete ordering/throughput fix.

`hot-instance-profile-20261213-150337` sampled CPU 0 at 97 Hz while running a
separate diagnostic workload. The dominant stack was `lock_delay` below QAT's
response handler (1567 samples at one PC, plus other lock-delay PCs).
`hot-instance-locks-20261213-150505` then traced mutex slow acquisition on CPU 0:

* `crypto op queues`: 17,786,678,286 ns cumulative acquisition duration in the
  20-second tracing window; 45,824 slow entries from QAT callback `crypto_unblock`.
* QAT cookie pool: 38,030,839 ns.
* Crypto return queues: 26,920,451 ns.

Acquisition duration includes spinning/scheduling; it is not pure CPU-cycle
accounting. These diagnostic workloads are not performance comparison trials.
Trace files contain symbols, mutex names and counters, not keys or payloads.

## Diagnostic candidate

The old completion callback observes `retry_pending` but leaves it set until
the fallback task runs. Every intervening completion can call `crypto_unblock`,
contending on the global OpenCrypto queue mutex. The candidate consumes a
published notification with CAS before issuing that wake; a newer retry can
publish another marker. The independently armed fallback timeout is retained.
The already-present core unblock generation fix remains necessary for the
native-mode comparisons; this does not make arbitrary stock cores equivalent.

`hw.qat_retry_coalesce=0/1` selects old/new behavior in the same binary. The
new callback wake counter is identical instrumentation in both selector modes.
Default is zero pending hardware acceptance. Placement remains disabled for
this experiment so balancing cannot hide the concentrated-instance problem.

Baseline reproduced:
`287ea467248188a29d61ca4ff381089cabefb6fcc8c6a3a2b3db29a9e5907bb8`.
Candidate:
`b6137256083a559c0e5628f8dedc2cc66bb56368b50c3f699faecf1a0ccf67e6`.
Only A is runtime-loaded. Boot image, B and the 3400 are unchanged.

## Result: not accepted as the bottleneck fix

`retry-notification-reference-20261213-150607` passed 34,560 independent
AES-GCM operations and rejected 1,152 invalid tags across the selector control
and post-reenable check. Live-session disable rejection and later reenable
passed, with no heartbeat failures.

`a-forward-notification-max-20261213-150654` kept all sixteen sessions on
instance zero and native backpressure enabled. Coalescing on/off/on/off:
aggregate 3.3226/3.3215/3.3128/3.3129 Gb/s; A p95
4470/2224/3652/6080 ms. There was no meaningful recovery. This candidate is
not accepted as a fix and its selector is now off.

The next experiment targets the lock holder: OpenCrypto scans every pending
request under its queue mutex even when every request belongs to one blocked
driver. See `../ocf-blocked-fastpath-20261213/` for the single-driver blocked
scan fast path and its separate physical acceptance work.
