# Edge 680 B: independent combined-candidate correctness

December 13, 2026. B booted a one-boot clone with exact FreeBSD 15.1 kernel
`bc77667a4862fb3548fdb3ff6c75efd8db359a7034fe5e3b2cfdfa9e13c2d7d1`
and QAT OCF module
`b6137256083a559c0e5628f8dedc2cc66bb56368b50c3f699faecf1a0ccf67e6`.
Support QAT and IPsec module hashes matched A before staging. The stock
`default` environment remains the next-boot fallback. The 3400 kernel was
not changed. B's wall clock was aligned before the reference/tunnel work;
its isolated lab NTP service remains disabled.

## Tests completed

* Twenty deterministic null-driver tests across fast-path off/on/off/on:
  6,144 completions, including 1,024 migrated requests; zero errors or
  external wakeup rescues. The independent-driver case completed 64 requests
  before releasing the first driver's blockage. Async/batch admission
  scenarios reported no unintended older-request bypass. The test module
  was unloaded using its verified loaded ID.
* Four iterations each of AES-128 and AES-256-GCM asymmetric close/refill:
  30,720 operations matched independent OpenSSL results; 1,024 corrupted tags
  were rejected; zero unexpected errors. Placement was 16/16, selective
  release left 16/0 or 0/16, refill returned 16/16. After every run active
  sessions and both instance counts drained to zero; heartbeat failures zero.
* B's eight lab child SAs were restored with 16 crypto sessions at 8/8.
  Charon's full 0-15 CPU mask was restored. Its plaintext iperf listeners
  were restarted after the reboot.

This validates the combined experimental stack on a second physical C3xxx
appliance. It is not a stock-core driver-only result, a throughput comparison,
a complete concurrent-teardown proof, or C62x core validation. The planned
B throughput matrix was not started before Mark redirected work to a
driver-only plan. Preserve these results separately from that future matrix.

Sources: `b-candidate-boot-20261213-162350`,
`ocf-blocked-null-b-20261213-162557`, and
`placement-churn-reference-b-20261213-164447`.
No new PR or DCO sign-off was added.
