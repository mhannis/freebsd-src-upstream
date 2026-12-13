# Checkpoint status — 2026-12-13

## Latest direction and lab state

Both physical 680s now use the stock 15.1 core with a driver-only QAT prototype;
the 3400 retains its installed pfSense core. Native OpenCrypto backpressure is
off. The owner implementation passed independent AES-GCM, invalid-tag,
CBC/HMAC, finite retry, resource-shortage and recovery checks on all three.

See the exclusive-owner experiment for direct and network results. Direct
same-candidate locked/owner controls isolate API mutex omission, not the whole
patch series or a stock-driver comparison. Network rekey checks are functional
validation, not performance attribution. Experimental state remains in the
isolated lab; production connections and firmware are unchanged.

Earlier stages remain documented: the first queue failed traffic acceptance;
ring-credit gating improved deliberately concentrated delivery by 8.82% versus
its ordinary compatibility baseline but regressed paced balanced delivery by
4.87%. Those observations are not silently promoted to a general improvement.
The current owner experiment is distinct and still needs broader acceptance,
including reset/recovery and stronger network controls before upstream review.
The final same-session inline0/8/0/8 control reduced A delivery by 8.75%; that
optional path is rejected and disabled on all three lab devices. Owner mode1
remains loaded for research, with pending/deferred work drained and all sixteen
lab children installed. Rekey checks also recorded explicit QAT admission
ENOBUFS drops; successful crypto/lifetime checks are not zero-loss acceptance.
Direct mutex-omission gains used inline8 in both modes and are not measured
performance claims for the final inline0 state. See owner INLINE/NETWORK.

The following planning-state paragraph is historical, preceding A's stock-core
boot and the new driver-only experiments:

The deployment target is now a QAT-only improvement on stock OpenCrypto.
See [the ordered plan](reports/QAT-DRIVER-ONLY-PLAN.md); shared-framework
experiments remain separate. No driver-local queue prototype is deployed.
Both 680s currently run the combined experimental kernel/module in isolated
one-boot environments with stock next-boot fallbacks. B independently passed
20 null-fixture tests and the AES-GCM close/refill reference checks; its eight
child SAs and listeners are restored. B throughput testing has not been run.
The 3400 kernel is unchanged. The table below summarizes historical coverage;
the [B report](reports/B-CORRECTNESS.md) adds correctness, not performance proof.

| Work | Status | Evidence / qualification |
|---|---|---|
| C3xxx/C62x PCIe MPS | Submitted separately | PR #2637; configuration defect established, sole machine-check cause not conclusively established |
| Arbiter/heartbeat | Separate human review | Final heartbeat layout is physical engine count |
| QAT lifecycle/DMA correctness series | Per-fix physical tests and gaps | See tracker; a passing fixed-side test is not a stock/fixed reproduction |
| Core unblock generation, admission fairness, unregister wakeup | Experimental, correctness tested on A and B | pfSense core deployment needs its matching source/build |
| Prepared-cookie FIFO | Rejected/unloaded | Repeated forward throughput regression |
| FIFO worker coalescing | Rejected/unloaded | No consistent recovery; multi-second outlier |
| Native retry marker/deadline correction | Experimental | Reference/retry tests pass; no demonstrated throughput gain |
| Least-session QAT placement | Promising, A controls and A/B correctness | B performance and C62x validation pending |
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

Follow-up: four post-rekey forward trials delivered 6.48-7.05 Gb/s aggregate,
without the prior collapse. Reverse-stage counters demonstrated router NIC/
post-decrypt queue loss with zero measured QAT retries and zero VM client RX
drops in two paced trials. Completion coalescing still has no repeatable
benefit and remains off. Asymmetric close/refill passed 30,720 independent
AES-GCM comparisons and rejected 1,024 invalid tags, with counts draining.
See FOLLOWUP-VALIDATION.md for limitations, ping losses and exact controls.

The newer fixed-TCP-tuple confirmation reproduced the blocked-scan result:
enabled/disabled/enabled/disabled aggregate was 5.379/3.470/5.432/3.386 Gb/s.
A alone delivered 2.174/0.203/2.169/0.164 Gb/s; its loaded ping p95 was
23.4/392/46.1/381 ms. A's SPIs were unchanged and all sixteen TCP tuples
were verified. This is a same-experimental-stack comparison under deliberate
16/0 concentration, not a stock-versus-fixed pfSense benchmark. Earlier
comparisons above used ephemeral TCP ports and do not hold inner RSS flow
placement constant. See reports/FIXED-FLOW-BLOCKED.md for complete limits.

Fixed-flow queue-limit controls sustained 5 Gb/s with no software queue
loss at either 1000 or 2048, providing no reason to retain a larger queue.
This does not establish that every flow assignment is loss-free. A was
restored to balanced 8/8 sessions, fast path enabled, and coalescing disabled;
the router queue limit and Linux namespace settings were restored.

Further reverse-flow assignments changed which post-decrypt workers lost
packets (1,034-2,725 queue drops in three valid 5 Gb/s trials). A separate
assignment retry was loss-free. The new loss-producing-flow queue control
had 1332/0/0/0 software drops at limits 1000/2048/1000/2048; the loss-free
1000 return prevents attributing the initial difference solely to buffering.
The larger-queue trials had separate NIC receive no-buffer increments.
No permanent queue increase was retained. One failed iperf stream was
excluded; its original error was lost by the old runner, whose JSON error
preservation is now corrected. See the flow-placement and queue reports.

A short instrumented C62x diagnostic observed groups of up to 511 QAT
callbacks and a 1.457-ms maximum handler-entry-to-last-callback span. This
is neither full ISR time nor an uninstrumented latency measurement. Samples
show deferred OpenCrypto completion threads before netisr enqueue. Separate
one-second counter sampling recorded software loss about 15 seconds into
a run, ruling out a startup-only explanation for that run. No interrupt
budget patch is justified yet; see the diagnostic and timeline limitations.
