#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Offline repacker for DJI Pigeon (`ZV900` Goggles 2) `IM*H` v2 containers.

Rebuilds a valid `IM*H` v2 container (`plain_cksum`, `encr_cksum`,
`payload_digest`, continuous AES-128-CTR stream) from an existing stock Pigeon
container (e.g. `normal.img`) with optional chunk replacements or a lossless
in-stream `newc` cpio patch of `LRFS` (preserving every other file's exact
permissions, uid/gid, symlinks, and device nodes).

Strictly offline: never opens USB, never talks to a device, never embeds any
vendor key.  Intended only for volatile DDR/RAM-only bringup on personally
owned hardware (see `findings/sdr/pigeon-zv900-architecture.md`).
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import os
import struct
import sys
from pathlib import Path

# Allow running both as `python3 tools/pigeon/pigeon_repack.py` and as a module.
_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import pigeon_unpack as pu

CPIO_NEWC_MAGIC = b"070701"
CPIO_CRC_MAGIC = b"070702"
CPIO_HDR_LEN = 110


def _fast_sum32(data: bytes) -> int:
    """Fast little-endian 32-bit word sum (zero-padded), matching IM*H sum32."""
    rem = len(data) & 3
    if rem:
        data = data + b"\x00" * (4 - rem)
    mv = memoryview(data).cast("I")
    return sum(mv) & 0xFFFFFFFF


def _pad4(n: int) -> int:
    return (4 - (n & 3)) & 3


def patch_newc_cpio(cpio_blob: bytes, replacements: dict[str, bytes]) -> tuple[bytes, list[str]]:
    """Patch selected regular files inside a `070701`/`070702` newc cpio archive.

    Every untouched entry is copied byte-for-byte, preserving uid/gid, mode,
    timestamps, symlinks, and `/dev/*` device nodes without requiring root.
    """
    out = bytearray()
    pos = 0
    total = len(cpio_blob)
    patched: list[str] = []

    while pos + CPIO_HDR_LEN <= total:
        hdr = cpio_blob[pos : pos + CPIO_HDR_LEN]
        magic = hdr[:6]
        if magic not in (CPIO_NEWC_MAGIC, CPIO_CRC_MAGIC):
            raise ValueError(f"cpio: bad magic {magic!r} at offset {pos:#x}")

        filesize = int(hdr[54:62], 16)
        namesize = int(hdr[94:102], 16)
        name_start = pos + CPIO_HDR_LEN
        name_end = name_start + namesize
        if name_end > total:
            raise ValueError(f"cpio: truncated filename at offset {pos:#x}")
        name_raw = cpio_blob[name_start:name_end]
        name = name_raw.rstrip(b"\x00").decode("utf-8", "replace")
        # Normalize leading "./" for matching while keeping original header bytes.
        norm_name = name[2:] if name.startswith("./") else name

        name_pad = _pad4(CPIO_HDR_LEN + namesize)
        data_start = name_end + name_pad
        data_end = data_start + filesize
        if data_end > total:
            raise ValueError(f"cpio: truncated file data for {name!r} at offset {pos:#x}")
        data_pad = _pad4(filesize)
        next_pos = data_end + data_pad

        if name == "TRAILER!!!":
            # Copy TRAILER and any trailing zero padding verbatim.
            out.extend(cpio_blob[pos:])
            return bytes(out), patched

        if norm_name in replacements:
            new_data = replacements[norm_name]
            new_hdr = bytearray(hdr)
            new_hdr[54:62] = f"{len(new_data):08X}".encode("ascii")
            # If CRC format, update c_check (sum of bytes); otherwise keep 0.
            if magic == CPIO_CRC_MAGIC:
                new_hdr[102:110] = f"{sum(new_data) & 0xFFFFFFFF:08X}".encode("ascii")
            out.extend(new_hdr)
            out.extend(name_raw)
            out.extend(b"\x00" * name_pad)
            out.extend(new_data)
            out.extend(b"\x00" * _pad4(len(new_data)))
            patched.append(norm_name)
        else:
            out.extend(cpio_blob[pos:next_pos])

        pos = next_pos

    raise ValueError("cpio: missing TRAILER!!! record")


def patch_setup_usb_for_adb(script_bytes: bytes) -> bytes:
    """Force the ADB-enabled branch in Pigeon's `system/bin/setup_usb.sh`."""
    text = script_bytes.decode("utf-8")
    needle = "if [ $mpstate -eq 0 ] && ([ $sec_state -eq 0 ] || [ $sec_exist -ne 0 ]); then"
    if needle not in text:
        raise ValueError("setup_usb.sh: expected production ADB gate line not found")
    # Preserve CRLF/LF line endings cleanly; force the else branch (with adb).
    patched = text.replace(needle, "if false; then # OpenDJI volatile ADB enable", 1)
    return patched.encode("utf-8")


