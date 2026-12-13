# QAT instance backlog experiment — 2026-12-13

Status: compiled for the reproduced pfSense module environment and FreeBSD
15.1; tested at runtime on physical 680 A, then unloaded after failed traffic
acceptance. **Not accepted for production or upstream submission.** See
[traffic review](TRAFFIC-REVIEW.md). B and the 3400 remained controls. The runtime
selector defaults to zero. No DCO sign-off or public submission is added.

## Motivation and scope

After correcting endpoint receive loss and worker placement, a 60-second
forward 5 Gb/s run still recorded 758 QAT enqueue retries and 793 TCP
retransmissions. Those counts alone do not prove causation. Earlier lab
traces independently demonstrated reordering when an old request is returned
to IPsec for EAGAIN resubmission and fresh requests pass it.

The proposed experiment retains a prepared request inside its QAT instance
when the hardware ring or mutable session is temporarily busy. Later
prepared requests join the same FIFO. A task retries the head, assisted by
completion notifications and a one-tick fallback. This avoids an OpenCrypto
core ABI change on pfSense for the requests handled by this queue.

Linux QAT provides a useful precedent: its
[qat_algs_send.c](https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/refs/heads/master/drivers/crypto/intel/qat/qat_common/qat_algs_send.c)
maintains a per-instance backlog, checks that backlog before admitting fresh
requests, and retries from completion processing. The FreeBSD candidate is
an original implementation around the Intel DP API, FreeBSD taskqueues,
cookie ownership and the existing session-lifecycle fixes. It is not a
mechanical Linux patch transplant or a claim of API equivalence.

## Ownership and concurrency requirements

- `cyInstMtx` serializes FIFO admission and submission. A worker removes the
  cookie before calling the hardware API: a successful asynchronous callback
  can free it immediately. No successful path then accesses that cookie.
- On RETRY, hardware does not own the request. The worker restores it at the
  FIFO head before releasing the instance lock. Fresh requests cannot pass
  a retained head through that admission critical section.
- Cookie mappings remain owned by the driver while queued. Session context
  initialization/update happens at actual submission, so changing AAD lengths
  cannot rewrite a session merely because another prepared request arrived.
- OpenCrypto completion is called outside `cyInstMtx`. Callback notifications
  are queued before `crypto_done`, whose consumer may release its session.
- Existing active-session retirement protects instance lifetime. Disable and
  detach return EBUSY with active sessions. With none, assert no pending
  cookies and drain the backlog task before destroying instance state.
- A negative one-tick timeout keeps the earliest scheduled deadline; fresh
  arrivals cannot continually postpone the fallback. Completion requests an
  immediate task run. Each pass has a per-instance 64-request work budget.
- The existing finite cookie pool bounds retained mappings. Cookie-pool
  exhaustion still uses the existing native/compatibility fallback. This
  experiment does **not** claim to eliminate every ordering problem under
  exhaustion or to replace the independently identified OpenCrypto fixes.

## Diagnostic controls

`hw.qat_internal_backlog=0/1` permits same-module, same-boot comparison.
An existing FIFO is honored even after disabling the selector, until drained.
`hw.qat_backlog_inject_every=N` forces each Nth eligible admission through
the queue; zero disables injection. Its divisor is read once per request
to avoid a concurrent sysctl change creating a divide-by-zero fault.
Counters distinguish queued requests, subsequent hardware submissions and
fatal submission errors. `dev.qat_ocf.0.backlog_pending` reports retained work.

## Reproducibility and port boundary

- The unmodified 3400 OCF baseline reproduced the installed module SHA-256
  `0edf1876812e77bd68a84e4029608fb63ccc9380a3efaf38008004993719c446`.
- Initial 3400 candidate:
  `27129fd46af92428a91b7b3304c2a8660ae768e8890102c436d100416fad5adf`.
- The original FreeBSD 15.1 module reproduced
  `c39f3ae5d38794968812314be9e4b57ccdaaad8ab4165ffd9b68b15cc55e155a`.
- Porting the complete tested 3400 OCF source/pool fixes to 15.1 produced
  baseline `91793553c774ba58f616ff4de40068c76161c245d461b39576afc3c73f35792c`
  and candidate `02f13a33681f0a15d3afcfb8396cefaef66311f321523c1290def11ca92911e2`.
  The current A experimental native module is a different baseline; changes
  between those entire binaries must not be attributed solely to the FIFO.
  Same-candidate off/on controls isolate the FIFO's effect.
- Both candidate builds completed without compiler warnings/errors. Build
  scripts restore all source edits. No core/kernel binary was replaced.

## Required physical acceptance work

1. Validate the 15.1 candidate on A with the selector off, then on: independent
   OpenSSL AES-GCM reference checks, encrypt/decrypt, invalid-tag rejection,
   small/large buffers and multiple worker counts.
2. Force queue admission and exercise concurrent mutable AAD lengths on a
   shared session; verify results, queue drain, active-session retirement and
   re-enable/disable behavior. Keep B unchanged during initial validation.
3. Perform same-boot off/on/off/on tunnel tests, record real queue/retry counts,
   crypto errors, throughput, latency and wire ordering. Rekey under load.
4. Validate B and the 3400 only after A passes. Preserve rollback modules and
   keep production VLAN isolation. No stock-versus-fixed claim without matched
   controls, and no throughput claim based on forced fault injection.

## Physical validation completed on 680 A

The runtime module is `candidate15.ko` above. Boot module and rollback copy
remain unchanged. Evidence is under `../../results/retransmission-path-20261213/`:

- `backlog-a-correctness-20261213-135952`: FIFO off/on/forced/off-return;
  AES-128/256-GCM, 1/8/32 workers sharing a session with changing AAD lengths.
  All 19,680 encrypt/decrypt operations matched independent OpenSSL results;
  all 656 deliberately invalid tags were rejected. Additional 1,400/16,384-
  byte direct reference benchmarks completed without errors. Forced admission
  is a correctness test, not a throughput comparison.
- `backlog-a-lifecycle-20261213-140517`: disable returned EBUSY with an open
  crypto session; after close, disable/re-enable succeeded and new sessions
  worked. With native backpressure off and forced FIFO admission on, another
  7,680 reference-checked operations passed and 256 invalid tags were rejected.
- Queues and active sessions drained after each correctness phase. Heartbeat
  failures and queued submission errors remained zero. This does not exercise
  the separate fatal pre-hardware submission-error cleanup branch.
- Sixteen lab child SAs were restored before the same-runtime traffic matrix.

This candidate is AI-assisted development undergoing physical validation and
awaiting human review. These tests do not establish a production-ready driver.
