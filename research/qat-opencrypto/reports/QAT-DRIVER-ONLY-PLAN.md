# QAT driver-only improvement plan

Prepared December 13, 2026 for Mark Hannis. This plan makes an unmodified,
supported OpenCrypto implementation the deployment target. Our framework
patches remain a separate experimental track. No new DCO or PR is authorized.

## Objective and boundaries

Keep the proven QAT hardware/correctness repairs, reduce retry-induced
reordering and wasted work, and improve useful IPsec delivery on C3xxx and
C62x without requiring our modified OpenCrypto kernel. Preserve low-load
latency, bounded memory, correct cryptography and recovery after pressure.

A QAT change cannot be assumed to fix every retransmission. The 3400 has
separately measured NIC receive-buffer loss and post-decryption network-queue
loss. A driver may influence bursts reaching those stages, but that causal
link must be demonstrated. Do not hide those counters behind aggregate Gb/s.

The existing two PCIe MPS commits are already submitted; do not resubmit them.
Keep the independent lifecycle/DMA fixes and their per-fix proof in the
existing validation tracker. Preserve the qualification about the machine
checks' sole cause rather than claiming the entire crash mechanism is proved.

## What the evidence already says

| Finding | Consequence for this plan |
|---|---|
| Compatibility retry can complete a request with EAGAIN, causing IPsec to redispatch it | New submissions can pass a retried request; instrument ordering at driver entry, hardware submission, completion and IPsec output |
| Native ERESTART mode exposed OpenCrypto blocked-queue contention in a deliberately concentrated workload | Do not make that mode or our core patches a dependency of the driver-only build |
| The previous prepared-cookie FIFO reduced A's mean delivery by about 14.1%; its cookie pool still exhausted | Do not revive it unchanged; explain and measure the overhead before replacing it |
| Least-session allocation avoids creator-CPU concentration, but rekeys can leave unequal surviving counts | Keep it a separately controlled candidate; equal session counts do not prove equal load |
| C62x tracing observed groups up to 511 callbacks, with a 1.457-ms maximum entry-to-last-callback span | This is an instrumented partial duration, not proof that response batching causes drops |
| Queue-size controls included loss-free returns at the original limit | Keep the 1000 input-queue baseline; a larger queue has not earned acceptance |
| Untraced sampling found software loss around 15 seconds into a run | The observed problem is not confined to startup |

The historical FIFO rates used ephemeral TCP ports. Retain that qualification:
the regression is a reason to reject that candidate, not a precise forecast
of a replacement's benefit. New comparisons verify fixed TCP tuples and SPIs.

## Ordered work

### 1. Establish a clean driver-only control

Create a separate test boot environment using the appliance's retained stock
kernel and the QAT correctness bundle. Keep native framework backpressure off,
completion-notification coalescing off, and all unrelated settings fixed.
Record both the kernel and every QAT module hash; confirm no private/new
OpenCrypto symbols are required. The current experimental QAT module imports
the standard crypto API, but this alone does not establish runtime acceptance.