def repack_container(
    container: pu.Container,
    tbie_key: bytes,
    chunk_overrides: dict[str, bytes] | None = None,
    zero_signature: bool = True,
    clear_auth_alg: bool = False,
    plaintext: bool = False,
) -> bytes:
    """Rebuild an `IM*H` v2 container from *container* with optional chunk overrides."""
    if container.header_version != 2:
        raise ValueError(f"unsupported header_version={container.header_version} (expected 2)")
    if container.base_offset != 0:
        raise ValueError("repack_container does not support 0x400-prefixed bootarea containers")

    plain = pu.decrypt_container(container, tbie_key, verify=True)
    overrides = chunk_overrides or {}
    for cid in overrides:
        if cid not in plain:
            raise ValueError(f"unknown chunk id {cid!r}; available: {list(plain)}")

    # Build contiguous padded plaintext stream and updated chunk table.
    plain_stream = bytearray()
    new_chunks: list[pu.Chunk] = []
    plain_cksum = 0

    for c in container.chunks:
        if c.size == 0:
            new_chunks.append(
                pu.Chunk(
                    id=c.id,
                    offset=len(plain_stream),
                    size=0,
                    attrib=c.attrib,
                    address=c.address,
                    reserved=c.reserved,
                )
            )
            continue
        blob = overrides.get(c.id, plain[c.id])
        plain_cksum = (plain_cksum + _fast_sum32(blob)) & 0xFFFFFFFF
        off = len(plain_stream)
        plain_stream.extend(blob)
        pad = (pu.CHUNK_PAD - (len(blob) % pu.CHUNK_PAD)) % pu.CHUNK_PAD
        if pad:
            plain_stream.extend(b"\x00" * pad)
        new_chunks.append(
            pu.Chunk(
                id=c.id,
                offset=off,
                size=len(blob),
                attrib=c.attrib,
                address=c.address,
                reserved=c.reserved,
            )
        )

    if plaintext:
        enc_payload = bytes(plain_stream)
    else:
        content_key = pu.derive_content_key(container, tbie_key)
        enc_payload = pu._aes_ctr_decrypt(content_key, bytes(plain_stream))
    payload_digest = hashlib.sha256(enc_payload).digest()

    header_size = container.header_size
    sig_size = container.signature_size
    payload_size = len(enc_payload)
    total_size = header_size + sig_size + payload_size

    # Start from the original header+chunk_table bytes to preserve reserved fields.
    hdr = bytearray(container.data[:header_size])
    struct.pack_into("<I", hdr, 8, total_size)
    struct.pack_into("<II", hdr, 24, payload_size, total_size)
    if plaintext:
        # Clear both auth_alg (0x24) and enc_alg (0x26) for Pigeon LK mode 0
        # (flags 0x214: bit 0x200 allow-plaintext, no RSA, checksum-only).
        struct.pack_into("<I", hdr, 36, 0)
    elif clear_auth_alg:
        struct.pack_into("<H", hdr, 38, 0)
    struct.pack_into("<I", hdr, 108, 0)  # encr_cksum = 0 while summing
    struct.pack_into("<I", hdr, 152, plain_cksum)
    hdr[160:192] = payload_digest

    for i, c in enumerate(new_chunks):
        coff = pu.HEADER_SIZE + pu.CHUNK_HEADER_SIZE * i
        cid_bytes = c.id.encode("ascii").ljust(4, b"\x00")[:4]
        struct.pack_into("<4sIIIQ", hdr, coff, cid_bytes, c.offset, c.size, c.attrib, c.address)
        hdr[coff + 24 : coff + 32] = c.reserved[:8].ljust(8, b"\x00")

    # encr_cksum is the two's complement of sum32(hdr_with_zero_cksum) + sum32(enc_payload).
    # Note: dji_imah_fwsig sums only the 192B header + chunk_num*32B chunk headers + payload.
    hdr_sum_len = pu.HEADER_SIZE + pu.CHUNK_HEADER_SIZE * len(new_chunks)
    sum_all = (_fast_sum32(bytes(hdr[:hdr_sum_len])) + _fast_sum32(enc_payload)) & 0xFFFFFFFF
    encr_cksum = (-sum_all) & 0xFFFFFFFF
    struct.pack_into("<I", hdr, 108, encr_cksum)

    if zero_signature:
        sig = b"\x00" * sig_size
    else:
        sig = container.data[header_size : header_size + sig_size]

    return bytes(hdr) + sig + enc_payload


