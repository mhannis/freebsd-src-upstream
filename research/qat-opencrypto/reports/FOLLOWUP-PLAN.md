# Follow-up validation plan — 2026-12-13

Keep the current A kernel/module, B control, and 3400 baseline fixed. No
production network, workstation NIC, BIOS or new upstream submission changes.

1. **Rekey robustness:** Retain the post-rekey session distribution, measure
   unpaced forward load, repeat A's eight child rekeys three times, and measure
   each resulting state. Record per-peer delivery, latency, session retirement,
   QAT health and drops. SPI/RSS changes prevent a pure placement-policy claim.
   Change placement policy only if the resulting concentration has a measured
   cost that the policy can reasonably prevent.
2. **Reverse loss attribution:** Two paced 5 Gb/s reverse trials with before/
   after 3400 crypto/NIC/queue, peer crypto/queue, Linux endpoint, and ESXi
   physical/virtual receive counters. No tuning changes. Distinguish receiver
   drops from router drops and crypto reordering; do not add overlapping counters.
3. **Callback interaction:** The notification-coalescing prototype did not fix
   the earlier queue-scan bottleneck. With that bottleneck reduced, compare its
   existing runtime selector on/off/on/off on unchanged SAs and binaries. This
   is a new interaction test, not erasure of the previous negative result.
   Restore the retained disabled setting until results justify a change.
4. **Correctness before propagation:** Run the already built asymmetric
   session close/refill fixture and reference cryptography checks on A. Do not
   propagate an unproved performance candidate to B or the unmatched pfSense
   core. Keep new evidence in the research branch with exact limitations.

Acceptance requires repeatable improvement with a plausible measured mechanism,
correct cryptographic results, recovery after pressure/rekeys, and no hidden
degradation in the other peer or loaded latency. A negative result is retained.

All four steps completed; see FOLLOWUP-VALIDATION.md. Fixed-flow controls
subsequently confirmed the blocked-scan gain and did not justify a queue-size
increase. The next bounded diagnostic varies only inner TCP flow assignments
at fixed reverse offered rate, recording per-worker queue and NIC drops.
No new driver change is justified solely by observing an uneven worker count.
