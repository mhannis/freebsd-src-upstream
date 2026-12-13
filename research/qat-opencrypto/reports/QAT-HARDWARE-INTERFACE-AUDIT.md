# C3xxx / C62x low-level hardware-interface audit

## Scope and conclusion

The user's objective is coverage of the QAT hardware interface: PCIe/CSRs,
DMA, transport rings, interrupt controls, arbitration, acceleration engines,
firmware administration, virtualization, and reliability. OpenCrypto
algorithm registration and application integrations are outside this audit.

Initial source inventory, December 13, 2026. The present driver cannot yet
be described as implementing every documented hardware function. Several
controls are implemented with fixed policy, and Gen2 virtualization hooks
are explicitly disabled/stubbed. Neither finding by itself is a defect.

The strongest achievable completeness claim is coverage of the public
hardware/firmware specification for the exact SKU and firmware, with
explicit exclusions and tests. It cannot cover undocumented or restricted
silicon behavior. A callback's existence is not proof of correctness; a
missing Gen4/Gen6 feature is not a C3xxx/C62x defect.

## Evidence boundary

Inspected the local `freebsd-src-1600028/sys/dev/qat` ADF/HAL source and
module build lists. The accompanying JSON pins source files by SHA-256 and
records the C3xxx/C62x hardware-operation assignments and selected controls.
This is a source inventory, not binary attestation of every component on
all three hosts. Any patch must also be checked against the actual 15.1
build tree before deployment to the 680s.

Previous independent physical reads on both Edge 680s and the Edge 3400
found firmware 4.18.0, two interrupt-mode crypto banks, configured 10 us
coalescing, and IRQ/worker affinity allowing CPUs 0-15. Those values are
configuration/OS state, not QAT CSR readback. See
[hardware controls](QAT-HARDWARE-CONTROLS.md).

No hardware, firmware, driver binary, or runtime settings were changed.
No fresh throughput or correctness tests were run for this inventory.

## Coverage ledger

Paths below are relative to `sys/dev/qat/`.

| Hardware interface | Source implementation/evidence | Current disposition / verification needed |
|---|---|---|
| SKU, fuse, soft-strap and engine discovery | `qat_hw/qat_c3xxx/adf_c3xxx_hw_data.c` and `qat_c62x/adf_c62x_hw_data.c`: accelerator/AE masks, capability masks and BAR selection | Implemented. Cross-check enabled-engine masks, stepping, and firmware capability response on each exact box; do not infer features from a family name alone. |
| PCIe attachment and payload configuration | Device attach code under those same hardware directories | Existing MPS work is tracked in the separate two-fix upstream PR; do not resubmit it. Capture current endpoint/ancestor settings when doing register verification. |
| Ring base/size/head/tail and status CSRs | `qat_common/adf_gen2_hw_data.c`, `adf_transport.c`, `include/common/adf_transport_access_macros.h` | Implemented. Readback can establish the configured transport; validate ring alignment, message sizes, wraparound and head/tail ownership independently. |
| Response-ring watermarks | `adf_transport.c` passes `ADF_RING_NEAR_WATERMARK_512` and `ADF_RING_NEAR_WATERMARK_0` to response-ring configuration | Hardware fields are programmed with fixed constants. Establish their exact generation-specific semantics before considering tunability. Not evidence that increasing either value helps. |
| DMA buffers and firmware-visible addresses | `qat_common/qat_freebsd.c`, `adf_freebsd_admin.c`, transport and HAL allocation paths | Present; requires end-to-end map/sync/unmap and publication-order review. This pass does not certify all DMA paths. |
| Interrupt generation, masking, acknowledgement and rearming | `adf_gen2_hw_data.c`, `adf_transport.c`, `adf_isr.c` | Implemented. Audit shared bank/ring semantics and readback without acknowledging/clearing status inadvertently. |
| Hardware interrupt coalescing | `adf_get_coalesc_timer`, `adf_init_bank`, `adf_enable_ring_irq` in `adf_transport.c` | Implemented initialization and CSR write path; no exposed live timer metadata/control/readback. Clock conversion and limits need verification. Config-disabled uses minimum time in the combined coalescing path, not a literal zero timer. |
| CPU interrupt placement | `adf_isr.c`, generated bank affinity in `adf_cfg_section.c` | OS binding path exists; all-CPU masks observed on our hosts. CPU placement is an OS policy around MSI-X, not an extra QAT crypto feature. Check binding return handling and effective masks. |
| Arbitration / ring-to-service and worker mapping | `adf_hw_arbiter.c`, device-specific mapping callbacks | Implemented, including ring flow-control setup and worker-to-service register writes. Preserve prior arbiter patch tracking; validate masks/CSR values rather than assuming every declared engine is enabled. |
| Engine reset/start and firmware image loading | `adf_accel_engine.c`, `qat_hal.c`, `qat_uclo.c`, device callbacks | Implemented. Audit selected image, AE ownership/masks and supported firmware contract; no assumption that all firmware commands apply to this generation. |
| Firmware administration and clock measurement | `adf_freebsd_admin.c`, `adf_clock.c` | Implemented admin initialization, constants, firmware status, timer, compression capability and heartbeat timer requests. Inventory header commands separately from commands supported by the loaded firmware. |
| Heartbeat, firmware counters and diagnostic state | `adf_heartbeat.c`, `adf_fw_counters.c`, FreeBSD debug interfaces | Implemented and exposed. Prior sparse-mask heartbeat work stays in its existing patch series. Counter availability alone does not prove full health/recovery coverage. |
| ECC/parity, slice-hang watchdog and error logging | Device `enable_error_correction`, `adf_dev_err.c`, admin watchdog setup | Implemented paths. Need register/mask and documented errata comparison; no deliberate malformed DMA or uncontrolled hardware-fault test. |
| PCIe AER / FLR / reset lifecycle | `adf_aer.c` and device pre/post-reset callbacks | FLR with secondary-bus-reset fallback exists, plus pre/post-reset AER handling. Requires separate quiesce, timeout, state-restoration and outstanding-request review. Source presence is not proof that the OS survives every hardware fatal error. |
| Gen2 PF/VF communication and SR-IOV management | `include/adf_gen2_pfvf.h` selects `adf_pfvf_comms_disabled`; `include/common/adf_common_drv.h` has no-op/return-zero SR-IOV/PF helper bodies | Explicitly incomplete/disabled in this source path. Distinguish PF management from any other VF driver. No current bare-metal performance benefit is established by filling these out. |
| Firmware-dependent utilization / rate limiting | Public Intel guide describes per-VF, per-service controls requiring appropriate firmware/profile | Not established for this installed stack by this pass. Treat as firmware + driver integration work, not a missing universal register toggle. |
| New-generation telemetry, power and transport features | Mixed-generation source contains callbacks and definitions beyond C3xxx/C62x | Not classified as omissions without positive hardware-generation evidence. Avoid porting modern constants/register offsets blindly. |

