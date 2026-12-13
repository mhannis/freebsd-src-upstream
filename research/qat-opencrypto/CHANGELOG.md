# Research checkpoint history

## 2026-12-13 — driver-local queue and ring-credit experiments

* Built a bounded request-reference queue with one retained prepared head,
  per-instance workers, explicit admission failure and recovery fallback.
* A uses the retained stock 15.1 kernel. Both module controls reproduced
  their existing hashes; the first candidate also compiled for the 3400.
* Independent reference, forced-shortage, terminal-error and cap tests passed.
* Version 1 failed traffic acceptance: -2.62% balanced and -6.06% concentrated
  A delivery, despite lower concentrated retransmissions. Retain its evidence.
* A separate ring-credit wake gate reduced redundant retries and improved
  delivery against version 1 in matched controls. Normal-baseline acceptance
  and broader hardware coverage remain distinct requirements.
* No production deployment, new core patch, DCO sign-off or PR was added.

## 2026-12-13 — driver-only direction and second-appliance correctness

* Documented a stock-OpenCrypto deployment target, bounded unprepared-request
  queue candidate, independent submission batching, and acceptance gates.
* B booted the exact experimental kernel/module used on A in a one-boot
  environment with the stock next-boot fallback retained.
* B passed 6,144 null-fixture completions, 30,720 reference operations and
  1,024 invalid-tag checks; eight child SAs and lab listeners were restored.
* These are experimental-core correctness results, not stock-core validation
  or a B throughput comparison. No new PR or DCO sign-off was added.

## 2026-12-13 — fixed-flow confirmation and follow-up validation

* Added fixed TCP tuples to the traffic runner and verified actual sockets;
  earlier ephemeral-port comparisons retain that explicit qualification.
* Reproduced the blocked-scan gain with unchanged A SPIs and fixed tuples:
  5.379/3.470/5.432/3.386 Gb/s enabled/disabled/enabled/disabled.
* Added three further eight-child rekey cycles and asymmetric session
  close/refill reference checks, including invalid authentication tags.
* Located remaining reverse loss at router NIC/post-decrypt queues; neither
  a larger queue nor completion coalescing earned a retained setting change.
* Added reverse inner-flow assignments and a second fixed-tuple queue-size
  comparison: the 1000-packet return control was loss-free, so 2048 is not
  established as a fix. Preserve a failed iperf trial and error-reporting repair.
* No new kernel/module was deployed in this follow-up, and no DCO or PR added.

## 2026-12-13 — queue contention and combined acceptance

* Added the four same-session blocked-queue fast-path controls, including
  the disabled return trials and loaded latency.
* Recorded the separate mutex diagnostic and its measurement limitations.
* Recorded balanced-session forward/reverse functional checks and remaining
  retransmissions/3400 queue drops; no general hardware-capacity claim.
* Added explicit reproduction, review and release requirements.
* Kept all changes experimental and separate from the initial MPS PR.

## 2026-12-13 — initial public research checkpoint

Commit `694b61d06deb3d828648deab2c43451cf4d6bb48` archived 99 source,
patch, test and report files. It includes the correctness tracker, historical
series, instance-placement controls, rejected cookie-FIFO and callback
coalescing experiments, and the initial blocked-queue candidate/null tests.

No checkpoint creates a new upstream PR or supplies Mark's DCO sign-off.
