# Owner-mode IPsec integration checks

All three physical appliances use exclusive-owner mode1, inline budget8,
minimum-free threshold32, balanced session assignment, and native framework
backpressure0. Both 680 cores are stock FreeBSD 15.1; the 3400 core is unchanged.
Sixteen AES-256-GCM child SAs link the 3400 to both 680s. The D-1528 VM only
generates plaintext traffic. Offered rate is 5 Gb/s aggregate over sixteen
TCP streams for 60 seconds. All sixteen children rekey during traffic.
These are functional checks, not a controlled old/new throughput comparison.

| Direction | Delivered Gb/s | TCP retransmits | IPv4 queue drops | ESP queue drops | QAT admission drops A/B/3400 | A/B ping replies |
|---|---:|---:|---:|---:|---|---|
| forward | 4.7757 | 7101 | 0 | 0 | 97/0/1833 | 160/160, 160/160 |
| reverse | 5.0003 | 11242 | 0 | 0 | 230/0/0 | 160/160, 160/160 |

Each completed record verifies that all old inbound/outbound SPIs changed,
the expected child count remains installed, driver pending work and deferred
session retirement drained, and no new terminal driver error or QAT heartbeat
failure was observed. QAT admission drops are explicit ENOBUFS when the bounded
driver queue is full; they are not included in the separate terminal-error counter.
The rekey checks therefore pass crypto/lifetime checks but NOT zero-loss acceptance.
One candidate for further profiling is retirement ownership handoff: while a
retirement waits, data admission queues behind it and the deferred task has a
one-tick retry. This is a source-based hypothesis, not a measured sole cause of
these drops. Do not silently enlarge the queue or claim the drop issue is fixed.
Rekeys change RSS inputs; these rates cannot be attributed to mutex omission.
They do not establish packet-order correctness, a production soak, hardware-reset
recovery, or that the historical retransmission issue is resolved.

Lab setup correction: B's stock-core boot setup omitted its second outer address.
The address was restored on the isolated VLAN and charon restarted before these
tests. The failed pre-test negotiations involved no submitted QAT work. The
restore helper now skips already-installed children and preserves failure output.
The boot fixture now restores both observed outer aliases.

Sources: `owner-rekey-forward-20261213-181735`, `owner-rekey-reverse-20261213-181902`.
