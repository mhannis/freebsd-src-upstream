# Linux and Intel QAT design review — December 13, 2026

This is a source review and implementation priority list, not a claim that a
new-generation driver can replace the C3xxx/C62x driver. Source snapshots and
blob identifiers are in sources.json. The Linux revision inspected is
e1a93c1918306748a44cba93fdb3acc0cbfc2c68; Intel qatlib is
8db84f1a93f5e54493ae7c19f86c8669cd7405ff (26.08 release history).

## Findings and applicability

| Mechanism | What the source actually does | Decision for these appliances |
|---|---|---|
| Backlog admission and ordering | Linux checks backlog/near-full state, retries the decision under its backlog lock, and drains pending requests from completion processing | Useful design precedent; our bounded queue must retain FreeBSD completion/error semantics |
| Early pressure threshold | Linux's ordinary backlog path starts above 80% of ring capacity | Potential experimental admission threshold, not a universal optimal value; distinct from our minimum-free wake threshold |
| Last-completion race | Intel fixed the race between deciding to backlog and the final callback draining it | Preserve the generation handshake and independent recovery timer; do not copy the older broken admission sequence |
| Batched submissions | Intel DP APIs reserve descriptors separately from updating the hardware tail | Already available in retained FreeBSD code; use the existing API rather than porting a new transport |
| Single-owner queue pairs | qatlib optionally removes submission/poll locks only with exclusive ownership | Prototype exclusive ownership of submission AND session retirement; producer queue and DMA lifetime synchronization remain |
| Completion quotas and MMIO economy | qatlib DP polling accepts a response budget and amortizes head writes | Useful later experiment, but the interrupt rearm protocol needs its own proof; not a drop-in polling loop |
| NUMA and least-used instances | Linux selects a nearby device and an instance with a lower reference count | Supports our separately tested session-placement approach; refcounts are not live byte/load counters |
| Gen4/Gen6 telemetry | Firmware provides internal utilization/latency counters; Gen6 adds ring idle duration | Instrument analogous software intervals on old devices; do not claim the firmware counters exist there |
| Symmetric-only service profiles | Gen4 selects service-specific firmware object/engine masks | Not equivalent to merely deleting dc from the old configuration; requires generation-specific capacity proof |
| New-generation RAS fixes | Recent Gen6 patches correct generation-specific error sources and masks | Do not copy these register definitions into C3xxx/C62x |

### Backlog and wakeup evidence

