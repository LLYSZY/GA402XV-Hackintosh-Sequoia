#!/usr/bin/env python3
"""Patch YYavicWiFi 0.7.3 (macOS 15.8.1) to permanently fix early-boot ENOMEM.

Root causes:
  1. In YYavicWiFi 0.7.3 (MtkMwx.cpp), mwx_dma_alloc() allocates an RX data ring of
     MWX_RX_RING_COUNT = 1536 slots (plus 256 RX MCU + 16 RX FWDL = 1,805 mbufs) in
     a tight loop during early boot.
  2. In mwx_buf_fill() (offset 0xA82C), mbuf_allocpacket() is called with MBUF_DONTWAIT (1).
     During early cold boot before XNU's mbuf_worker expands the 2 KB cluster pool,
     available clusters can be as low as ~171, causing `mwx0: could not fill data,
     slot 171 err 12` (ENOMEM) whenever kext load timing shifts.

Fixes:
  1. Offset 0x967B (__Z13mwx_dma_allocP9mwx_softc):
     Change MWX_RX_RING_COUNT from 1536 (0x0600) to 512 (0x0200).
     512 slots is 2x a full Wi-Fi 6 HE A-MPDU (256 MPDUs), preserving full throughput
     while reducing early-boot mbuf demand from 1,805 to 781.
  2. Offset 0xA82C (mwx_buf_fill):
     Change `mov esi, 1` (MBUF_DONTWAIT) to `mov esi, 0` (MBUF_WAITOK).
     All callers (mwx_dma_alloc, mwx_dma_rx_done, mwx_dma_reset, mwx_rx_refill_check)
     run on the sleepable IOWorkLoop without holding any IOSimpleLock, so XNU can
     safely wait for mbuf_worker to expand the cluster pool instead of aborting attach.

Pair with `ncl=65536` in OpenCore NVRAM boot-args for additional mbuf headroom.
"""

import argparse
import hashlib
import shutil
import sys
from pathlib import Path

EXPECTED_SIZE = 2887344

PATCHES = [
    (
        "rx_ring_512",
        0x967B,
        bytes.fromhex("ba 00 06 00 00 b9 20 45 0d 00"),  # mov edx, 1536; mov ecx, 0x000d4520
        bytes.fromhex("ba 00 02 00 00 b9 20 45 0d 00"),  # mov edx, 512;  mov ecx, 0x000d4520
        "MWX_RX_RING_COUNT 1536 -> 512",
    ),
    (
        "mbuf_waitok",
        0xA82C,
        bytes.fromhex("be 01 00 00 00 ba 00 08 00 00"),  # mov esi, 1 (MBUF_DONTWAIT); mov edx, 2048
        bytes.fromhex("be 00 00 00 00 ba 00 08 00 00"),  # mov esi, 0 (MBUF_WAITOK);   mov edx, 2048
        "mwx_buf_fill MBUF_DONTWAIT -> MBUF_WAITOK",
    ),
]


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Inspect or patch YYavicWiFi 0.7.3 (RX ring 1536->512 + MBUF_WAITOK)."
    )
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
        print(
            f"ERROR: expected YYavicWiFi 0.7.3 size {EXPECTED_SIZE}, got {len(raw)}. Refusing to patch.",
            file=sys.stderr,
        )
        return 2

    pending = []
    for name, offset, old_seq, new_seq, desc in PATCHES:
        seq = raw[offset : offset + len(old_seq)]
        if seq == new_seq:
            print(f"  [{name}] ALREADY PATCHED ({desc})")
        elif seq == old_seq:
            print(f"  [{name}] UNPATCHED ({desc})")
            pending.append((name, offset, old_seq, new_seq, desc))
        else:
            print(
                f"ERROR: [{name}] unexpected bytes at 0x{offset:x}: {seq.hex()} "
                f"(expected {old_seq.hex()} or {new_seq.hex()})",
                file=sys.stderr,
            )
            return 3

    if not pending:
        print("Status: FULLY PATCHED")
        return 0

    if args.inspect:
        return 0

    backup = args.binary.with_suffix(".orig")
    if not backup.exists():
        shutil.copy2(args.binary, backup)
        print(f"Backup: {backup}")

    patched = bytearray(raw)
    for _, offset, _, new_seq, _ in pending:
        patched[offset : offset + len(new_seq)] = new_seq
    args.binary.write_bytes(bytes(patched))

    verify = args.binary.read_bytes()
    for name, offset, _, new_seq, _ in PATCHES:
        if verify[offset : offset + len(new_seq)] != new_seq:
            print(f"ERROR: [{name}] post-write verification failed!", file=sys.stderr)
            return 4

    print(f"Patched successfully! New SHA256: {sha256_bytes(verify)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
