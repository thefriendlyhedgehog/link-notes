#!/usr/bin/env python3
"""Convert a linked ELF32 or ELF64 shared object into a Switch NSO0 binary."""

import struct
import sys
from pathlib import Path

from nso import pack_nso


PT_LOAD = 1
PT_NOTE = 4
PF_X = 1
PF_W = 2
PF_R = 4


def parse_elf_loads(blob: bytes):
    if len(blob) < 52 or blob[:4] != b"\x7fELF":
        raise ValueError("Not an ELF file")

    ei_class = blob[4]
    ei_data = blob[5]
    if ei_data != 1:
        raise ValueError("Only little-endian ELF is supported")

    loads = []
    build_id = b"\x00" * 32

    if ei_class == 2:  # ELF64
        e_phoff = struct.unpack_from("<Q", blob, 0x20)[0]
        e_phentsize, e_phnum = struct.unpack_from("<HH", blob, 0x36)
        for i in range(e_phnum):
            off = e_phoff + i * e_phentsize
            p_type, p_flags, p_offset, p_vaddr, _p_paddr, p_filesz, p_memsz, _align = struct.unpack_from(
                "<IIQQQQQQ", blob, off
            )
            if p_type == PT_LOAD:
                loads.append((p_flags, p_offset, p_vaddr, p_filesz, p_memsz))
            elif p_type == PT_NOTE and p_filesz >= 16:
                build_id = _extract_gnu_build_id(blob[p_offset : p_offset + p_filesz]) or build_id
    elif ei_class == 1:  # ELF32
        e_phoff = struct.unpack_from("<I", blob, 0x1C)[0]
        e_phentsize, e_phnum = struct.unpack_from("<HH", blob, 0x2A)
        for i in range(e_phnum):
            off = e_phoff + i * e_phentsize
            p_type, p_offset, p_vaddr, _p_paddr, p_filesz, p_memsz, p_flags, _align = struct.unpack_from(
                "<IIIIIIII", blob, off
            )
            if p_type == PT_LOAD:
                loads.append((p_flags, p_offset, p_vaddr, p_filesz, p_memsz))
            elif p_type == PT_NOTE and p_filesz >= 16:
                build_id = _extract_gnu_build_id(blob[p_offset : p_offset + p_filesz]) or build_id
    else:
        raise ValueError(f"Unsupported ELF class: {ei_class}")

    loads.sort(key=lambda seg: seg[2])
    if len(loads) != 3:
        raise ValueError(f"Expected 3 PT_LOAD segments (text, ro, data), found {len(loads)}")

    return loads, build_id


def _extract_gnu_build_id(note: bytes):
    pos = 0
    while pos + 12 <= len(note):
        namesz, descsz, ntype = struct.unpack_from("<3I", note, pos)
        pos += 12
        name_end = (pos + namesz + 3) & ~3
        desc_end = (name_end + descsz + 3) & ~3
        if desc_end > len(note):
            break
        if note[pos : pos + namesz].rstrip(b"\x00") == b"GNU" and ntype == 3:
            desc = note[name_end : name_end + descsz]
            return (desc + b"\x00" * 32)[:32]
        pos = desc_end
    return None


def main() -> int:
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <in.elf> <out.nso>", file=sys.stderr)
        return 1

    in_path = Path(sys.argv[1])
    out_path = Path(sys.argv[2])
    blob = in_path.read_bytes()

    loads, build_id = parse_elf_loads(blob)
    base_vaddr = loads[0][2]

    text_seg, ro_seg, data_seg = loads
    if not (text_seg[0] & PF_X) or not (ro_seg[0] & PF_R) or not (data_seg[0] & PF_W):
        raise ValueError(
            f"Unexpected PT_LOAD flags: text={hex(text_seg[0])} ro={hex(ro_seg[0])} data={hex(data_seg[0])}"
        )

    text_raw = blob[text_seg[1] : text_seg[1] + text_seg[3]]
    ro_raw = blob[ro_seg[1] : ro_seg[1] + ro_seg[3]]
    data_raw = blob[data_seg[1] : data_seg[1] + data_seg[3]]
    bss_size = data_seg[4] - data_seg[3]

    nso_bytes = pack_nso(
        text_moff=text_seg[2] - base_vaddr,
        text=text_raw,
        ro_moff=ro_seg[2] - base_vaddr,
        ro=ro_raw,
        data_moff=data_seg[2] - base_vaddr,
        data=data_raw,
        bss_size=bss_size,
        build_id=build_id,
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(nso_bytes)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
