# Reverse-loss timing — 2026-12-13

Two untraced 30-second runs offered 5 Gb/s over sixteen IPsec flows. Router
queue limit remained 1000. The 3400's cumulative IPv4 input-queue drops and
WAN receive no-buffer counter were sampled once per second for 45 seconds,
covering setup, traffic and completion. No function tracing was enabled.

| Port base | Received Gb/s | Retransmits | Software drops | NIC no-buffer increments at approximately N seconds |
|---|---:|---:|---:|---|
| 44000 | 5.000434 | 1563 | 0 | 10s: 102 |
| 45000 | 5.000502 | 2271 | 76 | 7s: 310, 15s: 948, 17s: 306, 18s: 298, 27s: 57 |

The second run recorded 76 software queue drops in the interval ending
approximately 15 seconds after the iperf start timestamp. NIC receive loss
also occurred at several points through the run. Loss is therefore not
confined to initial connection startup. The first run did not reproduce
software loss and must not be used to claim its timing was established.

Times use whole-second counter snapshots and iperf's start timestamp, not
packet-level timestamps. The second run recorded a post-run bracketed
firewall/VM clock comparison within the one-second allowance. The first
run predates that explicit clock check; its time offset has that additional
qualification. Sampling does not identify the exact stalled thread or tie
each retransmission to an observed counter event. IPv4/ESP counters overlap.

Both runs restored the test namespace setting and verified the host namespace
unchanged. No permanent router setting, kernel or driver was changed. These
results justify investigating completion/network scheduling around drops,
not an unproved QAT interrupt-budget patch or permanent queue increase.
