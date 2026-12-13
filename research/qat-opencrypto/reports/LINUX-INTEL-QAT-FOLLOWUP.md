# Further Linux/Intel review after the owner experiment

December 13, 2026. Read-only source research; no hardware settings, running
modules or OpenCrypto code changed in this pass. AI-assisted review, not a
new DCO sign-off or upstream submission. Linux source remains pinned to
e1a93c1918306748a44cba93fdb3acc0cbfc2c68; added blob identities are in the
source manifest. Findings below distinguish observed code from hypotheses.

## 1. Retirement is structurally different: highest-priority local hypothesis

[Linux qat_algs.c](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/qat_algs.c)
allocates coherent content descriptors at key setup. Its AEAD/skcipher exit
functions free those descriptor allocations and release the instance reference.
They do not invoke the Intel CPA/DP RemoveSession path used by FreeBSD. This is
an architectural comparison, not proof that Linux permits freeing live DMA
state or that its lifetime contract can be copied into OCF.

Our owner prototype gates data submissions while session retirement waits for
ownership, with a one-tick reclaim retry. Source inspection makes a specific
next experiment possible: measure owner-release-to-reclaimer-run delay, queue
occupancy during that delay, and which session/instance is blocked. If that
delay contributes to drops, notify the waiting reclaimer immediately when the
owner relinquishes the instance, retaining the timer as a fallback. A more
ambitious per-session retirement design would need proof that Intel's shared
ring-tail accesses remain serialized; do not simply remove its protection.

Forward rekey validation measured admission-full deltas A97/B0/3400=1833;
reverse measured A230/B0/3400=0. These correlate with the rekey workload but
do not prove this gate caused every drop. Instrument first, then make one
selectable handoff change and compare equivalent rekey workloads.

## 2. Hardware interrupt moderation and CPU placement

[Intel's current design guidance](https://intel.github.io/quickassist/PERF/design_guidelines.html)
treats the hardware interrupt coalescing timer as an explicit tradeoff between
latency and interrupt cost; overly delayed draining can also stall full
response rings. QATlib 26.08 exposes per-instance timer metadata/control APIs.
Those APIs are not presumed available on the older FreeBSD stack.

The retained FreeBSD adf_transport.c already reads per-bank configuration,
converts time using device clock information where available, and clamps the
register value. A configuration that disables coalescing instead selects the
minimum timer for the combined interrupt/coalescing register; it does not
necessarily make the timer zero. Thus copying a modern qatlib zero value is
not a validated old-device setting.

[Linux adf_isr.c](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/adf_isr.c)
provides per-bank CPU affinity hints and schedules response processing through
a tasklet. FreeBSD already uses a threaded interrupt handler and explicit
configured affinity. It is incorrect to claim FreeBSD needs a worker merely
to get this work out of a hard interrupt. Its missing-configuration fallback
is CPU_FIRST, which is worth checking in actual config/bindings rather than
assuming every bank is already spread appropriately.

This is distinct from the earlier software retry-notification coalescing
experiment. Measure actual configured timers, effective IRQ/worker placement,
completion burst sizes, CPU occupancy, p99 latency and throughput before a
timer or affinity change. Preserve per-SA ordering and avoid moving all QAT
work onto the busiest NIC/network worker.

## 3. Small-buffer descriptors: already largely addressed in FreeBSD

[Linux qat_bl.c](https://github.com/torvalds/linux/blob/e1a93c1918306748a44cba93fdb3acc0cbfc2c68/drivers/crypto/intel/qat/qat_common/qat_bl.c)
uses request-embedded storage for up to four scatter/gather descriptors and
allocates extra storage for larger lists. Its header aligns the fixed list
to 64 bytes. It also reuses a mapping for an in-place source/destination.

Our retained qat_ocf_mem_pool.c already allocates a DMA-capable cookie pool,
embeds source/destination descriptor lists, precomputes their physical
addresses and reuses DMA-map objects. Therefore "preallocate descriptors" is
not a new missing optimization. The remaining pool mutex/cache locality and
per-packet mapping costs require profiling; Linux's allocation strategy alone
does not justify replacing our pool. These Linux files are GPL-only; no code
from them was copied into BSD implementation files.

## 4. Do not confuse the Linux kernel wrapper with Intel's DP stack

The pinned in-tree qat_algs.c registers CBC/HMAC AEAD and CBC/CTR/XTS
skciphers; it does not register our AES-GCM path. Intel's older out-of-tree
Linux CPA/DP package is an additional, closer source for that comparison.
This does not imply Linux QAT as a whole lacks AES-GCM: it is a scope statement
about this specific in-tree wrapper, not qatlib or Intel's out-of-tree package.

[Intel legacy Linux release notes, revision 037](https://cdrdv2-public.intel.com/710057/336211_Intel%20QAT%20--%20CE%20RN_rev037.pdf)
document QATE-100074, repaired in 4.27: AES-GCM DP operations with non-12-byte
IVs can fail because AAD padding is mishandled. Our OCF probe requires
AES_GCM_IV_LEN, so this condition is not an explanation of the tested IPsec
path. It is a future wider-API audit item, not a confirmed missing fix here.
The same notes' QATE-90277 backlog issue is explicitly QAT1.8/LKCF; it is not
automatically our C3xxx/C62x bug or equivalent to a specific upstream commit.

## Ordering the next experiments

1. Profile retirement gate/handoff latency against admission drops. Try an
   immediate handoff only if the measured delay supports it; retain fallback
   liveness and exactly-once completion.
2. Read and measure hardware moderation and effective CPU placement. Keep
   changes separate from the rejected inline drain and software notification
   coalescing experiments.
3. Bounded doorbell batching remains the previously identified unimplemented
   candidate. Use existing Intel DP APIs on the worker path, without waiting
   for future packets or reintroducing inline draining. Every early exit,
   retry and final short batch needs a flush/liveness proof.

No new confirmed FreeBSD correctness bug or proven performance improvement
was established by this research pass. The value is a more specific plan and
several ruled-out false leads, with source provenance preserved.
