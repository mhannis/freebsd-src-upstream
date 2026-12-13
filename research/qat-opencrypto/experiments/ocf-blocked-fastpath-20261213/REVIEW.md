# Wholly blocked queue scan fast path

Current candidate only; physical traffic acceptance is in progress.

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
Neither compilation nor these lifecycle tests establishes a throughput fix.
