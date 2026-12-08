#!/usr/bin/env python3
"""Safely append LC_LOAD_DYLIB to a 64-bit Mach-O binary."""
import shutil
import struct
import subprocess
import sys
from pathlib import Path

MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19
LC_LOAD_DYLIB = 0x0C
LC_CODE_SIGNATURE = 0x1D


def inject_load_dylib(src_path: str, dst_path: str, dylib_install_name: str) -> None:
    src = Path(src_path)
    dst = Path(dst_path)
    shutil.copyfile(src, dst)

    # Remove existing code signature cleanly if present before modifying Mach-O header
    subprocess.run(["codesign", "--remove-signature", str(dst)], check=False,
                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    data = bytearray(dst.read_bytes())
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = struct.unpack_from(
        "<IIIIIIII", data, 0
    )
    if magic != MH_MAGIC_64:
        raise RuntimeError(f"Unsupported Mach-O magic: 0x{magic:x}")

    hdr_size = 32
    off = hdr_size
    min_sect_offset = len(data)
    already_present = False

    for _ in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == LC_CODE_SIGNATURE:
            raise RuntimeError("LC_CODE_SIGNATURE still present after --remove-signature")
        if cmd == LC_SEGMENT_64:
            segname, vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, sflags = (
                struct.unpack_from("<16sQQQQIIII", data, off + 8)
            )
            so = off + 72
            for _ in range(nsects):
                sectname, sseg, saddr, ssize, soff = struct.unpack_from("<16s16sQQI", data, so)
                if soff != 0 and soff < min_sect_offset:
                    min_sect_offset = soff
                so += 80
        elif cmd == LC_LOAD_DYLIB:
            name_off = struct.unpack_from("<I", data, off + 8)[0]
            raw_name = data[off + name_off : off + cmdsize].split(b"\x00", 1)[0].decode("utf-8")
            if raw_name == dylib_install_name:
                already_present = True
        off += cmdsize

    if already_present:
        print(f"Already contains {dylib_install_name}")
        return

    name_bytes = dylib_install_name.encode("utf-8") + b"\x00"
    # dylib_command header is 24 bytes; pad total cmdsize to 8-byte alignment
    cmdsize = (24 + len(name_bytes) + 7) & ~7
    new_end = hdr_size + sizeofcmds + cmdsize
    if new_end > min_sect_offset:
        raise RuntimeError(
            f"Not enough Mach-O header padding: need {new_end}, first section at {min_sect_offset}"
        )

    existing_pad = data[hdr_size + sizeofcmds : new_end]
    if any(b != 0 for b in existing_pad):
        raise RuntimeError("Header padding bytes are non-zero; refusing to overwrite")

    cmd_blob = struct.pack("<IIIIII", LC_LOAD_DYLIB, cmdsize, 24, 2, 0x10000, 0x10000)
    cmd_blob += name_bytes.ljust(cmdsize - 24, b"\x00")
    data[hdr_size + sizeofcmds : hdr_size + sizeofcmds + cmdsize] = cmd_blob
    struct.pack_into("<II", data, 16, ncmds + 1, sizeofcmds + cmdsize)

    dst.write_bytes(data)
    print(f"Injected {dylib_install_name} into {dst} (cmdsize={cmdsize}, free_after={min_sect_offset - new_end})")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <src> <dst> <install_name>", file=sys.stderr)
        sys.exit(2)
    inject_load_dylib(sys.argv[1], sys.argv[2], sys.argv[3])