def build_adb_patched_lrfs(lrfs_blob: bytes, extra_files: dict[str, bytes] | None = None) -> bytes:
    """Decompress gzip LRFS, patch `system/bin/setup_usb.sh` to enable ADB, re-gzip."""
    is_gz = lrfs_blob[:2] == b"\x1f\x8b"
    raw_cpio = gzip.decompress(lrfs_blob) if is_gz else lrfs_blob

    # Locate original setup_usb.sh inside the cpio stream.
    orig_script = None
    pos = 0
    total = len(raw_cpio)
    while pos + CPIO_HDR_LEN <= total:
        hdr = raw_cpio[pos : pos + CPIO_HDR_LEN]
        filesize = int(hdr[54:62], 16)
        namesize = int(hdr[94:102], 16)
        name_start = pos + CPIO_HDR_LEN
        name_end = name_start + namesize
        name = raw_cpio[name_start:name_end].rstrip(b"\x00").decode("utf-8", "replace")
        norm = name[2:] if name.startswith("./") else name
        data_start = name_end + _pad4(CPIO_HDR_LEN + namesize)
        data_end = data_start + filesize
        if name == "TRAILER!!!":
            break
        if norm == "system/bin/setup_usb.sh":
            orig_script = raw_cpio[data_start:data_end]
            break
        pos = data_end + _pad4(filesize)

    if orig_script is None:
        raise ValueError("LRFS cpio does not contain system/bin/setup_usb.sh")

    replacements = {"system/bin/setup_usb.sh": patch_setup_usb_for_adb(orig_script)}
    if extra_files:
        replacements.update(extra_files)

    patched_cpio, patched_names = patch_newc_cpio(raw_cpio, replacements)
    if "system/bin/setup_usb.sh" not in patched_names:
        raise RuntimeError("failed to patch system/bin/setup_usb.sh in LRFS")

    return gzip.compress(patched_cpio, compresslevel=9) if is_gz else patched_cpio


def _build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("input", help="stock Pigeon IM*H v2 container (e.g. normal.img)")
    p.add_argument("-o", "--out", required=True, help="output repacked container path")
    p.add_argument("--key-hex", help="16-byte TBIE key as 32 hex chars")
    p.add_argument("--key-file", help="file containing the 16-byte TBIE key (raw or hex)")
    p.add_argument("--ogs-path", help="path to an o-gs/dji-firmware-tools checkout")
    p.add_argument("--key-name", default="TBIE-2020-02", help="key name in o-gs table")
    p.add_argument(
        "--patch-adb",
        action="store_true",
        help="patch system/bin/setup_usb.sh inside LRFS to enable Pigeon ADB",
    )
    p.add_argument(
        "--replace",
        action="append",
        default=[],
        metavar="CHUNK=PATH",
        help="replace a named chunk (e.g. LRFS=/tmp/lrfs.bin)",
    )
    p.add_argument(
        "--keep-sig",
        action="store_true",
        help="keep original RSA signature bytes instead of zeroing (for identity tests)",
    )
    p.add_argument(
        "--unsigned",
        action="store_true",
        help="clear auth_alg upper 16 bits (offset 0x26)",
    )
    p.add_argument(
        "--plaintext",
        action="store_true",
        help="emit unencrypted unsigned IM*H v2 (auth_alg=0, enc_alg=0) for Pigeon LK mode 0",
    )
    return p


def main(argv: list[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    container = pu.parse_container(args.input)
    key = pu._load_key(args)

    overrides: dict[str, bytes] = {}
    for spec in args.replace:
        if "=" not in spec:
            raise SystemExit(f"--replace expects CHUNK=PATH, got {spec!r}")
        cid, cpath = spec.split("=", 1)
        overrides[cid] = Path(cpath).read_bytes()

    if args.patch_adb:
        plain = pu.decrypt_container(container, key, verify=True)
        lrfs_src = overrides.get("LRFS", plain["LRFS"])
        overrides["LRFS"] = build_adb_patched_lrfs(lrfs_src)

    rebuilt = repack_container(
        container,
        key,
        chunk_overrides=overrides,
        zero_signature=not args.keep_sig,
        clear_auth_alg=args.unsigned,
        plaintext=args.plaintext,
    )
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(rebuilt)

    # Round-trip verify with pigeon_unpack (for encrypted outputs).
    check = pu.parse_container(out_path)
    if not args.plaintext:
        pu.decrypt_container(check, key, verify=True)
    print(
        f"wrote {out_path} ({len(rebuilt)} B)  "
        f"plain_cksum={check.plain_cksum:#010x}  encr_cksum={check.encr_cksum:#010x}  "
        f"digest={check.payload_digest.hex()[:16]}..."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
