# Wholly blocked queue scan fast path

Experimental candidate; physical return controls passed on Edge 680 A.

The queue worker holds `crypto_q_mtx` while walking the request list. When all
requests belong to one blocked driver, the scan cannot find runnable work yet
walks every entry. A concentrated QAT workload produced severe contention on
that mutex in the native backpressure path. The candidate tracks the number of
queued requests separately from per-driver queued/worker-owned counts. At the
start of a worker iteration no invocation remains outstanding; equal total and
head-driver pending counts prove that every queued request has that driver.
If it is blocked and not in cleanup, the worker goes through its normal sleep
path without scanning. Mixed-driver queues and cleanup retain normal behavior.

`kern.crypto.blocked_driver_fastpath` is an old/new diagnostic selector.
Accounting is maintained in both modes. No request ordering, migration, or
unblock-generation rule changes. This builds on the earlier experimental
OpenCrypto accounting series; it is not a standalone stock-source patch.

A one-boot ZFS environment preserves the previous fallback. Kernel SHA-256:
`bc77667a4862fb3548fdb3ff6c75efd8db359a7034fe5e3b2cfdfa9e13c2d7d1`.
The null-cipher fixture adds an independent second driver to verify that a
ready driver behind a blocked one is not incorrectly skipped. Twenty tests
across off/on/off/on passed 6,144 requests, including 1,024 migrated requests,
with zero errors or external wakeup rescues. The fast-path counter advanced
only in enabled phases. Mixed-driver tests intentionally allow cross-driver
bypass and verified 64 completions before releasing the first driver.

The initial cleanup command used the wrong diagnostic module filename; the
test results themselves passed. Corrected cleanup unloaded the idle module.
Neither compilation nor these lifecycle tests alone establishes a throughput fix.

## Physical same-session control

`a-forward-blocked-max-20261213-151807`: sixteen TCP streams through the
3400 to both 680s, 40 seconds per trial, unpaced. A's eight child SAs were
created with charon pinned to CPU 0, producing 16/0 crypto-session placement;
charon's full CPU affinity was restored before traffic. No SAs or binaries
changed between the four trials. Only `blocked_driver_fastpath` changed.
Native backpressure and admission fairness stayed enabled, and callback
notification coalescing stayed disabled. B and the 3400 were controls.

| Fast path | Aggregate Gb/s | A ping p95 ms | TCP retransmissions |
|---|---:|---:|---:|
| Enabled | 5.4198 | 30.3 | 3891 |
| Disabled | 3.4898 | 871 | 11983 |
| Enabled | 5.4549 | 59.0 | 9472 |
| Disabled | 3.4297 | 1698 | 2784 |

All 120 pings per peer returned each trial. Router IPv4/ESP queue drops,
peer receive misses, authentication failures and replay rejections stayed
zero. Lower retransmission counts in a collapsed trial are not evidence of
better delivery: the trial transferred far less data. The selector was
restored to enabled after the matrix. These are aggregate end-to-end rates,
not direct QAT throughput or the 3400's independent capacity.

A separate 20-second CPU-0 DTrace diagnostic observed request-queue mutex
acquisition duration of 5,245,179,330 ns with the fast path versus the earlier
17,786,678,286 ns without it. Tracing affects workload behavior; this supports
the mechanism but is not an additional controlled performance trial. Acquisition
duration includes spinning and scheduling. The candidate reduces, but does not
eliminate, contention. Balanced placement, rekeys, and broader hardware
acceptance remain distinct tests.
