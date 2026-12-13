# Blocked-queue fast path: fixed-flow confirmation — 2026-12-13

Same experimental FreeBSD 15.1 A kernel `bc77667a...`, QAT module
`b6137256...`, native backpressure and admission fairness enabled, completion
coalescing disabled. The fast-path selector was the only configuration
changed within the on/off/on/off matrix. A's sixteen crypto sessions were
deliberately concentrated on instance 0; charon's full CPU mask was restored
before traffic. B and 3400 configuration stayed unchanged.

Each trial used sixteen unpaced TCP streams for 40 seconds. Unlike the
earlier experiment, all sixteen inner TCP tuples were fixed and verified
from iperf's connected-socket records. A's sixteen inbound/outbound SPIs
were verified unchanged before/after. The recorded SPI identity assertion
is for A; it is not a separate recorded before/after assertion for B.

| Fast path | A Gb/s | B Gb/s | Aggregate Gb/s | A p95 ms | Retransmits | IPv4/ESP drops |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 2.174 | 3.205 | 5.379 | 23.4 | 21908 | 0/0 |
| 0 | 0.203 | 3.267 | 3.470 | 392.0 | 8474 | 0/0 |
| 1 | 2.169 | 3.263 | 5.432 | 46.1 | 14001 | 0/0 |
| 0 | 0.164 | 3.222 | 3.386 | 381.0 | 9346 | 0/0 |

The improvement reproduced with fixed TCP flow placement. This supports
the source/lock finding that unnecessary blocked-list scans impede QAT
completion progress under native backpressure. It does not establish a
general device-wide throughput gain, maximum QAT capacity, or elimination
of TCP retransmissions. The concentrated workload is intentionally adverse.
The baseline is the same experimental native-backpressure stack with the
scan optimization disabled; this is not a stock-pfSense versus fixed-pfSense
performance comparison.
Ping receipt counts and maxima, including any loss, are retained in the
accompanying measurements. Lower retransmissions in a collapsed trial
must not be interpreted as better delivery: it transferred much less data.

After the comparison, the fast path was restored to enabled, balanced
placement was restored with 16 sessions at 8/8, and the test namespace's
TIME_WAIT-reuse setting was restored. The host namespace stayed unchanged.
No pfSense kernel was replaced and no new upstream submission was opened.
Source: blocked-fixed-flows-20261213-155706.
