#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
#
# run_pl2_tests.sh - Starter runner for PL2 6.18 sanitizer & ioctl checks.
#
# Push to /data/local/tmp (temporary only) and run as root on the device:
#   adb push pl2_ioctl_smoke run_pl2_tests.sh /data/local/tmp/
#   adb shell chmod 0755 /data/local/tmp/pl2_ioctl_smoke /data/local/tmp/run_pl2_tests.sh
#   adb shell /data/local/tmp/run_pl2_tests.sh
# Remove afterwards:
#   adb shell rm -f /data/local/tmp/pl2_ioctl_smoke /data/local/tmp/run_pl2_tests.sh

set -u

SCRIPT_DIR="$(dirname "$0")"
SMOKE_BIN="${SCRIPT_DIR}/pl2_ioctl_smoke"

echo "=== PL2 Kernel & Sanitizer Info ==="
uname -a
echo "tainted: $(cat /proc/sys/kernel/tainted 2>/dev/null || echo unknown)"
if [ -r /proc/config.gz ]; then
    zcat /proc/config.gz | grep -E '^(CONFIG_KFENCE|CONFIG_DEBUG_ATOMIC_SLEEP|CONFIG_DEBUG_LIST|CONFIG_UBSAN|CONFIG_KASAN|CONFIG_PROVE_LOCKING|CONFIG_DEBUG_KMEMLEAK)=' || true
fi

if [ -x "$SMOKE_BIN" ]; then
    echo ""
    echo "=== Running pl2_ioctl_smoke ==="
    "$SMOKE_BIN" "$@" || echo "WARN: pl2_ioctl_smoke exited non-zero"
else
    echo "INFO: $SMOKE_BIN not found or not executable; skipping ioctl smoke"
fi

echo ""
echo "=== Checking dmesg for Sanitizer / Kernel Faults ==="
dmesg | grep -iE 'KFENCE|UBSAN|BUG:|Oops:|Unable to handle|Internal error:|sleeping function called from invalid context|list_add corruption|list_del corruption|WARNING:|cut here|SError|translation fault|hung_task|blocked for more than' || echo "CLEAN: no sanitizer or fault signatures in dmesg"

echo ""
echo "=== Next Manual / Host Test Suites (see TODO.md) ==="
echo "  kselftest (Linux host): make O=out ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -C tools/testing/selftests TARGETS='dma-buf futex timers seccomp bpf' install"
echo "  VTS (Android build):    atest vts_kernel_ltp vts_kernel_proc_file_api_test vts_kernel_encryption_test vts_kernel_net_tests"
echo "  CTS (Android build):    atest CtsGraphicsTestCases CtsMediaDecoderTestCases CtsMediaEncoderTestCases CtsCameraTestCases CtsSensorTestCases"