Compare the baseline OS against known upstream fixes before attributing any
new fault to our driver. For example, FreeBSD commit
[cb9e8ccf4f](https://github.com/freebsd/freebsd-src/commit/cb9e8ccf4ff0919a7b1e1801e3c0a5a0f4bc11a8)
fixes an ordered-request redispatch problem in OpenCrypto. The retained 15.1
experimental source does not contain that flag-clear change. Its presence
in the installed pfSense kernel has not been established. Record this as an
upstream baseline issue, not an original QAT fix or justification to quietly
add another custom framework patch. Cover async/ordered migration explicitly.

Use the existing eight-child-per-680 topology: 3400 plus both physical 680s,
with the D-1528 VM only generating/receiving plaintext. Keep QAT enabled and
IPsec-MB disabled. Save stock-core controls separately from experimental-core
results; do not compare them as though only one driver flag changed.

### 2. Measure the cost and ordering boundaries inside QAT

Add low-cost, per-instance diagnostic counters, disabled or read-only in the
normal path where possible. Distinguish unique retained requests from retry
attempts. Record cookie shortages, session-update shortages, full-ring
responses, outstanding requests, queue high-water marks, doorbell writes,
worker activations and time awaiting hardware space.

Use bounded diagnostic traces to identify where requests first change order.
Keep tracing runs separate from benchmarks. Measure the rejected FIFO's
allocation/DMA, locking, wakeup and repeated-submission costs; do not assume
that its extra worker alone explains the regression.

Decision gate: prioritize the resource path actually exercised. If a trial
has no QAT retry/resource-pressure events but loses packets later, do not
claim a local retry queue resolves that loss.

### 3. Prototype a lightweight per-instance pending queue

This is the principal driver-only candidate, subject to the preceding data.
Queue request references before expensive hardware-cookie allocation/DMA
preparation when resources are unavailable. Allocate scarce prepared cookies
only when work is ready to submit. Unlike the rejected design, waiting work
must not consume the same finite pool needed to make hardware progress.

* Preserve the existing direct fast path when no backlog exists.
* New requests must not bypass an older retained request on the same instance.
  Preserve observed per-session admission order; do not impose a global order
  across independent tunnels or promise to repair pre-driver reordering.
* Use a short per-instance lock and a single scheduled drain operation. Never
  sleep in CRYPTODEV_PROCESS and never hold the queue lock through expensive
  DMA preparation or crypto_done callbacks. Serialize QAT API access using
  its required instance locking.
* At hardware-full, retain the head and resume on resource recovery instead
  of repeatedly destroying/rebuilding it and sending it through EAGAIN.
  Cover cookie and session-update shortages too; fixing only ring-full is
  insufficient.
* Define ownership from acceptance through exactly one crypto_done. Queued
  work counts as outstanding for session teardown, detach and reset. Preserve
  existing asynchronous lifetime rules and DMA-unmap/error cleanup.
* Coalesce drain scheduling and maintain a bounded recovery deadline. Prove
  that completion racing worker shutdown cannot strand retained work.

**Overload is an explicit design gate.** A bounded queue cannot absorb an
unlimited producer without admission failure or backpressure. Native ERESTART
would again depend on the framework path we are avoiding; EAGAIN redispatch
can reintroduce the ordering issue. A terminal resource error reported through
crypto_done (with consumer behavior verified) is a candidate full-queue
policy, not a silent success. It may drop IPsec packets under genuine overload.
Measure and disclose this tradeoff. If acceptable correctness and delivery
cannot be obtained with bounded driver-local ownership, reject the design
rather than quietly relying on a modified core or allocating without bound.

### 4. Reduce submission overhead as a separate change

The existing path calls cpaCySymDpEnqueueOp with performOpNow true for each
request. The Intel API provides deferred enqueue and cpaCySymDpPerformOpNow,
as well as a batch-enqueue API. Evaluate a small, bounded batch while draining
an already-present backlog, followed by one hardware notification.

Do not deliberately delay an isolated request to fill a batch. Flush every
successfully enqueued group on normal exit, partial enqueue, resource shortage,
disable and shutdown. The DP API is not thread-safe: preserve instance
serialization. Test partial errors and a last request with no subsequent
traffic so an omitted doorbell cannot leave work indefinitely pending.

Keep this separate from pending-queue admission and compare one variable at a
time. Batch size, wakeups and latency must be measured; fewer doorbells alone
are not an improvement if throughput or tail latency regresses.

### 5. Keep placement and interrupt-budget ideas separate

Validate the existing least-session allocator on stock OpenCrypto, first on
both 680s, then on the 3400's C62x instances. Include asymmetric session close/
refill and rekeys. Do not migrate active hardware sessions or infer packet
balance from a session-count statistic.

A QAT response-processing budget is lower priority. Only prototype it if
timed counters/traces tie sustained callback draining to downstream service
delays. Any budget requires a proved rearm/reschedule path: no stranded
responses, lost interrupts, interrupt storm or pending reset work. The current
511-callback observation by itself is not enough to justify changing this.

## Validation and acceptance

For each candidate, compile against each matching target environment, then
test on 680 A, 680 B and finally 3400. Never replace the pfSense kernel with
a generic FreeBSD build. Use the established C62x module build process and
explicit ABI/runtime checks; framework experiments remain separate.

| Layer | Required evidence |
|---|---|
| Cryptographic correctness | AES-128/256-GCM against an independent implementation; invalid tags; relevant CBC/hash paths where code changes touch them; no unexpected errors |
| Resource/lifetime | Forced ring, cookie and session-update shortages; queue cap; partial DMA failures; close/refill; detach/reset; exact-once completion; bounded recovery; allocations and pending counts drain |
| Ordering | Per-session admission/submission/completion observations under actual pressure; header-only ESP sequence samples with capture-drop accounting |
| Normal networking | Fixed TCP tuples, unchanged SAs within comparisons, same cipher/MTU/endpoint version, forward and reverse, both peers reported individually |
| Pressure and latency | 5 Gb/s offered load, saturation, bursts, many tunnels, rekeys, loaded p50/p95/p99 with sufficient samples, CPU/queue/NIC counters |
| Direct QAT | Packet-sized and larger buffers, multiple concurrency levels; diagnostic headroom only, not a substitute for IPsec |
| Return control | Same-binary selector where practical; baseline/candidate/baseline/candidate and further repeats only if necessary to resolve measured variance |

Success means repeatable improvement beyond baseline variability: less
retry-induced reordering/retransmission at comparable delivery, or higher
delivered throughput without meaningful latency/loss regressions. Normalize
retry/retransmit observations by work delivered so a collapsed run cannot
appear better merely because it moved fewer packets. Set numerical noise/
latency tolerances from the control data before judging the candidate.

Reject regressions, unbounded memory, silent error loss, indefinite retained
requests, or dependence on unmodified-framework behavior already known unsafe.
If QAT-local changes pass but NIC/network-queue loss remains, report that
boundary honestly and stop attributing those losses to the driver.

## Deliverables and present state

Each accepted change gets an independent diff, original-code explanation,
hardware applicability, exact build hashes, physical controls, failures,
limitations and Linux analogues only where actually established. Keep code,
sanitized measurements and the rejected alternatives in the research branch.
Prepare a driver-only deployment/rollback procedure after acceptance, not a
release package that bundles exploratory selectors by accident. Upstream
submission still requires Mark's separate review and authorization.

At this planning checkpoint both 680s are in isolated experimental one-boot
environments; their stock environments remain the next-boot fallbacks. B just
passed 20 queue tests (6,144 completions), 30,720 reference crypto operations
and 1,024 invalid-tag checks, and its eight lab child SAs are restored. This is
experimental-core correctness evidence, not a completed stock-core comparison.
The next implementation task is the clean stock-core control and the cost/
ownership design review above, not additional changes to OpenCrypto.

Primary API references: [FreeBSD crypto_driver(9)](https://man.freebsd.org/cgi/man.cgi?manpath=FreeBSD+16.0-CURRENT&query=crypto_driver&sektion=9)
and the retained Intel `cpa_cy_sym_dp.h` API documentation. Development and
this plan are AI-assisted; no new human sign-off is implied.
