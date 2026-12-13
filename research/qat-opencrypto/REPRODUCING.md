# Reproduction and review requirements

This branch is a versioned research archive. Incremental patches depend on
their stated baseline; they are not an instruction to copy arbitrary modules
onto an unmatched FreeBSD or pfSense installation. Source snapshots accompany
diffs to preserve the exact implementation that was tested.

## Record for every candidate

1. Original defective or inefficient path, with source version and relevant
   lines; separate an established defect from an unproved crash hypothesis.
2. Exact change and invariants it preserves, including failure, teardown,
   concurrent-request and resource-exhaustion behavior.
3. Affected hardware/driver generations; distinguish compiled from physically
   tested targets. Linux analogues are supporting context, not FreeBSD proof.
4. Build environment, patch ancestry, binary SHA-256, runtime selectors,
   boot environment and rollback identity.
5. Test fixture, traffic direction, offered rate, duration, number of peers,
   session placement, endpoint versions, TCP tuples and unrelated settings
   held fixed. Same IPsec SAs do not guarantee identical inner-flow RSS
   placement when a fresh iperf run chooses new TCP ports.
6. Same-binary old/new and return controls where feasible; correctness,
   authentication failures, dropped packets, latency, queue recovery and
   session reclamation as well as throughput.
7. Negative results, remaining gaps and actual human review status.

## Current blocked-queue experiment

On a matched FreeBSD 15.1 experimental kernel, keep
`kern.crypto.queue_fairness=1`, `hw.qat_native_backpressure=1`,
`hw.qat_retry_coalesce=0` and the same QAT module throughout. Compare only
`kern.crypto.blocked_driver_fastpath=1/0/1/0`. Maintain identical SAs between
trials. Deliberately concentrated placement uses `hw.qat_balance_sessions=0`
with the SA creator on one CPU only during creation, restoring full affinity
before traffic. The subsequent combined-candidate acceptance check instead
uses `hw.qat_balance_sessions=1`; it is not a one-variable throughput claim.

The standalone null-driver fixture checks a wholly blocked queue, unblock
timing, cleanup migration and a second driver's progress behind blocked work.
The AES-GCM fixture independently compares QAT encrypt/decrypt results with
OpenSSL, including invalid tags and asymmetric session close/refill. Published
reports say which fixture executions actually completed.

End-to-end topology is plaintext generator -> Edge 3400 -> IPsec -> two
Edge 680 peers. The generator's D-1528 host is not an IPsec peer. Sixteen
TCP flows use iperf 3.22.1 and route MTU 1440. No production connections are
part of these tests. Operational SSH keys, IPsec PSKs, host configurations and
access scripts are deliberately excluded from this public archive.

The later fixed-flow harness passes `--cport` to iperf and verifies the
reported connected tuples in every trial. Timestamp-safe TIME_WAIT reuse
is temporarily enabled only in the isolated Linux test namespace, with
the host namespace verified unchanged and the original namespace setting
restored afterward. Earlier ephemeral-port runs remain historical evidence
with a flow-placement qualification; they are not silently relabelled as
fixed-flow controls.

## Release gate

An experiment can have a promising physical result without being accepted.
Do not infer C62x validation from a C3xxx test, or pfSense core compatibility
from FreeBSD's version number. Rejected candidates remain documented but are
not recommended. Before another upstream submission, isolate the minimal
change, reproduce its relevant failure and fixed behavior, complete the
per-generation test matrix, and obtain Mark's personal review and explicit
submission/sign-off authorization. This checkpoint adds no DCO sign-off.
