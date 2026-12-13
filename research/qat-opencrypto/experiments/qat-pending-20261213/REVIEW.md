# Driver-local pending queue: implementation and acceptance record

AI-assisted experimental development, December 13, 2026. No new DCO sign-off
or upstream submission. Acceptance is pending; compilation and reference
correctness are not a performance claim.

## Implementation

The candidate changes QAT OCF and its private instance structure, with no
OpenCrypto source or ABI changes. A control rebuild reproduced the existing
15.1 module `b6137256083a559c0e5628f8dedc2cc66bb56368b50c3f699faecf1a0ccf67e6`.
The new 15.1 module is
`61abe6759bd8579517bbe847769bece0305f03e1b372f14c88e358f849c45aee`.
The pfSense build control reproduced
`0edf1876812e77bd68a84e4029608fb63ccc9380a3efaf38008004993719c446`;
its candidate is `fbe70b94765ad13428910092a618e87ef369568c6c23ad76894a29f64d3c24e0`.
Both builds completed without compiler warnings/errors. These are matching
environment experimental artifacts, not generic downloadable kernel modules.

* Each instance has a preallocated 1024-pointer ring, a short admission lock,
  and one drain owner. Its cap includes the owner so retrying the head always
  has a reserved slot. No per-request queue allocation is performed.
* Waiting requests are unprepared. Only the one head may retain a prepared
  cookie across hardware/session shortages; this avoids repeated mapping and
  avoids consuming the cookie pool with every queued request.
* An empty queue admits a direct submission. Later admissions cannot bypass
  an owner or retained head. This serializes preparation within an instance;
  that cost is explicitly a performance risk to measure.
* Each instance has its own worker, with a 64-request invocation budget.
  Completion scheduling is coalesced. A generation counter catches a recovery
  racing a failed attempt, and an independent earliest one-tick timer covers
  the no-completion case. No allocation/DMA work or crypto_done callback is
  performed under the admission lock.
* Success transfers ownership to hardware; the submission path must not
  dereference a potentially completed request/cookie. Terminal errors clean
  mappings before exactly one crypto_done. Resource retries retain ownership.
* A full queue reports ENOBUFS through crypto_done, without EAGAIN redispatch.
  This is explicit overload loss, not successful backpressure. The inspected
  ESP callbacks redispatch EAGAIN but treat other errors as terminal cleanup.
  No claim is made that a bounded queue eliminates overload losses.
* Normal OpenCrypto consumers must keep requests/sessions alive until their
  callbacks complete, as for any asynchronous driver. Disable refuses active
  sessions/queue owners, and instance shutdown drains workers before teardown.
  This does not support a consumer illegally freeing an outstanding session.

The runtime selector defaults off. Change diagnostic selectors only between
quiescent trials; switching during active legacy submissions is not an ordering
guarantee. Force/injection knobs are local-test diagnostics and default zero.
Neither existing OpenCrypto ERESTART nor any custom framework fix is required
when the candidate is exercised with `hw.qat_native_backpressure=0`.

## Physical correctness completed on A

`pending-stock-a-20261213-170338` cloned a test boot environment and used the
retained stock 15.1 kernel
`306f978366ce12fd224fabca7668c151a2b070d3500fe796b5bed9d1ac8857ee`.
The custom blocked-scan sysctl was absent. The normal default boot environment
remained untouched and next-boot selected. B and the 3400 were unchanged.

`pending-correctness-a-20261213-170517` completed:

* 33,360 independent OpenSSL AES-128/256-GCM reference encrypt/decrypt checks;
  1,112 deliberately invalid tags rejected, zero unexpected errors.
* Off/on/forced-worker/preallocation-shortage/prepared-head-shortage/off-return
  phases with 1, 8 and 32 concurrent workers sharing variable-AAD sessions.
* A deliberately injected prepared-head terminal error returned EIO once.
* A one-request queue with finite resource holds admitted one caller and
  explicitly rejected 31 others with ENOBUFS. The admitted caller completed.
* Subsequent reference work recovered; all pending counts, owners and active
  sessions drained. QAT heartbeat failures stayed zero. Disable/re-enable
  succeeded after drain. This is not full reset/hardware-failure validation.

During restoration, the initial script incorrectly generated A's benchmark
aliases from B's template and briefly included B's lab outer address. Before
traffic, the extra aliases were removed, A's observed 198.18.2.x inner addresses
and 198.19.0.11/.14 outer addresses restored, and the router relearned B's outer
ARP entry. The staging script is corrected. No traffic result is taken from
that incorrect setup; production interfaces were not involved.

## Traffic gates

Use same-runtime off/on/off/on, fixed TCP tuples and unchanged A/B SPIs.
Record each peer separately, resource retry counters, queue-full drops,
loaded latency and post-decryption/NIC loss. The first balanced control shows
no QAT resource pressure; it cannot prove the candidate resolves retry-induced
reordering. Concentrated sessions are a separate fixture, not a comparable
whole-binary performance result. Do not deploy to additional peers on the
strength of a favorable single run.
