# QAT pending-worker ring-credit experiment

This is a separate experimental change on the rejected first pending-queue
candidate, not an established stock-driver bug fix. No OpenCrypto changes.

## Reason for the experiment

Under the concentrated 16/0 fixture, version 1 ran its worker about 3.9 million
times per 30-second trial and recorded about 3.9 million resource retries.
The callback in retained FreeBSD 15.1 `adf_handle_response()` runs before
`atomic_dec(ring->inflights)`. The same ordering exists in the inspected 16
tree. Therefore an OCF completion notification can wake another CPU before
that response releases a ring slot. This ordering is not itself declared a
defect, and the candidate does not move lifetime accounting before callbacks.

The existing `icp_sal_SymGetInflightRequests()` API reports ring capacity and
inflight count. Before scheduling a worker, the candidate can require a bounded
number of free slots, clamped to capacity and 64. This is only an advisory
wakeup gate; hardware submission remains serialized and may still return RETRY.
Zero preserves the first candidate's scheduling. The matched experiment uses
0/32/0/32 with the pending queue enabled throughout.

An independent earliest one-tick timer remains mandatory. The current callback
may be the last one, a resource failure may have no completion, or a count may
change immediately after sampling. A per-instance flag avoids requesting that
fallback on every suppressed notification. Diagnostic counts distinguish
suppressed credit wakes, actual worker runs, and submission retries.

## Build and correctness

The control reproduced version 1's module hash. The new 15.1 artifact is
`ae63af87a449e1e9e6eff398b77623eba9a5887970d7a2d79da194f6e632417d`.
It was runtime-loaded on isolated A with its stock kernel unchanged; boot
artifacts and B/3400 were unchanged. Both compilation logs are warning-free.

`pending-correctness-a-20261213-171640` passed 33,360 independent AES-GCM
operations and 1,112 invalid-tag rejections with credit threshold 32, including
forced shortages, terminal-error cleanup, capped admission and later recovery.
`pending-cbc-a-20261213-171802` passed another 2,000 independent AES-128/256-CBC
encrypt/decrypt and SHA-256 HMAC comparisons with the queue off/on, including
finite prepared-head retry injection. All reported zero unexpected errors.
These do not establish hardware-reset recovery or production readiness.

Traffic acceptance is recorded separately in the pending queue's TRAFFIC.md.
The completed concentrated-session controls show a 19.74% A delivery gain
versus the first queue and an 8.82% gain versus queue-disabled compatibility
submission. The latter was a separate same-module off/on/off/on comparison
with fixed TCP tuples and unchanged A/B SPIs. Saturation still causes explicit
queue-full drops; latency is not uniformly improved. Normal-load acceptance
and independent ESP-ordering evidence are still outstanding at this checkpoint.

An improvement relative to a rejected queue is insufficient: any retained
candidate must also beat the normal compatibility baseline and avoid a normal-
load regression. Lower retransmissions have not yet been independently proven
to mean fewer out-of-order ESP packets for this particular implementation.

Development and documentation are AI-assisted; no new human DCO or PR approval.
