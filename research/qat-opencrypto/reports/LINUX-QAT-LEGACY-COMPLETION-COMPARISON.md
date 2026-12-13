# Linux QAT completion-path comparison after CPU-aware bank allocation

2026-12-13. Source audit and read-only lab counters. No new module, hardware
setting, or OpenCrypto change in this audit. The sixteen-instance candidate
and sixteen lab child SAs remain running. AI-assisted review; no new sign-off.

## Scope and primary source

There are different Linux stacks, not one interchangeable implementation:

1. In-tree Linux QAT at `e1a93c1918306748a44cba93fdb3acc0cbfc2c68`.
2. Intel's legacy Linux customer-enabling package **QAT.L.4.28.0-00004**,
   applicable to C3xxx/C62x and containing an AES-GCM kernel wrapper plus CPA/DP.
3. Modern userspace qatlib 26.08, primarily for newer hardware; its polling and
   lock-elision contracts are not the same as either kernel wrapper.

The legacy package was downloaded from Intel and matched Intel's published
SHA-256 exactly:

`0ac77429774c6571cff48cc6ddb0d1a44b2696612ddc89e9f5c563d0350eb716`

- [Intel download and published hash](https://www.intel.com/content/www/us/en/download/19734/intel-quickassist-technology-intel-qat-driver-for-linux-for-customer-enabling-ce-release.html)
- [Source archive](https://downloadmirror.intel.com/852035/QAT.L.4.28.0-00004.tar.gz)
- [Intel platform selection guidance](https://www.intel.com/content/www/us/en/support/articles/000094285/technologies/intel-quickassist-technology-intel-qat.html)

Extracted file hashes are recorded separately. No package source was compiled
or loaded on the appliances. No Linux source was copied into FreeBSD code.

## Specific comparison

Legacy paths in this table are below
`quickassist/qat/drivers/crypto/qat/qat_common/` in the source archive.

| Mechanism | Intel/Linux source | Current FreeBSD research candidate |
|---|---|---|
| Automatic bank sizing | `qat_crypto.c:302`: min(online CPUs, banks) in generated kernel configuration | New common-module allocator follows this sizing policy for eligible PF symmetric IRQ instances |
| Selected instance | `qat_crypto.c:95`: locality-aware device choice and least-referenced instance | Existing balanced-session selector; not strict CPU-to-submitter binding |
| Submission protection | `adf_transport.c`, `adf_send_message`: atomic credits, short ring spinlock, copy descriptor and write tail | Exclusive-owner protocol serializes CPA/DP preparation, session operations and TX API; not an entirely lock-free driver |
| Backlog contents | `qat_algs.c:1416`, GCM encryption: map SGL/AAD and assemble firmware request before calling send/backlog path | `qat_ocf_process` can queue a raw `cryptop` before cookie allocation and DMA preparation; a retained cookie exists only for the current retried head |
| Backlog admission | `qat_algs_send.c:41–77`: preserve existing backlog, check near-full credits, recheck under lock before enqueue | Driver-local admission bounded by queue slots, owner/retirement state and generation/fallback protocol |
| Resume backlog | `qat_algs.c:1196–1204`: completion callback followed by `qat_alg_send_backlog`; that function sends prepared descriptors directly | `symDpCallback` releases cookie, publishes generation and schedules a per-instance pending worker; worker then prepares/submits queued work |
| Completion execution context | Legacy `adf_isr.c:60,314–315`: bank response work on high-priority bound workqueue with `WQ_MEM_RECLAIM`, max_active=1 | Bank response handling already runs in a threaded interrupt; a separate pending taskqueue/thread is added for queued submissions |
| IRQ affinity | Legacy `adf_isr.c:210` sets an affinity hint; effective Linux placement may be altered by IRQ policy | Candidate explicitly binds IRQs; actual CPU0–15 bindings were verified |
| Tail/head MMIO | Linux ordinary TX rings doorbell on each accepted request; RX drains and updates head once per drain | CPA_TRUE also submits immediately; native RX already amortizes head writes. Do not claim Linux kernel batches TX doorbells here |
| Moderation conversion | Legacy `adf_get_coalesc_timer` converts ns through integer MHz and clamps; disabled configuration uses minimum timer | Native FreeBSD has the same general conversion/clamp behavior. No missing modern timer API is established by this comparison |

The older in-tree comparison used a high-priority tasklet for bank responses.
The legacy package instead uses a bound high-priority workqueue. Thus saying
"Linux avoids workers" would be wrong. The narrower difference is **where ready
backlog submission occurs relative to response processing**, and whether that
backlog already has its DMA/descriptor preparation completed.

Linux's `max_active=1` on a bound workqueue is a per-CPU concurrency constraint,
not one global QAT worker serializing the whole accelerator. Its worker pools
are shared by the kernel. See [Linux workqueue documentation](https://docs.kernel.org/core-api/workqueue.html).

## What this establishes, and what it does not

The 2→16 bank candidate changes resource allocation and IRQ placement. It does
not reproduce Intel's complete kernel request pipeline. The source comparison
identifies a plausible additional scheduling/cache-locality cost in the FreeBSD
owner prototype. It does **not** establish that this cost caused the measured
process CPU increase, the tail-latency increase, or reverse ESP queue drops.

Read-only live counters after the acceptance tests showed nonzero pending-worker
runs on all three boxes, with no terminal admission errors at capture. These
are cumulative since different boot/reload/test histories. In particular,
A includes its earlier direct smoke tests. Comparing those cumulative counts
between devices would not be a controlled result. Capture interval deltas next.

There is also a crucial algorithm scope correction: the pinned in-tree wrapper
examined earlier did not register our GCM path. The **legacy 4.28 wrapper does**:
`qat_algs.c:1900` registers `qat_aes_gcm`. It constructs hardware requests
directly; it is not simply a CPA/DP call wrapper matching FreeBSD line for line.

## Concrete next implementation target

Keep the current bank mapping as a control and investigate **prepared backlog
plus completion-local refill**, with no OpenCrypto edits. Do not reduce bank
count as a substitute for reviewing the pipeline.

1. Measure per-interval queued/admitted/submitted requests, worker runs, IRQs,
   process and system CPU, queue wait and callback-to-resubmit time. Capture
   these in the same direct and IPsec workloads; cumulative totals are inadequate.
2. Split preparation from the short serialized submit operation. Preserve
   session initialization/update serialization. Bound prepared cookies and DMA
   mappings; retain an explicit path for allocation shortages. Reserve queue
   order before out-of-lock preparation so a slow preparation cannot be bypassed.
3. Let completion processing claim the existing TX owner and refill a bounded
   number of **already prepared** requests without scheduling another thread.
   Keep worker/timer fallback for unavailable ownership, preparation, retirement,
   resource shortages, and the no-further-completions case.
4. Guarantee exactly-once completion, no second ring-tail writer, no DMA use after
   free, no session reclamation during pending submission, and eventual service
   of the final queued packet. Do not blindly copy Linux API return conventions.
5. Validate saturation, one/final request, short burst, invalid tags, shortage
   injection, concurrent session retirement/rekey and unload before performance.
   Then compare old/new/old/new with identical SAs and traffic tuples on each
   680 and the 3400. Report CPU cost, p99, queue drops and retransmissions with
   bandwidth. Preserve the prior candidate for rollback.

This is **not** the previously rejected `pending_inline=8` experiment. That
experiment drained additional requests in the original submitter's context;
the proposed change concerns prepared requests refilled in the completion
context. Its benefit is still a hypothesis, not a result.

## Additional differences not to port blindly

- The legacy package has separate `KERNEL`, `KERNEL_QAT`, and userspace profiles;
  example configurations can choose fewer instances than automatic generation.
  A sample `NumberCyInstances=1` is not a hardware limit or a universal Intel
  performance recommendation.
- Legacy response rearm uses a different CSR write sequence from the native
  FreeBSD combined flag/coalescing accessor. Record it, but no fault or performance
  defect in the current sequence has been demonstrated.
- The current sixteen-bank FreeBSD candidate keeps `sym;dc` and six native polled
  crypto/two compression instances. That is intentionally not a literal copy of
  the in-tree mixed-service profile's 0/8, 2/10, 6/14 ring arrangement.
- Linux kernel submission still uses a ring lock. Modern userspace lock elision
  under exclusive ownership does not prove those kernel locks can be removed.

The useful next change is a coherent request pipeline experiment, not another
renaming of instance counts or an unmeasured claim that Linux is universally faster.
