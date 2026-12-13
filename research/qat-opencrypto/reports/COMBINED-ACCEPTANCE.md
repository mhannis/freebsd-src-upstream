# Combined candidate acceptance — 2026-12-13

Physical Edge 680 A used the blocked-queue kernel
`bc77667a4862fb3548fdb3ff6c75efd8db359a7034fe5e3b2cfdfa9e13c2d7d1`
and QAT module
`b6137256083a559c0e5628f8dedc2cc66bb56368b50c3f699faecf1a0ccf67e6`.
Blocked-scan fast path, native backpressure, admission fairness and balanced
session placement were enabled; callback coalescing remained disabled.
The existing B and 3400 modules/cores were unchanged. All three used QAT.
This validates the combination in this lab, not each change in isolation.

## Forward/reverse acceptance

Sixteen TCP flows, 40 seconds, offered 312.5 Mb/s per flow (5 Gb/s aggregate),
iperf 3.22.1, route MTU 1440. A had 8/8 crypto-session placement.

| Direction | Received Gb/s | Retransmissions | 3400 IPv4/ESP queue drops |
|---|---:|---:|---:|
| Generator through 3400 to 680s | 4.999721 | 6075 | 0 / 0 |
| 680s through 3400 to generator | 5.000528 | 16037 | 177 / 176 |

Peer receive misses, fragmentation and ESP authentication/replay error deltas
were zero. Rates are receiver measurements of a paced load, not maximum capacity.
Retransmissions and reverse-direction router queue drops remain unresolved.
The IPv4 and ESP drop counters can describe overlapping events and must not
be added together as independent losses.

Both traffic workloads completed. The wrapper initially expected the forward
summary filename for the reverse run and stopped while collecting that result.
The filename was corrected and the existing result collected without repeating
traffic. The rekey validator was then invoked separately.

## Rekey under load

All sixteen child SAs rekeyed successfully during a 60-second 5 Gb/s offered
forward workload. Both inbound and outbound SPIs changed for every child;
sixteen installed child SAs remained afterward. Measured received throughput
was 4.999857 Gb/s, with 2397 TCP retransmissions and zero router IPv4/ESP queue
drops. A received 160/160 latency pings (p95 1.29 ms); B received 159/160
(p95 18.7 ms). The missing B ping is retained as a limitation, not hidden.

A's three registered OpenCrypto drivers all had pending=0 and blocked=0
afterward. Its active crypto sessions returned to 16, but the distribution
changed from 8/8 to 11/5 after overlapping rekeys. Least-active-session
selection balances new allocations against sessions alive at that moment;
later retirement can unbalance the survivors. It does not migrate existing
sessions or guarantee balanced traffic after rekeys. This is an additional
qualification for the placement candidate. No QAT heartbeat failures were
observed. These finite tests do not prove absence
of every memory leak, race or long-duration failure.

Evidence: `balanced-blocked-acceptance-20261213-152644` and
`all-peer-rekey-20261213-152842`. Sanitized metrics accompany this report.
Physical B/C62x candidate deployment and matched-pfSense OpenCrypto testing
are still outstanding. Nothing in this report adds an upstream approval.
