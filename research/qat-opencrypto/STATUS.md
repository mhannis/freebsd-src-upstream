# Checkpoint status — 2026-12-13

| Work | Status | Evidence / qualification |
|---|---|---|
| C3xxx/C62x PCIe MPS | Submitted separately | PR #2637; configuration defect established, sole machine-check cause not conclusively established |
| Arbiter/heartbeat | Separate human review | Final heartbeat layout is physical engine count |
| QAT lifecycle/DMA correctness series | Per-fix physical tests and gaps | See tracker; a passing fixed-side test is not a stock/fixed reproduction |
| Core unblock generation, admission fairness, unregister wakeup | Experimental, physically tested on A | pfSense core deployment needs its matching source/build |
| Prepared-cookie FIFO | Rejected/unloaded | Repeated forward throughput regression |
| FIFO worker coalescing | Rejected/unloaded | No consistent recovery; multi-second outlier |
| Native retry marker/deadline correction | Experimental | Reference/retry tests pass; no demonstrated throughput gain |
| Least-session QAT placement | Promising, A tested | Prevents creator-CPU concentration; B/C62x validation pending |
| Completion-notification coalescing | Not accepted as bottleneck fix | Same-session return control still collapses; selector off |
| Wholly blocked queue scan fast path | Booted on A; testing in progress | 20 null tests passed; traffic acceptance pending at this checkpoint |

The concentrated-instance collapse is partly in our experimental native
backpressure path. It is not an established general hardware throughput limit.
With the same concentrated SAs, native handling delivered about 3.30/3.33 Gb/s
aggregate versus 6.15/6.14 with compatibility retry, which had many more TCP
retransmissions. A diagnostic trace measured 17.8 seconds of mutex-acquisition
time on OpenCrypto's request queue in a 20-second CPU-0 window.

The latest instance-placement control pins charon only while creating SAs and
restores full CPU affinity before traffic. Old/new/old/new aggregate was
3.317/6.618/3.317/6.971 Gb/s; the unchanged B peer stayed near 3.25 Gb/s.
This avoids a pathological placement, not a claim of a universal QAT speedup.

The queue-scan candidate preserves ordering, cleanup migration and normal
mixed-driver scanning. It skips a scan only when maintained counts establish
that the entire queue belongs to one blocked, non-cleanup driver. Its runtime
selector allows an unchanged-kernel return control. All 20 null-cipher tests
completed 6,144 requests without errors; mixed-driver tests verified 64 requests
for a second driver progress while the first stays blocked. A harness filename
error on diagnostic unload was corrected; the module was then unloaded cleanly.
