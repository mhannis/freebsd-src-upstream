# OpenCrypto backlog admission experiment — December 13

This is an unsubmitted FreeBSD 15.1 experiment for Edge 680 A. B stays on
the existing control kernel/module. The 3400 stays on compatibility retry.

The kernel adds a per-driver pending count to the previously tested unblock
generation repair. Enqueue increments the count; a worker retains its count
while calling the driver outside the queue lock. ERESTART reinsertion keeps
the count. Acceptance/migration/completion releases it. A driver capability
reference spans the invocation so immediate callbacks/session release cannot
invalidate the metadata subsequently used for accounting. The worker does
not dereference a completed cryptop after the driver returns success.

Direct dispatch and synchronous-driver task dispatch defer when they observe
a backlog. The diagnostic sysctl `kern.crypto.queue_fairness` selects this
admission check; accounting remains active in both modes. This does NOT
promise total ordering for concurrent submissions already admitted before a
backlog appears, nor ordered hardware completions. It targets sustained
fresh-request bypass of an established queue. It may expose a single-worker
throughput limit: physical performance testing is required before promotion.

The companion QAT module uses the already tested native retry implementation,
normal 1,026-cookie pools, a runtime compatibility selector, and three
fail-path-only retry counters. It is based on the currently deployed 680
control source, not the newer separate correctness-series source. All other
QAT dependency modules stay unchanged. The control module rebuilt exactly to
`c39f3ae5d38794968812314be9e4b57ccdaaad8ab4165ffd9b68b15cc55e155a`.

Artifacts:
- Kernel: `b2ee1e0b7a4724a8a7c08e8e0cfcca8cc29768312e08227ead23a9467966fd31`
- Native QAT: `67a37264ff52fa15f9d259ecb16749640960441b35a2fd2c393b15c499f8c520`
- Recursive one-boot BE: `crypto-fair-a-20261213`; default retained as rollback.

The first module build reused an object from the same timestamp second and
produced the unchanged control hash. It was rejected before deployment. The
build script now explicitly cleans before the candidate build and checks
both a differing hash and the candidate sysctl symbol. Complete build logs,
source, incremental patch and staging hash verification are in this directory.

Acceptance requires successful physical crypto verification, evidence that
retries actually exercise the path, repeated same-boot routed comparisons,
and clean queue recovery after load. These results are recorded separately;
building or booting successfully alone does not establish a fix.

## Later lifecycle revision

The running A kernel is now `kernel-unregister`, SHA-256
`043a842088fa491077988d505362cee724047f948b773e5353549ac721046dcf`,
in one-boot BE `crypto-unreg-a-20261213`. QAT is unchanged. A separate missing
wakeup during blocked-driver unregister was reproduced on stock FreeBSD and
the earlier candidate, then repaired and validated on A. The diagnostic does
not unregister QAT; it uses independent null-cipher sessions. V1 source/module
are archived as `ocf_queue_test-v1.*`; v2 adds async/batch admission checks.

See [lifecycle evidence](../../results/retransmission-path-20261213/UNREGISTER-WAKEUP.md)
for all original/fixed trials, exact scope, matched binary identities and
rekey-under-load results. `unregister-wakeup-review.patch` is a standalone
style-clean review diff with only a comment-format change from tested code.
`lifecycle-artifact-hashes.json` records artifact hashes. All diagnostics are
unloaded. Public FreeBSD 16 was compile-tested only; no pfSense kernel was
replaced. No branch/PR/DCO submission was made in this phase.
