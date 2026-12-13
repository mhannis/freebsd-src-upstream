# Unpublished QAT and OpenCrypto validation tracker

Updated 2026-12-13. **The two C3xxx/C62x PCIe MPS fixes are already in the
user's first upstream PR and are excluded from this worklist.** Their extra
register controls are archived separately. This file tracks only unpublished
changes. `P` means a physical fault-path test passed with a saved raw log;
`C` means compile or ordinary crypto compatibility only; `—` means the
change has not been ported/tested on that target. A single QAT chip cannot
demonstrate a defect requiring two chips.

| ID | Unpublished fix | Edge 680 A | Edge 680 B | Edge 3400 | Required proof before upstream review |
| --- | --- | --- | --- | --- | --- |
| Q1 | Return device state transition errors | P | P | P | Inject failed start; verify error reaches sysctl and healthy retry succeeds |
| Q2 | Tolerate absent config during early detach | — | — | C | Force attach failure before config creation, detach without panic/leak |
| Q3 | Release partially allocated OCF cookie pools | P | P | P | Fail later pool allocation, compare M_QAT and retry |
| Q4 | Honor source, destination and AAD DMA callback errors | P | P | P | Inject each map failure; fail request and pass next request |
| Q5 | Preserve full ring head/tail offsets | C | C | C | A 128 KiB ring is permitted by the 4 MiB maximum but exceeds the old 16-bit offset. Force a ring above 64 KiB and cross the 0xffff boundary; current default 16 KiB does not exercise it |
| Q6 | Unwind transport banks and sysctls | P | P | P | Inject bank startup failure, clean retry, no leaked allocations |
| Q7 | Release admin DMA maps | P | P | P | Inject admin setup failure, clean retry and shutdown |
| Q8 | Reject failed cookie DMA-address mapping | P | P | P | Inject map failure, reject invalid address, recover |
| Q9 | Per-device C62x arbiter map | Not applicable (C3xxx) | Not applicable (C3xxx) | C | Two C62x accelerators or explicit two-object test needed |
| Q10 | Track successful admin map creation separately | C | C | C | A later admin setup failure passed, but the exact map-creation failure boundary still needs its own hook and destruction check |
| Q11 | Avoid removing already-freed transport sysctls | — | — | C | Trigger double-clean path with diagnostic assertions |
| Q12 | Propagate admin DMA callback errors | C | C | C | Inject the callback error specifically and inspect return/recovery; the existing admin-after-allocation hook does not prove this path |
| Q13 | Serialize OCF controls; refuse shutdown with live sessions | P | P | P | Open live session, observe EBUSY; close then stop succeeds |
| Q14 | Defer session-context reclamation until hardware callback | P | P | P | Force removal RETRY, observe deferred count 1→0 and reclaim count 0→1 |
| Q15 | Release temporary config after failed start | P + control | P + control | P + control | Both 680s: control leaked +563 allocations/+78,208 B per failure; fixed held baseline. 3400 prior control/fixed logs |
| Q16 | Error when zero OCF instances start | P + control | P + control | P | Both 680s: control reported success with no `qat_ocf0`; fixed reported error. 3400 fixed only |
| H | Size heartbeat state by physical AE count | C | C | C | Latest review supersedes the highest-enabled-ID draft: firmware arrays span all physical engines. Synthetic sparse-mask tests; physical masks are contiguous |
| B | QAT OCF ERESTART/crypto_unblock backpressure | P (diagnostic port) | P (diagnostic port) | P (diagnostic only) | Clean combined build, stress session-update path, account for core dependency |
| O | OpenCrypto unblock-generation handoff | P (clean and test kernel) | P (test kernel) | — | Matched pfSense kernel source/build is required; do not install upstream kernel |

## Exact existing evidence

- Edge 3400 fixed-side fault injection: `results/lifecycle-fault-tests/` and
  `results/lifecycle-fault-tests/summary.json`. The before/after M_QAT in-use
  allocation count was `17,726`, bytes `71,565,632`; heartbeat failures 0.
  These were **fixed-side** tests, not stock-versus-fixed proof for each row.
- Q14 session lifetime and Q15 failed-start baseline evidence:
  `../qat-driver-project-log.md`. Preserve raw control logs when preparing
  individual upstream submissions.
- Edge 680 A OpenCrypto:
  `results/opencrypto-wakeup-edge680a-20261213.md`. The five-tick diagnostic
  counted 1,232 unblock-during-handoff cases, zero harness errors.
- Edge 680 B OpenCrypto:
  `results/opencrypto-wakeup-edge680b-20261213.md`. Natural pressure counted
  287 such cases; delayed runs counted another 1,228, zero harness errors.
- Edge 680 A and B QAT fault series:
  `results/edge680a-qat-correctness-20261213.md` and
  `results/edge680b-qat-correctness-20261213.md`, with individual raw logs.
- Q15/Q16 independent control/fixed comparison on both 680s:
  `results/q15-q16-physical-control-20261213.md`.
- Edge 3400 C62x fixed-side diagnostics:
  `results/edge3400-qat-unpublished-correctness-20261213.md`, with separate
  raw logs. Q15/Q16 source-matched control proof remains on the 680s.

## Completed execution and remaining proof

1. The applicable changes were ported and compiled against clean FreeBSD
   15.1 source. The C3xxx arbiter field adaptation is recorded in
   `../qat-patches/edge680-correctness-freebsd15.1/`. Both 680s ran the
   fixed diagnostic bundle and a matched Q15/Q16 control in recursive
   one-boot environments; both were restored to normal `default`.
2. Edge 3400 ran the fixed diagnostic bundle with DMA, OCF pool, bank,
   admin and deferred-session faults. It was rebooted to its normal
   `qat-cookie-control-r-20261212` environment; loaded module hash,
   QAT up/OCF enabled and heartbeat zero are in its restoration log.
   No lab SAs were installed immediately after that reboot.
3. Before individual upstream submissions, add exact targeted proof for
   Q2, Q5, Q9 (requires two C62x devices or synthetic two-object test),
   Q10, Q11, Q12 and sparse heartbeat. Match controls where practical.
   Keep performance claims separate from correctness claims.
4. OpenCrypto O has physical 680 evidence but cannot be installed as a
   replacement pfSense kernel without matching Netgate source/build.
