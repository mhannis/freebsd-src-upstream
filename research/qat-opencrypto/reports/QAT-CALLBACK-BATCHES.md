# QAT completion-batch diagnostic — 2026-12-13

The running C62x QAT code on the Edge 3400 was observed during a paced
30-second reverse run, using a five-second function-tracing window and
199-Hz CPU stack sampling. This is an instrumented diagnostic, not a
controlled performance benchmark.

* Handler entries: 231,584; observed QAT callbacks: 2,654,804.
* Largest completed callback group: **511**.
* Maximum handler-entry-to-last-callback span: **1.457190 ms**.
* Whole-run received rate: 5.000469 Gb/s; TCP retransmits:
  2858; IPv4/ESP queue drops: 2771/2771.
* Whole-run WAN no-buffer, QAT enqueue retry and heartbeat-failure deltas: zero.

## What the observation does and does not measure

The response handler has an entry probe but no matching return probe in
this binary. The standalone ring-drain function's probes exist but did not
fire in the first diagnostic, consistent with an inlined active path.
Neither result means that QAT processed no responses.

The corrected program groups symDpCallback entries between successive
adf_response_handler entries on the same thread. The final group per thread
is not closed at trace termination. Duration runs from handler entry to
entry of the last observed callback; it excludes remaining final-callback
and handler-exit work, includes tracing/preemption delays, and is not full
ISR execution time. CPU keys for completed groups are sampled at the next
handler entry, so the report deliberately uses aggregate maxima rather than
claiming immutable CPU affinity. Probe overhead affects batch distribution.

CPU samples show `crypto_ret_thread` leading through the IPsec completion
callback to `netisr_queue_src`, as well as QAT interrupt callbacks. Thus the
observed path includes a deferred OpenCrypto completion thread between
the QAT response and software-network enqueue. Source review of CBIFSYNC
handling is consistent with this; do not assume ESP completion always runs
directly inside the QAT interrupt.

There were no queue-error records in the five-second probe window, despite
whole-run queue drops. This does not establish when the other drops occurred
or prove those probes cover every inlined path. Counter sampling across the
whole run is the next check. Batches of 511 are not proof of an unbounded
drain bug, nor does this trace justify a response-quota patch yet.

The first attempted script failed compilation before traffic/configuration
changes because the handler return probe is absent. The next ring-probe run
produced no batch counts. A later declaration-order compile error was also
corrected before traffic. These attempts are retained locally. The final
source and sanitized summary identify the successful measurement exactly.
The test namespace's original TIME_WAIT setting was restored; no driver or
kernel was replaced. Source: `qat-response-batches-20261213-161524`.
