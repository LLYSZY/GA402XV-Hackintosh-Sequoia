#!/usr/bin/env python3
"""
Parses and validates OEM Cirrus Logic CS35L41 Rev B2 firmware (.wmfw) and
GA402XV (SUBSYS 1043:1463) tuning coefficients (.bin) from the Windows DriverStore,
then generates CS35L41FirmwareData.hpp for GA402XVCS35L41.kext.
"""

import os
import struct
import sys

DRV_BASE = (
    "/Volumes/系统/Windows/System32/DriverStore/FileRepository/"
    "csaudioext.inf_amd64_4723ed8a8bc56907"
)
WMFW_PATH = os.path.join(
    DRV_BASE,
    "Playback_6.61.1/Firmware/CS35L41/RevB2/halo_cspl_RAM_revB2_29.63.1.wmfw",
)
BIN_DIR = os.path.join(DRV_BASE, "tunings/ASUS_GA402_10431463_221021")
TUNINGS = [
    ("V0_A0", "10431463_221021_V0_A0.bin"),
    ("V0_A1", "10431463_221021_V0_A1.bin"),
    ("V1_A0", "10431463_221021_V1_A0.bin"),
    ("V1_A1", "10431463_221021_V1_A1.bin"),
]
OUT_HDR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "CS35L41FirmwareData.hpp")


def parse_len_str(buf: bytes, pos: int, width: int):
    if pos + 4 > len(buf):
        raise ValueError("Truncated WMFW string")
    slen = buf[pos] if width == 1 else struct.unpack_from("<H", buf, pos)[0]
    total = (slen + width + 3) & ~0x3
    if pos + total > len(buf):
        raise ValueError("WMFW string overflows payload")
    s = buf[pos + width : pos + width + slen].decode("ascii", "ignore")
    return s, pos + total


def parse_wmfw_algo_ctls(payload: bytes):
    """Parse WMFW_ALGORITHM_DATA (0xF2) v3 block matching cs_dsp.c exactly."""
    alg_id = struct.unpack_from("<I", payload, 0)[0]
    pos = 4
    name, pos = parse_len_str(payload, pos, 1)
    _, pos = parse_len_str(payload, pos, 2)
    ncoeff = struct.unpack_from("<I", payload, pos)[0]
    pos += 4
    ctls = []
    for _ in range(ncoeff):
        off, ctype, size = struct.unpack_from("<HHI", payload, pos)
        blk_end = pos + 8 + size
        p = pos + 8
        cname, p = parse_len_str(payload, p, 1)
        _, p = parse_len_str(payload, p, 1)
        _, p = parse_len_str(payload, p, 2)
        ctl_type, flags, clen = struct.unpack_from("<HHI", payload, p)
        ctls.append((cname, ctype, off, clen))
        pos = blk_end
    return alg_id, name, ctls


def validate_wmfw(data: bytes):
    magic, hdr_len, rev_ver, core_id, core_rev = struct.unpack_from("<4sIIBB", data, 0)
    if magic != b"WMFW":
        raise ValueError(f"Bad WMFW magic {magic!r}")
    pos = hdr_len
    blocks = []
    halo_state_info = None
    while pos + 8 <= len(data):
        ot, blen = struct.unpack_from("<II", data, pos)
        btype = (ot >> 24) & 0xFF
        boff = ot & 0xFFFFFF
        payload = data[pos + 8 : pos + 8 + blen]
        if len(payload) != blen:
            raise ValueError("Truncated WMFW block")
        blocks.append((btype, boff, blen))
        if btype in (0x10, 0x11, 0x12) and (blen % 4 != 0):
            raise ValueError(f"Block type 0x{btype:02x} len {blen} not 4-byte aligned")
        if btype == 0xF2:
            alg_id, name, ctls = parse_wmfw_algo_ctls(payload)
            print(f"  WMFW algo 0x{alg_id:08x} {name}: {len(ctls)} ctls")
            for cname, ctype, coff, clen in ctls:
                if cname in ("HALO_STATE", "CAL_R", "CAL_STATUS", "CSPL_ENABLE"):
                    print(f"    ctl {cname}: region_type={ctype} word_off=0x{coff:x} bytes={clen}")
                    if cname == "HALO_STATE":
                        halo_state_info = (alg_id, ctype, coff, clen)
        pos += 8 + blen
    if pos != len(data):
        raise ValueError(f"WMFW parse mismatch {pos} != {len(data)}")
    return blocks, halo_state_info


def validate_wmdr(path: str):
    data = open(path, "rb").read()
    magic, hdr_len = struct.unpack_from("<4sI", data, 0)
    if magic != b"WMDR":
        raise ValueError(f"Bad WMDR magic {magic!r}")
    pos = hdr_len
    items = []
    while pos + 20 <= len(data):
        off, btype, alg_id, ver, sr, clen = struct.unpack_from("<HHIIII", data, pos)
        payload = data[pos + 20 : pos + 20 + clen]
        if len(payload) != clen:
            raise ValueError(f"Truncated WMDR item in {path}")
        if btype in (0x0010, 0x0011, 0x0012, 0x0005, 0x0006) and (clen % 4 != 0):
            raise ValueError(f"WMDR data len {clen} not 4-byte aligned in {path}")
        items.append((btype, off, alg_id, ver, clen))
        pos += 20 + ((clen + 3) & ~3)
    if pos != len(data):
        raise ValueError(f"WMDR parse mismatch {pos} != {len(data)} in {path}")
    return data, items


def format_c_array(name: str, data: bytes) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        lines.append("    " + ", ".join(f"0x{x:02x}" for x in chunk) + ",")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def main():
    wmfw_bytes = open(WMFW_PATH, "rb").read()
    print(f"Parsing WMFW: {WMFW_PATH} ({len(wmfw_bytes)} bytes)")
    blocks, halo_state = validate_wmfw(wmfw_bytes)
    print(f"  Validated {len(blocks)} blocks; HALO_STATE={halo_state}")

    tunings = {}
    for label, fn in TUNINGS:
        p = os.path.join(BIN_DIR, fn)
        b, items = validate_wmdr(p)
        tunings[label] = b
        print(f"Validated WMDR {label}: {fn} ({len(b)} bytes, {len(items)} items)")

    with open(OUT_HDR, "w") as out:
        out.write("#ifndef CS35L41_FIRMWARE_DATA_HPP\n")
        out.write("#define CS35L41_FIRMWARE_DATA_HPP\n\n")
        out.write("#include <stdint.h>\n\n")
        if halo_state:
            out.write(f"#define CS35L41_HALO_STATE_ALG_ID   0x{halo_state[0]:08x}U\n")
            out.write(f"#define CS35L41_HALO_STATE_MEM_TYPE {halo_state[1]}U\n")
            out.write(f"#define CS35L41_HALO_STATE_WORD_OFF 0x{halo_state[2]:x}U\n\n")
        out.write(format_c_array("kCS35L41WmfwData", wmfw_bytes))
        for label, _ in TUNINGS:
            out.write(format_c_array(f"kCS35L41Tuning{label}", tunings[label]))
        out.write("#endif // CS35L41_FIRMWARE_DATA_HPP\n")
    print(f"Wrote {OUT_HDR} ({os.path.getsize(OUT_HDR)} bytes)")


if __name__ == "__main__":
    main()
