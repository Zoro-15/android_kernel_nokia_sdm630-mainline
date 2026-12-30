# PL2 (sdm630) Linux 6.18 Driver Hardening TODO

Tracking runtime sanitizers, static analysis, fuzzing, and remaining
bring-up tasks for `staging/main` (`sdm660_defconfig`).

Note: Nokia LK (`aboot`) caps `Image.gz-dtb` at **16,744,448 bytes**.
Dropping hibernation and debug bloat (`bef4b4cdc`) reduced `Image.gz-dtb`
from `15,940,217` bytes to `14,944,053` bytes (`~1.72 MiB` headroom).

---

## Runtime Sanitizers & Debug Flags (`arch/arm64/configs/sdm660_defconfig`)

### Currently Enabled (`=y`) and Under Test

- [x] `CONFIG_KFENCE=y` - low-overhead sampling detector for heap UAF,
  OOB, and invalid-free bugs (default 100 ms interval, 255 objects).
- [x] `CONFIG_DEBUG_ATOMIC_SLEEP=y` - catches sleeping inside spinlocks,
  RCU read-side critical sections, preempt-disabled code, or IRQs.
- [x] `CONFIG_DEBUG_LIST=y` - extended linked-list corruption checks
  (also selects `CONFIG_LIST_HARDENED`).
- [x] `CONFIG_UBSAN=y` + `CONFIG_UBSAN_BOUNDS=y` - warning-only
  compile-time-known array-index bounds checking (`CONFIG_UBSAN_TRAP`
  explicitly disabled so warnings log instead of aborting).
- [x] Existing diagnostics kept active: `CONFIG_DEBUG_FS=y`,
  `CONFIG_PANIC_TIMEOUT=10`, `CONFIG_DETECT_HUNG_TASK=y`,
  `CONFIG_HARDLOCKUP_DETECTOR=y`.

### Intentionally Deferred (Heavy Overhead / 16 MiB LK Limit)

Test these one at a time in a separate debug-only `boot.img`, ideally
after moving large `=y` drivers (`ATH10K_SNOC`, `IPA`, etc.) to `=m`:

- [ ] `CONFIG_KASAN=y` - strongest heap/stack/global memory checker,
  large image size and CPU/RAM cost.
- [ ] `CONFIG_PROVE_LOCKING=y` (`lockdep`) - deadlock and lock-order
  inversion detector; large image/RAM footprint.
- [ ] `CONFIG_DEBUG_LOCK_ALLOC=y` - lock ownership tracking (pulled by
  `PROVE_LOCKING`).
- [ ] `CONFIG_DEBUG_KMEMLEAK=y` - leak hunt for `kgsl`, `vidc_3x`,
  `ION`/`dma-buf`, and `camera_v2-legacy`.
- [ ] `CONFIG_DEBUG_OBJECTS=y` - catches freed-while-active timers,
  workqueues, and `rcu_head` objects.
- [ ] `CONFIG_DEBUG_PAGEALLOC=y` / `CONFIG_SLUB_DEBUG_ON=y` - heavy
  allocator/page checks.
- [ ] `CONFIG_DEBUG_VM=y` - VM invariant assertions (high hot-path cost).
- [ ] `CONFIG_FAULT_INJECTION=y` - error-path unwinding stress.
- [ ] `CONFIG_UBSAN_BOOL=y`, `CONFIG_UBSAN_ENUM=y`,
  `CONFIG_UBSAN_SHIFT=y`, `CONFIG_UBSAN_DIV_ZERO=y`,
  `CONFIG_UBSAN_ALIGNMENT=y` - kept `# is not set` to limit size and
  avoid noisy reports in forward-ported 4.19 code.
- [ ] `CONFIG_UBSAN_TRAP=y` - keep off unless size-constrained; turns
  every UBSAN hit into an exception.

---

## Static Analysis (CI)

