# Research checkpoint history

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
