#!/usr/bin/env python3
"""Patch YYavicWiFi 0.7.3 (macOS 15.8.1) RX data ring size to fix early-boot ENOMEM.

Root cause:
  In YYavicWiFi 0.7.3 (MtkMwx.cpp), mwx_dma_alloc() allocates an RX data ring of
  MWX_RX_RING_COUNT = 1536 slots (plus 256 RX MCU + 16 RX FWDL = 1,805 mbufs) via
  MCLGETL(NULL, M_DONTWAIT, 2048) in a tight loop during early boot. On macOS 15.8.1,
  the early-boot non-blocking mbuf cluster reserve can exhaust around slot ~1364
  ("mwx0: could not fill data, slot 1364 err 12"), aborting mwx_attach() completely.

Fix:
  Verify the exact x86_64 instruction sequence in __Z13mwx_dma_allocP9mwx_softc
  (mov edx, 1536; mov ecx, 0x000d4520) and change 1536 (0x0600) to 512 (0x0200).
  512 slots is 2x a full Wi-Fi 6 HE A-MPDU (256 MPDUs), preserving full throughput
  while cutting early-boot mbuf demand from 1,805 to 781.
  Pair with `ncl=65536` in OpenCore NVRAM boot-args for additional mbuf headroom.
"""

import argparse
import hashlib
import shutil
import sys
from pathlib import Path

EXPECTED_SIZE = 2887344
OFFSET = 0x967B
OLD_SEQ = bytes.fromhex("ba 00 06 00 00 b9 20 45 0d 00")  # mov edx, 1536; mov ecx, 0x000d4520
NEW_SEQ = bytes.fromhex("ba 00 02 00 00 b9 20 45 0d 00")  # mov edx, 512;  mov ecx, 0x000d4520


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="Inspect or patch YYavicWiFi 0.7.3 RX ring count (1536 -> 512).")
    parser.add_argument("binary", type=Path, help="Path to YYavicWiFi.kext/Contents/MacOS/YYavicWiFi")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--inspect", action="store_true", help="Inspect binary without modifying it")
    group.add_argument("--patch", action="store_true", help="Patch binary in place (creates .orig backup)")
    args = parser.parse_args()

    if not args.binary.is_file():
        print(f"ERROR: file not found: {args.binary}", file=sys.stderr)
        return 1

    raw = args.binary.read_bytes()
    print(f"File:   {args.binary}")
    print(f"Size:   {len(raw)} bytes")
    print(f"SHA256: {sha256_bytes(raw)}")

    if len(raw) != EXPECTED_SIZE:
        print(f"ERROR: expected YYavicWiFi 0.7.3 size {EXPECTED_SIZE}, got {len(raw)}. Refusing to patch.", file=sys.stderr)
        return 2

    seq = raw[OFFSET : OFFSET + len(OLD_SEQ)]
    if seq == NEW_SEQ:
        print("Status: ALREADY PATCHED (MWX_RX_RING_COUNT = 512 / 0x0200)")
        return 0
    if seq != OLD_SEQ:
        print(f"ERROR: unexpected bytes at 0x{OFFSET:x}: {seq.hex()} (expected {OLD_SEQ.hex()})", file=sys.stderr)
        return 3

    print("Status: UNPATCHED YYavicWiFi 0.7.3 (MWX_RX_RING_COUNT = 1536 / 0x0600)")
    if args.inspect:
        return 0

    backup = args.binary.with_suffix(".orig")
    if not backup.exists():
        shutil.copy2(args.binary, backup)
        print(f"Backup: {backup}")

    patched = bytearray(raw)
    patched[OFFSET : OFFSET + len(NEW_SEQ)] = NEW_SEQ
    args.binary.write_bytes(bytes(patched))

    verify = args.binary.read_bytes()
    if verify[OFFSET : OFFSET + len(NEW_SEQ)] != NEW_SEQ:
        print("ERROR: post-write verification failed!", file=sys.stderr)
        return 4

    print(f"Patched successfully! New SHA256: {sha256_bytes(verify)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
