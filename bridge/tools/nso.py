"""Shared NSO0 pack/unpack helpers."""

from dataclasses import dataclass
import hashlib
import struct
import lz4.block


NSO_MAGIC = b"NSO0"


@dataclass
class NsoImage:
    flags: int
    mod_name_off: int
    mod_name_size: int
    text_moff: int
    ro_moff: int
    data_moff: int
    bss_size: int
    build_id: bytes
    text: bytes
    ro: bytes
    data: bytes


def unpack_nso(blob: bytes) -> NsoImage:
    if len(blob) < 0x100 or blob[:4] != NSO_MAGIC:
        raise ValueError("Not a valid NSO0 file")

    flags = struct.unpack_from("<I", blob, 0x0C)[0]
    text_foff, text_moff, text_dsize, mod_name_off = struct.unpack_from("<4I", blob, 0x10)
    ro_foff, ro_moff, ro_dsize, mod_name_size = struct.unpack_from("<4I", blob, 0x20)
    data_foff, data_moff, data_dsize, bss_size = struct.unpack_from("<4I", blob, 0x30)
    build_id = bytes(blob[0x40:0x60])
    text_fsize, ro_fsize, data_fsize = struct.unpack_from("<3I", blob, 0x60)

    specs = (
        (0, text_foff, text_dsize, text_fsize, 0xA0),
        (1, ro_foff, ro_dsize, ro_fsize, 0xC0),
        (2, data_foff, data_dsize, data_fsize, 0xE0),
    )
    segments = []
    for idx, foff, dsize, fsize, hash_off in specs:
        chunk = blob[foff : foff + fsize]
        if flags & (1 << idx):
            raw = lz4.block.decompress(chunk, uncompressed_size=dsize)
        else:
            raw = bytes(chunk)
        if len(raw) != dsize:
            raise ValueError(f"Segment {idx} size mismatch: {len(raw)} != {dsize}")
        if flags & (1 << (idx + 3)):
            expected = blob[hash_off : hash_off + 32]
            actual = hashlib.sha256(raw).digest()
            if actual != expected:
                raise ValueError(f"Segment {idx} SHA-256 mismatch")
        segments.append(raw)

    return NsoImage(
        flags=flags,
        mod_name_off=mod_name_off,
        mod_name_size=mod_name_size,
        text_moff=text_moff,
        ro_moff=ro_moff,
        data_moff=data_moff,
        bss_size=bss_size,
        build_id=build_id,
        text=segments[0],
        ro=segments[1],
        data=segments[2],
    )


def pack_nso(
    text_moff: int,
    text: bytes,
    ro_moff: int,
    ro: bytes,
    data_moff: int,
    data: bytes,
    bss_size: int,
    build_id: bytes = b"\x00" * 32,
    mod_name_off: int = 1,
    mod_name_size: int = 0,
) -> bytes:
    if len(build_id) != 32:
        raise ValueError("build_id must be exactly 32 bytes")

    hdr = bytearray(0x100)
    hdr[0:4] = NSO_MAGIC
    struct.pack_into("<I", hdr, 0x0C, 0x3F)  # compressed + hash-checked for all 3 segments
    hdr[0x40:0x60] = build_id

    moffs = (text_moff, ro_moff, data_moff)
    raws = (bytes(text), bytes(ro), bytes(data))
    extras = (mod_name_off, mod_name_size, bss_size)

    payload = bytearray()
    cur = 0x100
    for idx in range(3):
        raw = raws[idx]
        comp = lz4.block.compress(raw, store_size=False)
        struct.pack_into("<4I", hdr, 0x10 + idx * 0x10, cur, moffs[idx], len(raw), extras[idx])
        struct.pack_into("<I", hdr, 0x60 + idx * 4, len(comp))
        hdr[0xA0 + idx * 0x20 : 0xC0 + idx * 0x20] = hashlib.sha256(raw).digest()
        payload.extend(comp)
        cur += len(comp)

    return bytes(hdr) + bytes(payload)