## Priority and completion criteria

Follow-up: [physical Gen2 register readback](QAT-GEN2-REGISTER-READBACK.md)
verified timer conversion, ring sizes and enable masks on both 680s and the
3400. Interrupt source-select bit 3 remains an explicit unresolved
source/readback difference. No configuration or driver change resulted.

1. **Coalescing and ring controls:** map each applicable register/field,
   units, bounds, ownership and safe read semantics. Compare generated
   configuration, software-cached value and actual CSR value. Review the
   timer conversion and rearm path; add read-only metadata before a setter.
2. **Transport/arbitration:** verify active ring/engine mappings, DMA
   ordering, and head/tail publication. Separate unused tuning capability
   from incomplete hardware support; retain existing fixes and controls.
3. **Reliability:** map ECC/AER/slice-hang/heartbeat masks and reset sequences
   to Intel's public documentation and known errata. Validate lifecycle with
   bounded fixtures before hardware reset testing.
4. **Optional interfaces:** retain explicit SR-IOV/PF-VF and special-firmware
   items in the ledger. Complete them only with an applicable specification
   and a test environment that exercises the feature.

For every row, record: hardware/SKU applicability, specification reference,
driver function and register/command, fixed versus configurable policy,
runtime readback, validation method/result, and unresolved limits. A row
can close as implemented+tested, deliberately unsupported with rationale,
not applicable, or blocked on missing documentation. Unknown is not passed.

Hardware verification and changes remain in the isolated lab. Apply one
variable at a time with a restoration path, keep QAT enabled and IPsec-MB
disabled, and measure both throughput and latency before calling a control
an improvement. No new performance claim follows from this inventory.

## Intel references

* [336210, QAT 1.7/1.8 programmer's guide, revision 031](https://cdrdv2-public.intel.com/710060/336210_Intel%20QAT%20--%20CE%20PG_rev031.pdf): legacy hardware transport, interrupt processing, firmware health, affinity, and firmware-dependent rate limiting.
* [336211, release notes revision 037](https://cdrdv2-public.intel.com/710057/336211_Intel%20QAT%20--%20CE%20RN_rev037.pdf): QATE-32322 records older Linux configuration knobs that did not affect coalescing, resolved in 4.5.0. It is not proof of the same defect in our stack.
* [C620 chipset datasheet](https://www.intel.com/content/www/us/en/content-details/613516/intel-c620-series-chipset-platform-controller-hub-datasheet.html): QAT PCIe architecture/configuration information, with platform-integration applicability checked separately for the D-2145NT.
* [Intel PCN119459-00](https://cdrdv2-public.intel.com/797112/PCN119459-00.pdf): confirms an NDA C620 errata document exists. Its listed adapter firmware changes are not automatically applicable to Dell's integrated QAT.

AI-assisted source audit and documentation. Not an upstream submission,
new DCO sign-off, or certification of exhaustive hardware support.