- [x] Added `.github/workflows/static_analysis.yml` (non-blocking
  `W=1` + `C=1 CHECK=sparse` against `drivers/gpu/msm/`,
  `drivers/video/fbdev/msm/`, `drivers/platform/msm/ipa/`,
  `drivers/media/platform/msm/`, and `drivers/power/supply/`).
- [ ] Triage and fix high-signal `W=1`/`sparse` findings (`__user`
  address-space mismatches, uninitialized variables, integer overflows,
  missing error unwinds) from uploaded workflow artifacts.
- [ ] Optional: add a `smatch` job (built from source in CI) for deeper
  NULL-deref and bounds checking on the same five directories.

---

## Fuzzing, `kselftest`, VTS & Targeted CTS

- [x] Added `scripts/pl2_tests/pl2_ioctl_smoke.c` (safe boundary ioctl
  and `open()`/`close()` repeat probe) and
  `scripts/pl2_tests/run_pl2_tests.sh` (device runner + `dmesg`
  sanitizer scan). Built automatically in `static_analysis.yml`.
- [ ] Run `pl2_ioctl_smoke` on device under the sanitizer `boot.img`
  and inspect `dmesg` for `KFENCE`, `UBSAN`, atomic-sleep, or list hits.
- [ ] Extend fuzzing beyond invalid magic probes: add `syzkaller`
  syscall descriptions (or targeted C harnesses) for valid `_IOR`/`_IOWR`
  entry points on `/dev/kgsl-3d0`, `/dev/video*`, `/dev/ipa`,
  `/dev/adsprpc-smd`, and `/dev/ion`.
- [ ] Run targeted `kselftest` (`dma-buf`, `futex`, `timers`,
  `seccomp`, `bpf`).
- [ ] Run `vts_kernel_*` (`vts_kernel_ltp`,
  `vts_kernel_proc_file_api_test`, `vts_kernel_encryption_test`,
  `vts_kernel_net_tests`) and core HAL VTS suites.
- [ ] Run targeted CTS modules: `CtsGraphicsTestCases` / `dEQP`,
  `CtsMediaDecoderTestCases`, `CtsMediaEncoderTestCases`,
  `CtsCameraTestCases`, `CtsSensorTestCases`.
- [ ] Subsystem torture loops: 100x rotation + HWC video overlay,
  50x `s2idle` suspend/resume with Wi-Fi + USB charging, forced SSR
  recovery check, `stress-ng` + `fio`, and 10%->100% charge-cycle log.

---

## Remaining PL2 Bring-Up & Hardening Backlog

- [ ] Re-run smoothness audit after rebuilding ROM with updated
  `m_android_device_nokia_PL2` (`a2806b6`, `dac14b5`) and
  `m_android_device_nokia_sdm660-common` (`0333d47`, `ee10811`,
  `6555746`).
- [ ] Fix camera `0` devices (capture early `QCamera`/`mm-camera` logs;
  add `func_tbl NULL` and `csiphy NULL` shutdown guards).
- [ ] Switch `tas2557` to `request_firmware_nowait()` to remove the
  early `/vendor` mount race.
- [ ] Add `vdd-3.3-ch1-supply = <&vreg_l19a_3p3>;` to `&wifi` in
  `sdm630-nokia-pl2.dts`.
- [ ] Investigate remaining `4950ms` GPU histogram overflow entries
  (`kgsl_sync` fence signaling vs SurfaceFlinger pacing).
- [ ] Bisect and retire `hold_domain_states=Y` (`885af7113`) and MMSS
  clock hold (`cb1d416f9`), then enable
  `CONFIG_ARM_SMMU_DISABLE_BYPASS_BY_DEFAULT=y`.
- [ ] Hardware-verified follow-ups: SDM630 `ICE` v2 (`blk-crypto`),
  `cont_splash_mem` (35 MiB) reclaim after handoff, proper
  `smb5`/`qpnp-fg` + HVDCP IIO shim, and SELinux enforcing.
- [ ] Upgrade `powerhint.json` `"Path"` to `"Paths"` to clear the
  harmless `libperfmgr` format warning.
