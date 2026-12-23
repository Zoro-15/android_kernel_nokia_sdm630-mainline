#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""
Patch an unpacked Android newc (070701) ramdisk.cpio for PL2 diagnostics:
  - Replace /init symlink with the static pl2_diag_init binary (0100750)
  - Set ro.adb.secure=0 in prop.default
  - Add /force_debuggable and /adb_debug.prop for second_stage_init
  - Optionally inject /pl2_adbkey.pub
"""

import argparse
import re
import sys
from pathlib import Path

CPIO_MAGIC = b"070701"
S_IFMT = 0o170000
S_IFREG = 0o100000


def align4(n: int) -> int:
    return (n + 3) & ~3


def align512(n: int) -> int:
    return (n + 511) & ~511


def parse_newc_cpio(blob: bytes) -> list[dict]:
    entries: list[dict] = []
    pos = 0
    total = len(blob)

    while pos + 110 <= total:
        magic = blob[pos : pos + 6]
        if magic != CPIO_MAGIC:
            raise ValueError(f"Bad cpio magic at offset {pos}: {magic!r}")

        fields = [
            int(blob[pos + 6 + i * 8 : pos + 14 + i * 8], 16)
            for i in range(13)
        ]
        (
            ino,
            mode,
            uid,
            gid,
            nlink,
            mtime,
            filesize,
            devmajor,
            devminor,
            rdevmajor,
            rdevminor,
            namesize,
            check,
        ) = fields

        name_start = pos + 110
        name_end = name_start + namesize
        if name_end > total:
            raise ValueError(f"Truncated cpio name at offset {pos}")
        name = blob[name_start : name_end - 1].decode("utf-8", "surrogateescape")

        data_start = align4(name_end)
        data_end = data_start + filesize
        if data_end > total:
            raise ValueError(f"Truncated cpio data for {name!r} at offset {pos}")
        data = blob[data_start:data_end]
        pos = align4(data_end)

        if name == "TRAILER!!!":
            break

        entries.append(
            {
                "ino": ino,
                "mode": mode,
                "uid": uid,
                "gid": gid,
                "nlink": nlink,
                "mtime": mtime,
                "devmajor": devmajor,
                "devminor": devminor,
                "rdevmajor": rdevmajor,
                "rdevminor": rdevminor,
                "check": check,
                "name": name,
                "data": data,
            }
        )

    return entries


def build_newc_cpio(entries: list[dict]) -> bytes:
    out = bytearray()
    next_ino = max((e["ino"] for e in entries), default=1) + 1

    def emit(entry: dict) -> None:
        name_bytes = entry["name"].encode("utf-8", "surrogateescape") + b"\x00"
        data = entry["data"]
        hdr = (
            f"070701"
            f"{entry['ino']:08x}"
            f"{entry['mode']:08x}"
            f"{entry['uid']:08x}"
            f"{entry['gid']:08x}"
            f"{entry['nlink']:08x}"
            f"{entry['mtime']:08x}"
            f"{len(data):08x}"
            f"{entry['devmajor']:08x}"
            f"{entry['devminor']:08x}"
            f"{entry['rdevmajor']:08x}"
            f"{entry['rdevminor']:08x}"
            f"{len(name_bytes):08x}"
            f"{entry['check']:08x}"
        ).encode("ascii")
        out.extend(hdr)
        out.extend(name_bytes)
        while len(out) % 4:
            out.append(0)
        out.extend(data)
        while len(out) % 4:
            out.append(0)

    for e in entries:
        if e["ino"] == 0:
            e["ino"] = next_ino
            next_ino += 1
        emit(e)

    emit(
        {
            "ino": 0,
            "mode": 0,
            "uid": 0,
            "gid": 0,
            "nlink": 1,
            "mtime": 0,
            "devmajor": 0,
            "devminor": 0,
            "rdevmajor": 0,
            "rdevminor": 0,
            "check": 0,
            "name": "TRAILER!!!",
            "data": b"",
        }
    )

    pad_len = align512(len(out)) - len(out)
    if pad_len:
        out.extend(b"\x00" * pad_len)
    return bytes(out)


def upsert_reg_file(
    entries: list[dict], name: str, data: bytes, mode: int
) -> None:
    for e in entries:
        if e["name"] == name:
            e["mode"] = S_IFREG | (mode & 0o7777)
            e["uid"] = 0
            e["gid"] = 0
            e["nlink"] = 1
            e["data"] = data
            return

    entries.append(
        {
            "ino": 0,
            "mode": S_IFREG | (mode & 0o7777),
            "uid": 0,
            "gid": 0,
            "nlink": 1,
            "mtime": 0,
            "devmajor": 0,
            "devminor": 0,
            "rdevmajor": 0,
            "rdevminor": 0,
            "check": 0,
            "name": name,
            "data": data,
        }
    )


def patch_prop_default(text: str) -> str:
    if re.search(r"^ro\.adb\.secure=", text, flags=re.MULTILINE):
        text = re.sub(
            r"^ro\.adb\.secure=.*$",
            "ro.adb.secure=0",
            text,
            flags=re.MULTILINE,
        )
    else:
        if text and not text.endswith("\n"):
            text += "\n"
        text += "ro.adb.secure=0\n"

    if re.search(r"^ro\.adb\.secure\.recovery=", text, flags=re.MULTILINE):
        text = re.sub(
            r"^ro\.adb\.secure\.recovery=.*$",
            "ro.adb.secure.recovery=0",
            text,
            flags=re.MULTILINE,
        )

    text = re.sub(
        r"^ro\.bpf\.kver_override=.*(?:\r?\n)?",
        "",
        text,
        flags=re.MULTILINE,
    )

    if re.search(r"^ro\.build\.version\.security_patch=", text, flags=re.MULTILINE):
        text = re.sub(
            r"^ro\.build\.version\.security_patch=.*$",
            "ro.build.version.security_patch=2026-12-05",
            text,
            flags=re.MULTILINE,
        )
    return text


def main() -> int:
    ap = argparse.ArgumentParser(description="Patch PL2 diagnostic ramdisk.cpio")
    ap.add_argument("--input", required=True, type=Path, help="Unpacked cpio input")
    ap.add_argument("--output", required=True, type=Path, help="Patched cpio output")
    ap.add_argument("--init", required=True, type=Path, help="pl2_diag_init binary")
    ap.add_argument("--adb-key", type=Path, default=None, help="Optional adbkey.pub")
    ap.add_argument(
        "--init-only",
        action="store_true",
        help="Only replace /init with pl2_diag_init; leave prop.default and debug props untouched",
    )
    args = ap.parse_args()

    init_bytes = args.init.read_bytes()
    if not init_bytes:
        raise ValueError(f"Empty init binary: {args.init}")

    entries = parse_newc_cpio(args.input.read_bytes())

    had_init = any(e["name"] == "init" for e in entries)
    if not had_init:
        raise ValueError("Input ramdisk does not contain an 'init' entry")

    upsert_reg_file(entries, "init", init_bytes, 0o750)

    if not args.init_only:
        prop_found = False
        for e in entries:
            if e["name"] == "prop.default":
                patched = patch_prop_default(e["data"].decode("utf-8"))
                e["data"] = patched.encode("utf-8")
                prop_found = True
                break
        if not prop_found:
            raise ValueError("Input ramdisk does not contain 'prop.default'")

        upsert_reg_file(entries, "force_debuggable", b"", 0o644)
        # /product/etc/build.prop in the 4.19 ROM sets ro.bpf.kver_override=5.10.239;
        # adb_debug.prop loads after partition build.props, so restoring 6.18.0 fixes
        # libnetd_updatable getsockoptTest() expecting EPERM (<=6.0) instead of EINVAL (6.1+).
        upsert_reg_file(
            entries,
            "adb_debug.prop",
            (
                "ro.adb.secure=0\n"
                "ro.debuggable=1\n"
                "ro.force.debuggable=1\n"
                "ro.secure=0\n"
                "ro.bpf.kver_override=6.18.0\n"
            ).encode("utf-8"),
            0o644,
        )

    if args.adb_key is not None:
        raw_key = args.adb_key.read_bytes().strip()
        if not raw_key:
            raise ValueError(f"Empty --adb-key file: {args.adb_key}")
        upsert_reg_file(entries, "pl2_adbkey.pub", raw_key + b"\n", 0o644)

    out_bytes = build_newc_cpio(entries)
    # Round-trip self-check
    verify_entries = parse_newc_cpio(out_bytes)
    init_entry = next(e for e in verify_entries if e["name"] == "init")
    if (init_entry["mode"] & S_IFMT) != S_IFREG or init_entry["data"] != init_bytes:
        raise AssertionError("Round-trip verification failed for /init")

    args.output.write_bytes(out_bytes)
    print(
        f"Patched ramdisk: {len(verify_entries)} entries, "
        f"/init={len(init_bytes)} bytes, total={len(out_bytes)} bytes"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
