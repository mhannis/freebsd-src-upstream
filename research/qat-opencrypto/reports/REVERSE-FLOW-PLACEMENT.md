# Reverse flow placement diagnostic — 2026-12-13

Three valid runs varied the sixteen inner TCP source ports while retaining
the router configuration, queue limit 1000, kernels/modules and SAs. Both
peers' sixteen inbound/outbound SPIs were checked before/after and unchanged.
Each run offered 5 Gb/s for 30 seconds through the 3400, from the two 680s
to the plaintext VM. Actual tuples were recorded and ports verified.

| Client port base | Received Gb/s | TCP retransmits | IPv4 / ESP drops | WAN RX no-buffer | Workers with software drops |
|---|---:|---:|---:|---:|---|
| 44000 | 5.000505 | 3357 | 2725/2725 | 463 | 4: 395, 5: 2330 |
| 45000 | 5.000609 | 2233 | 1034/1034 | 1049 | 0: 761, 1: 273 |
| 46000 | 5.000418 | 2708 | 2259/2258 | 271 | 2: 2259 |

The 3400's QAT enqueue/cookie/session retry deltas were zero in all three
valid runs. LAN no-buffer deltas were zero. NIC and software-queue losses
are distinct stages; IPv4 and ESP queue-full counters overlap and must not
be added. This does not assign every TCP retransmission to a specific drop.

Changing tuples changed the post-decrypt work distribution and the workers
on which loss occurred. This supports controlling flow placement, not a claim
that hashing alone is the root cause. A worker with less queued traffic can
also lose packets; instantaneous bursts and scheduling matter, not merely
total packets per worker. The snapshots show queue loss after decryption,
not a demonstrated QAT resource-exhaustion event.

## Excluded run and harness correction

The fourth assignment (port base 47000) had one iperf process fail. Its
stderr was empty and the harness discarded its JSON stdout error, so the
original failure cause is unavailable. The whole run was rejected. The
runner now preserves JSON errors, exit status and stderr. A separate retry
with all sixteen streams passed at 5.000509 Gb/s, with zero retransmissions
and IPv4/ESP queue drops. This retry did not have the same additional NIC
snapshot pair as the three tabled runs and is not substituted silently.

The previous port-42000 queue comparison had no software loss. A follow-up
1000/2048/1000/2048 test used port-44000, where loss was observed. The
return-to-1000 trial also had no loss, so a repeatable buffering benefit was
not established; see LOSSY-FLOW-QUEUE.md. No source or permanent tuning change
is justified by this sweep alone. QAT remains enabled; IPsec-MB remains off.
