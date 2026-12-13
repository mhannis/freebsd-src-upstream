# Reproducing this experiment

Use the source snapshots and matched build scripts beside this report. The
baseline is the preceding ring-credit candidate, not upstream stock QAT.
The 15.1 and pfSense modules have different hashes and are not interchangeable.
The 3400 build reproduces the retained baseline module before building the
candidate; this does not establish compatibility with arbitrary pfSense builds.

## Direct comparison

The diagnostic source is `tests/qat-direct-exercise15.c` in the research root.
It selects `qat_ocf0` using `CIOCFINDDEV`; this is not a software crypto test.
The tested invocation is:

```
qat-direct-exercise <128|256> 1400 <1|8|32> 3 <encrypt|decrypt>
```

For each immutable owner mode in `1,0,1,0`, drain and remove crypto sessions,
unload the QAT wrapper, set `hw.qat_owner_nolock` in the kernel environment,
and load the matched experimental wrapper by its explicit path. Read the
selector back and remove/restore the temporary kernel-environment override.
Do not change this mode under live sessions. Runtime reload may also reattach
dependencies and reset hardware counters; take new snapshots after each load.

Hold these settings fixed in every direct trial:

```
hw.qat_pending_enable=1
hw.qat_pending_inline=8
hw.qat_pending_minfree=32
hw.qat_balance_sessions=1
hw.qat_native_backpressure=0
```

Run bits 128 then 256, threads 1 then 8 then 32, and encrypt then decrypt.
That is 12 cases per mode and 48 cases per appliance. Record JSON output,
binary and kernel hashes, selectors, pending counters, active sessions and
heartbeat failures. Require zero reported crypto errors and drained sessions
after each mode. Means compare the two repetitions per mode. Do not convert
these short runs into an IPsec, energy-efficiency, or hardware-ceiling claim.

## Independent correctness

Source: `experiments/qat-instance-backlog-20261213/shared_aad_test.c`.
Unlike the throughput exercise, this compares results with independent OpenSSL
operations, including invalid authentication tags. Invocation:

```
shared-aad-test <128|256> <1|8|32> 30
```

Run the six phases: requested pending off, on, forced worker admission,
24 finite pre-preparation shortages, 24 finite prepared-enqueue shortages,
and requested off again. Reset the finite fault-injection selectors for each case.
In immutable owner mode, requested pending off still uses the owner path.
These phase names must not be represented as locked/unlocked controls.

Separately require one injected terminal EIO, then a one-entry pending queue
with 80 finite pre-preparation shortages and 32 submitters producing ENOBUFS.
These are expected diagnostic failures, not successful cipher operations.
Restore capacity 1024, force and all injections to zero, then run
`shared-aad-test 256 32 60` and verify recovery. Drain all sessions before the
driver enable/disable check. Per appliance: 33,360 successful reference
operations and 1,112 rejected invalid tags, plus the expected failure cases.

`experiments/qat-pending-20261213/cbc-hmac-reference.c` supplies 2,000 additional
AES-128/256-CBC and SHA-256 HMAC reference operations across two runs, with the
second exercising 24 finite prepared-enqueue retries. None of these tests
injects a PCIe hardware fault or establishes device-reset recovery.

## IPsec integration

Use sixteen AES-256-GCM children: eight to each 680 from the 3400. Send sixteen
TCP flows from a separate plaintext host through the 3400, at 312.5 Mb/s each
for 60 seconds, route MTU 1440. Rekey all sixteen children after traffic starts.
Repeat in reverse. Check that all inbound/outbound SPIs changed, all sixteen
children remain installed, pending and deferred session queues drain, and
terminal-error and heartbeat counters do not increase. Preserve network drops,
TCP retransmissions and loaded ping results even when crypto checks pass.

For a separate inline-drain control, retain the same SAs and TCP source ports;
change only inline budget `0,8,0,8` on A. Other devices stay unchanged.
Wait for previous fixed-port sockets to close, and reserve those ports from
ephemeral allocation in the isolated generator namespace. Restore namespace
settings after the matrix and compare SPI identity by child and direction,
not by presentation order. This isolates inline draining from mutex omission.

Operational credentials, production configuration and access helpers are
intentionally excluded. These experiments require an isolated lab and the
matching reviewed build; no new DCO or upstream acceptance is implied.
