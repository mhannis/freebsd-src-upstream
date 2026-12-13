# Native QAT fallback wakeup correction

AI-assisted lab candidate; no DCO sign-off, public commit or PR. This repairs
our experimental native-backpressure extension, not stock Intel QAT code.
The previously rejected prepared-cookie FIFO and notification prototypes are
not included in this module.

## Defect in the experimental extension

The existing timer worker calls `crypto_unblock()` and then clears
`retry_pending`. A newly runnable request can retry between those operations,
set a new pending marker, and have the old worker erase it. Completion-driven
wakeup then may miss that newer marker. A separately armed timer still exists;
this is not by itself proof of an indefinite hang or the observed machine checks.

Also, every retry schedules a positive one-tick timeout. FreeBSD's
`taskqueue_enqueue_timeout_sbt()` resets a positive timeout even if already
armed. Repeated producers can therefore move the fallback deadline later.
Negative ticks preserve the existing deadline when already armed, and arm a
new timer when none is present. This is read directly from the retained
`sys/kern/subr_taskqueue.c` implementation.

## Exact change

Clear the consumed marker before publishing the unblock, then use a negative
one-tick fallback. A runtime diagnostic selector captures the mode once per
worker call to compare old/new ordering without changing the module or SAs.
Two counters record timer requests/executions. The final upstream patch, if
approved, should omit the old-mode selector and testing counters.

This does not replace the independently tested OpenCrypto unblock-generation,
queue-fairness or unregister-wakeup repairs. In particular, it must not be
advertised as making an arbitrary unmodified pfSense kernel support the full
native-backpressure protocol safely.

## Build and deployment boundary

The complete 3400 OCF baseline port to FreeBSD 15.1 reproduced SHA-256
`91793553c774ba58f616ff4de40068c76161c245d461b39576afc3c73f35792c`.
The candidate built without warnings/errors:
`bcc442659a145631b9d1c0b2ef571e04d09e4ec88c268b93fac4abb91174a328`.

It is runtime-loaded only on isolated 680 A with its fixed OpenCrypto kernel
`043a842088fa491077988d505362cee724047f948b773e5353549ac721046dcf`.
Boot `/boot/modules/qat.ko` remains the earlier native module
`67a37264ff52fa15f9d259ecb16749640960441b35a2fd2c393b15c499f8c520`.
That earlier module is a narrower OCF baseline: whole-binary comparisons are
not attributable solely to the wakeup correction. Same-candidate selector
comparisons isolate the wakeup behavior. B and the 3400 are unchanged.

## Physical evidence so far

`../../results/retransmission-path-20261213/retry-wakeup-reference-20261213-143353`
ran old/new/old/new modes with native backpressure enabled. AES-128/256-GCM,
32 concurrent workers sharing a session, changing AAD lengths, independent
OpenSSL ciphertext/tag comparisons, and invalid-tag checks all passed.
The eight cases plus a post-reenable case verified 34,560 operations and
rejected 1,152 deliberately invalid tags. Before that final case, counters
recorded 36,152 real session-resource retries and 4,426 timer executions.
No active sessions remained, and QAT heartbeat failures stayed zero.

Disable was refused with an open session. After close, disable/re-enable
succeeded and the additional shared-session reference case passed.

These tests exercise the retry path but do not deterministically reproduce
the specific lost-marker interleaving or establish a throughput improvement.
Same-runtime unpaced tunnel comparison completed in
`a-forward-wakeup-max-20261213-143503`: fixed/old/fixed/old delivered
3.709/3.421/3.375/3.712 Gb/s aggregate. A's loaded p95 was
199/1056/2647/579 ms. This does not demonstrate a performance benefit.
The subsequent fairness on/off/on/off control delivered
3.512/3.533/3.437/3.539 Gb/s; throughput remained poor even with fairness off.
Both matrices had zero observed 3400 IPv4/ESP queue drops.

A loaded sample showed one QAT interrupt thread saturated, and later low-rate
session tracing found a 14/2 distribution across the two QAT instances.
The next controlled experiment isolates instance placement; see
`../qat-instance-balance-20261213/REVIEW.md`. Do not attribute these throughput
results to a wakeup-race fix. Deterministic interleaving and broader lifecycle
acceptance remain separate work.