[Linux qat_algs_send.c](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/qat_algs_send.c)
retains pending-request priority. Its Linux Crypto API ownership convention
uses EBUSY/EINPROGRESS, which is not FreeBSD's crypto_done/ERESTART convention.
The [original backlog commit](https://github.com/torvalds/linux/commit/38682383973280e5be2802ba8a8d4a636d36cb19)
is from 2022, not a newly discovered Gen6 optimization.

[Intel's 2023 deadlock repair](https://github.com/torvalds/linux/commit/203b01001c4d741205b9c329acddc5193ed56fbd)
describes a last-completion race: a callback could empty the hardware before
the failed submitter entered the backlog. With no later interrupt, work could
remain pending. This is a useful review case for our driver-local ownership
and wake protocol. It does not establish that our historical crash was this bug.

[Linux transport](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/adf_transport.c)
still calls the response callback before decrementing inflights. Therefore
our observation of that ordering in FreeBSD is not evidence of a missing Linux
fix. It also writes the RX head once per drain already; claiming a new win
from doing that same thing would be incorrect.

### Submission batching: the most direct existing Intel API

[Intel symmetric DP implementation](https://github.com/intel/qatlib/blob/8db84f1a93f5e54493ae7c19f86c8669cd7405ff/quickassist/lookaside/access_layer/src/common/crypto/sym/lac_sym_dp.c)
separates cpaCySymDpEnqueueOp(..., CPA_FALSE) from cpaCySymDpPerformOpNow().
The retained FreeBSD 1600028 implementation already has both, plus EnqueueOpBatch.
Our wrapper currently uses CPA_TRUE for every packet. An owner can submit
already-waiting work in bounded groups, then ring the doorbell once. Do not
wait for future packets merely to fill a batch.

Acceptance must include a single final packet, short bursts, retry halfway
through a batch, invalid input, session updates, session retirement and
stop/unload. A full software ring with unflushed descriptors cannot be allowed
to wait for callbacks that the hardware has never been asked to produce.
Intel's performance sample explicitly flushes pending requests when enqueue
returns RETRY. Batched doorbells are a subsequent independent change; they
are not implemented in the owner prototype at this checkpoint.

### What “lockless” means here

[Intel's design guidance](https://intel.github.io/quickassist/PERF/design_guidelines.html)
conditions its lock-elision option on exclusive queue-pair ownership.
[qatlib adf_user_ring.c](https://github.com/intel/qatlib/blob/8db84f1a93f5e54493ae7c19f86c8669cd7405ff/quickassist/lookaside/access_layer/src/qat_direct/io/adf_user_ring.c)
contains the optional submission-lock path. The FreeBSD DP API is already
externally serialized by qat_ocf's cyInstMtx; there is not necessarily another
equivalent mutex inside DP enqueue to remove.

The prototype uses a short producer/admission mutex to claim a single owner,
then performs DMA preparation and API submission outside that queue lock.
An ownership handoff can move between CPUs; only one owner may access the TX
API at a time. This is mutex-free API submission, not a formally lock-free
multi-producer queue or an entirely lock-free driver. Cookie-pool locks,
atomics, DMA synchronization and control-plane locks remain.

Session retirement must participate. Intel's retained RemoveSession path may
flush a TX tail when work is pending, so removing cyInstMtx from submit alone
would leave an unsynchronized second writer. The prototype makes retirement
claim the same owner, defers it without blocking a completion, and yields
submission ownership to waiting retirement work. The mode is immutable while
the module is loaded, preventing a live transition to uncoordinated writers.

### Lower-priority or non-portable changes

[Intel DP transport](https://github.com/intel/qatlib/blob/8db84f1a93f5e54493ae7c19f86c8669cd7405ff/quickassist/lookaside/access_layer/src/qat_direct/io/adf_user_ETring_mgr_dp.c)
offers response quotas and coalesced head-register updates. Bounded interrupt
draining is only worth implementing if measurement shows completion bursts
starve network work; it must guarantee another drain when responses remain.
Userspace polling/epoll instructions are not interchangeable with our kernel
interrupt handler.

[Linux instance selection](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/qat_crypto.c)
uses locality and reference counts. Session balancing is already part of our
separate candidate; it should not be credited again as a new change here.

[Gen4 telemetry](https://github.com/torvalds/linux/commit/69e7649f7cc2aaa7889174456d39319a623c1a18)
and [Gen6 idle-duration telemetry](https://github.com/torvalds/linux/commit/9ea349e4b94114f9fd8f01102b7db66edd9bd026)
depend on firmware support. We can instead measure software queue wait,
submit-to-callback latency, retry attempts and worker/doorbell counts. Those
are not measurements of internal engine utilization.

[Gen4 service configuration](https://github.com/torvalds/linux/commit/5005327514064840c6713b793cd80c5b98afba3d)
changes firmware object and acceleration-engine masks. Its performance effect
cannot be assumed for C3xxx/C62x from the service name alone.

[Gen6 error-source repair](https://github.com/torvalds/linux/commit/eeaf1ccd4c05d9c6ad67345862b36670e8e4dfc2)
changes ERR source decoding for that generation. It is useful as an example
of accurate diagnostics, not an old-hardware crash fix.

## Scope, provenance and validation

Intel's [current package overview](https://github.com/intel/qatlib/blob/8db84f1a93f5e54493ae7c19f86c8669cd7405ff/README.md)
lists Gen4/5/6 devices and excludes earlier generations. Its newer VFIO,
hugepage and GCC mailbox-access fixes do not directly describe our bare-metal
FreeBSD physical-function path. Preserve the access-width principle when
reviewing MMIO, but do not label those Linux defects as reproduced here.

Current qatlib uses BSD-3-Clause; Linux QAT includes both dual-licensed and
GPL-only files. Retain notices when reusing compatible code and review each
file, rather than treating the entire Linux driver as BSD. The owner prototype
is an adaptation of our BSD FreeBSD OCF implementation; no GPL-only source
has been copied into it. Source references are kept for review.

Order of experiments: bounded inline owner drain; exclusive-owner API lock
elision; bounded doorbell batching; only then completion budgets if measured.
Each remains separately selectable or load-separated, with baseline returns.
Prove crypto output, invalid-tag rejection, shortages, cleanup, queue bounds
and liveness before measuring both directions and normal/concentrated load.
No OpenCrypto patch or new upstream submission is included.
