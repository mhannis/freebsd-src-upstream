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
| Wholly blocked queue scan fast path | Promising, A tested | 20 null tests passed; same-session on/off/on/off traffic improvement reproduced; broader acceptance pending |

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

The same-session queue-scan control completed at 5.420/3.490/5.455/3.430 Gb/s
aggregate for enabled/disabled/enabled/disabled. A's loaded ping p95 was
30.3/871/59.0/1698 ms; every 120-ping sample returned on both peers. This was
the deliberately concentrated 16/0 placement, with native backpressure and
admission fairness enabled throughout. No observed router IPv4/ESP queue
drops, peer receive misses, ESP authentication failures or replay rejections
occurred in these four trials. TCP retransmissions remained; this is a
reproduced improvement, not a complete packet-delivery fix or a hardware ceiling.

A separate diagnostic run measured 5.25 seconds of CPU-0 request-queue mutex
acquisition duration over 20 seconds with the fast path, compared with the
earlier 17.79 seconds without it. This includes spinning/scheduling and is
not a pure CPU-utilization measurement or a controlled throughput comparison.

Combined balanced-placement/blocked-scan acceptance sustained the offered
5 Gb/s in both directions. Reverse traffic still had router queue drops and
both directions had retransmissions; see the combined-acceptance report.
All sixteen child SAs rekeyed successfully under a 5 Gb/s offered load and
A's pending queues drained. Session placement changed from 8/8 to 11/5 after
old SAs retired, so the allocation policy does not guarantee lasting balance.
