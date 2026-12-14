#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Offline reader for DJI Pigeon (`ZV900` Goggles 2) `IM*H` v2 containers.

The Pigeon radio die ships four containers under ``/vendor/modem_firmware/pigeon``:

    normal.img   TZOS + KERN + LRFS + LDTB   (the Pigeon Linux OS)
    cp.img       RTOS + M0IM + X164/X450/X451 + SHRI/PHYS/RFNV (the SDR cores)
    info.img     SHRI (shared boot info)
    bootarea.img the Pigeon LK: 0x400 head + IM*H, auto-detected and parsed

The container format is the public DJI `IM*H` v2 layout used by
``o-gs/dji-firmware-tools``.  Payloads are AES-128-CTR with a zero nonce and a
single continuous counter across all chunks; each chunk is padded to 32 bytes.
The content key is AES-128-ECB-unwrapped from the per-image ``scram_key`` with
a published DJI "TBIE" key.  The public o-gs key named ``TBIE-2020-02`` opens
the ZV900 Pigeon set; this tool deliberately does **not** embed the key.

Usage::

    # list the chunk map only (no key required)
    python3 tools/pigeon/pigeon_unpack.py list normal.img

    # decrypt, verify plain_cksum, and write the chunks
    python3 tools/pigeon/pigeon_unpack.py extract normal.img --key-hex <32 hex chars> --out dec/

    # or let the tool read the key from the o-gs key table
    python3 tools/pigeon/pigeon_unpack.py extract normal.img --ogs-path <ogs> --key-name TBIE-2020-02 --out dec/

The tool only reads files.  It never writes to a device and never modifies the
input container.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Iterable

MAGIC = b"IM*H"
HEADER_SIZE = 192
CHUNK_HEADER_SIZE = 32
CHUNK_PAD = 32


def _aes_ctr_decrypt(key: bytes, data: bytes) -> bytes:
    """AES-128-CTR, zero nonce, big-endian counter starting at 0."""
    if len(key) != 16:
        raise ValueError(f"content key must be 16 bytes, got {len(key)}")
    try:
        from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

        cipher = Cipher(algorithms.AES(key), modes.CTR(b"\x00" * 16))
        dec = cipher.decryptor()
        return dec.update(data) + dec.finalize()
    except ImportError:
        try:
            from Crypto.Cipher import AES
            from Crypto.Util import Counter

            ctr = Counter.new(128, initial_value=0)
            return AES.new(key, AES.MODE_CTR, counter=ctr).decrypt(data)
        except ImportError as exc:  # pragma: no cover - environment dependent
            raise RuntimeError(
                "AES backend missing: install `cryptography` or `pycryptodome`"
            ) from exc


def _aes_ecb_decrypt(key: bytes, data: bytes) -> bytes:
    if len(key) != 16:
        raise ValueError(f"TBIE key must be 16 bytes, got {len(key)}")
    try:
        from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

        cipher = Cipher(algorithms.AES(key), modes.ECB())
        dec = cipher.decryptor()
        return dec.update(data) + dec.finalize()
    except ImportError:
        try:
            from Crypto.Cipher import AES

            return AES.new(key, AES.MODE_ECB).decrypt(data)
        except ImportError as exc:  # pragma: no cover - environment dependent
            raise RuntimeError(
                "AES backend missing: install `cryptography` or `pycryptodome`"
            ) from exc


def _sum32(data: bytes) -> int:
    """Little-endian 32-bit word sum, zero-padded, as used by `plain_cksum`."""
    total = 0
    for i in range(0, len(data), 4):
        total = (total + int.from_bytes(data[i : i + 4].ljust(4, b"\0"), "little")) & 0xFFFFFFFF
    return total


def _decode_fourcc(raw: bytes) -> str:
    return raw.split(b"\0", 1)[0].decode("ascii", "replace")


@dataclass
class Chunk:
    id: str
    offset: int
    size: int
    attrib: int
    address: int
    reserved: bytes = b""

    @property
    def encrypted(self) -> bool:
        return not (self.attrib & 0x01)

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "offset": self.offset,
            "size": self.size,
            "attrib": self.attrib,
            "address": self.address,
            "encrypted": self.encrypted,
        }


@dataclass
class Container:
    path: Path
    data: bytes
    header_version: int
    size: int
    header_size: int
    signature_size: int
    payload_size: int
    target_size: int
    os: int
    arch: int
    compression: int
    anti_version: int
    auth_alg: int
    auth_key: str
    enc_key: str
    scram_key: bytes
    name: str
    type: str
    version: int
    date: int
    encr_cksum: int
    userdata: bytes
    entry: bytes
    plain_cksum: int
    chunk_num: int
    payload_digest: bytes
    chunks: list[Chunk] = field(default_factory=list)
    base_offset: int = 0

    @property
    def payload_offset(self) -> int:
        return self.header_size + self.signature_size

    @property
    def payload(self) -> bytes:
        return self.data[self.payload_offset : self.payload_offset + self.payload_size]

    def to_dict(self) -> dict:
        return {
            "path": str(self.path),
            "base_offset": self.base_offset,
            "header_version": self.header_version,
            "size": self.size,
            "header_size": self.header_size,
            "signature_size": self.signature_size,
            "payload_size": self.payload_size,
            "target_size": self.target_size,
            "os": self.os,
            "arch": self.arch,
            "compression": self.compression,
            "anti_version": self.anti_version,
            "auth_alg": self.auth_alg,
            "auth_key": self.auth_key,
            "enc_key": self.enc_key,
            "scram_key": self.scram_key.hex(),
            "name": self.name,
            "type": self.type,
            "version": self.version,
            "date": self.date,
            "encr_cksum": self.encr_cksum,
            "entry": self.entry.hex(),
            "plain_cksum": self.plain_cksum,
            "chunk_num": self.chunk_num,
            "payload_digest": self.payload_digest.hex(),
            "chunks": [c.to_dict() for c in self.chunks],
        }


def parse_container(path: os.PathLike | str) -> Container:
    p = Path(path)
    data = p.read_bytes()
    base = 0
    if len(data) >= 0x404 and data[:4] != MAGIC and data[0x400:0x404] == MAGIC:
        # Pigeon bootarea.img: 0x400 head blob followed by the IM*H container.
        base = 0x400
        data = data[base:]
    if len(data) < HEADER_SIZE or data[:4] != MAGIC:
        raise ValueError(f"{p}: not an IM*H container")
    (header_version, size, _reserved) = struct.unpack_from("<III", data, 4)
    (header_size, signature_size, payload_size, target_size) = struct.unpack_from("<IIII", data, 16)
    os_, arch, compression, anti_version = struct.unpack_from("<BBBB", data, 32)
    (auth_alg,) = struct.unpack_from("<I", data, 36)
    auth_key = _decode_fourcc(data[40:44])
    enc_key = _decode_fourcc(data[44:48])
    scram_key = data[48:64]
    name = data[64:96].split(b"\0", 1)[0].decode("ascii", "replace")
    type_ = data[96:100].split(b"\0", 1)[0].decode("ascii", "replace")
    (version, date, encr_cksum) = struct.unpack_from("<III", data, 100)
    userdata = data[128:144]
    entry = data[144:152]
    (plain_cksum, chunk_num) = struct.unpack_from("<II", data, 152)
    payload_digest = data[160:192]

    if header_size < HEADER_SIZE or header_size + signature_size + payload_size > len(data):
        raise ValueError(f"{p}: implausible header/payload sizes")

    chunks: list[Chunk] = []
    for i in range(chunk_num):
        off = HEADER_SIZE + CHUNK_HEADER_SIZE * i
        if off + CHUNK_HEADER_SIZE > header_size:
            raise ValueError(f"{p}: chunk table overruns header")
        cid, coff, csize, cattr, caddr = struct.unpack_from("<4sIIIQ", data, off)
        reserved = data[off + 24 : off + 32]
        chunks.append(
            Chunk(
                id=_decode_fourcc(cid),
                offset=coff,
                size=csize,
                attrib=cattr,
                address=caddr,
                reserved=reserved,
            )
        )

    return Container(
        path=p,
        data=data,
        header_version=header_version,
        size=size,
        header_size=header_size,
        signature_size=signature_size,
        payload_size=payload_size,
        target_size=target_size,
        os=os_,
        arch=arch,
        compression=compression,
        anti_version=anti_version,
        auth_alg=auth_alg,
        auth_key=auth_key,
        enc_key=enc_key,
        scram_key=scram_key,
        name=name,
        type=type_,
        version=version,
        date=date,
        encr_cksum=encr_cksum,
        userdata=userdata,
        entry=entry,
        plain_cksum=plain_cksum,
        chunk_num=chunk_num,
        payload_digest=payload_digest,
        chunks=chunks,
        base_offset=base,
    )


def derive_content_key(container: Container, tbie_key: bytes) -> bytes:
    """AES-ECB-decrypt the per-image scram key with the published TBIE key."""
    return _aes_ecb_decrypt(tbie_key, container.scram_key)


def decrypt_container(container: Container, tbie_key: bytes, verify: bool = True) -> dict[str, bytes]:
    """Decrypt every chunk, honouring the single continuous v2 CTR stream.

    The stream advances over the chunk data *and* the 32-byte padding after each
    chunk, so a per-chunk reset produces garbage after the first chunk.  This is
    the detail that makes `normal.img`'s KERN/LRFS/LDTB readable.
    """
    if container.header_version != 2:
        raise ValueError(
            f"{container.path}: header_version={container.header_version}, this reader targets v2"
        )
    content_key = derive_content_key(container, tbie_key)
    payload = container.payload

    # v2 uses one continuous CTR stream across the whole payload.  Decrypt the
    # covered prefix in one call, then slice each chunk out of the plaintext.
    # (A per-chunk reset would corrupt every chunk after the first.)
    end = 0
    cursor = 0
    for chunk in container.chunks:
        if chunk.size == 0:
            continue
        if chunk.offset < cursor:
            raise ValueError(f"{container.path}: chunk {chunk.id} overlaps previous chunk")
        pad = (CHUNK_PAD - chunk.size % CHUNK_PAD) % CHUNK_PAD
        cursor = chunk.offset + chunk.size + pad
        end = max(end, cursor)
    if end > len(payload):
        raise ValueError(
            f"{container.path}: chunk table points past the payload ({end:#x} > {len(payload):#x})"
        )
    plain_stream = _aes_ctr_decrypt(content_key, payload[:end])

    plain: dict[str, bytes] = {}
    for chunk in container.chunks:
        if chunk.size == 0:
            continue
        plain[chunk.id] = plain_stream[chunk.offset : chunk.offset + chunk.size]

    if verify:
        # `plain_cksum` is the sum of each chunk's plaintext with per-chunk
        # zero-padding, not the sum of the concatenated stream (chunk sizes are
        # not all 4-byte aligned).
        calc = sum(_sum32(plain[c.id]) for c in container.chunks if c.size) & 0xFFFFFFFF
        if calc != container.plain_cksum:
            raise ValueError(
                f"{container.path}: plain_cksum mismatch (header {container.plain_cksum:#x}, "
                f"computed {calc:#x}); wrong key or unsupported variant"
            )
    return plain


def extract_cpio(blob: bytes, out_dir: Path) -> int:
    """Extract a newc/cpio archive (the LRFS chunk) into *out_dir*."""
    import subprocess

    out_dir.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        ["cpio", "-idm", "--no-absolute-filenames"],
        input=blob,
        cwd=out_dir,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"cpio failed: {proc.stderr.decode('utf-8', 'replace')}")
    return sum(1 for _ in out_dir.rglob("*") if _.is_file())


def _load_ogs_key(ogs_path: Path, name: str) -> bytes:
    """Read one 16-byte key from the o-gs `keys` dict without importing it.

    Importing `dji_imah_fwsig.py` pulls in pycryptodome; the reader itself only
    needs an AES backend.  The symmetric keys in that table are plain
    ``bytes([0x.., ...])`` literals, so a small AST walk is enough.
    """
    import ast

    src = (ogs_path / "dji_imah_fwsig.py").read_text(encoding="utf-8")
    tree = ast.parse(src)
    for node in tree.body:
        if not isinstance(node, ast.Assign):
            continue
        if not any(isinstance(t, ast.Name) and t.id == "keys" for t in node.targets):
            continue
        if not isinstance(node.value, ast.Dict):
            continue
        for k, v in zip(node.value.keys, node.value.values):
            if not (isinstance(k, ast.Constant) and k.value == name):
                continue
            if isinstance(v, ast.Call) and isinstance(v.func, ast.Name) and v.func.id == "bytes":
                if v.args and isinstance(v.args[0], ast.List):
                    data = bytes(ast.literal_eval(v.args[0]))
                    if len(data) != 16:
                        raise SystemExit(f"{name}: expected 16 bytes, got {len(data)}")
                    return data
            if isinstance(v, ast.Call) and isinstance(v.func, ast.Attribute) and v.func.attr == "fromhex":
                if v.args and isinstance(v.args[0], ast.Constant) and isinstance(v.args[0].value, str):
                    data = bytes.fromhex(v.args[0].value)
                    if len(data) != 16:
                        raise SystemExit(f"{name}: expected 16 bytes, got {len(data)}")
                    return data
            raise SystemExit(f"{name}: unsupported key literal in {ogs_path}/dji_imah_fwsig.py")
    raise SystemExit(f"{name}: key not found in {ogs_path}/dji_imah_fwsig.py")


def _load_key(args: argparse.Namespace) -> bytes:
    raw = args.key_hex or os.environ.get("PIGEON_TBIE_KEY")
    if raw:
        raw = raw.strip().replace(" ", "").replace(":", "")
        if raw.startswith("0x"):
            raw = raw[2:]
        if len(raw) != 32:
            raise SystemExit("--key-hex must be 32 hex characters (16 bytes)")
        return bytes.fromhex(raw)
    if args.key_file:
        data = Path(args.key_file).read_bytes()
        if len(data) == 16:
            return data
        text = data.decode("ascii", "replace").strip().replace(" ", "").replace(":", "")
        if text.startswith("0x"):
            text = text[2:]
        if len(text) == 32:
            return bytes.fromhex(text)
        raise SystemExit(f"{args.key_file}: expected 16 raw bytes or 32 hex characters")
    if args.ogs_path and args.key_name:
        return _load_ogs_key(Path(args.ogs_path), args.key_name)
    raise SystemExit(
        "a TBIE key is required: use --key-hex, --key-file, PIGEON_TBIE_KEY, "
        "or --ogs-path + --key-name"
    )


def cmd_list(args: argparse.Namespace) -> int:
    container = parse_container(args.image)
    if args.json:
        print(json.dumps(container.to_dict(), indent=2))
        return 0
    print(f"{container.path}  {container.name} / {container.type}  "
          f"IM*H v{container.header_version}  auth={container.auth_key} enc={container.enc_key}"
          + (f"  base={container.base_offset:#x}" if container.base_offset else ""))
    print(f"  size={container.size} header={container.header_size} sig={container.signature_size} "
          f"payload={container.payload_size} chunks={container.chunk_num}")
    print(f"  entry={container.entry.hex()} plain_cksum={container.plain_cksum:#010x} "
          f"encr_cksum={container.encr_cksum:#010x}")
    print("  id     offset     size       load address  attr")
    for c in container.chunks:
        print(f"  {c.id:5s} {c.offset:#010x} {c.size:#010x}  {c.address:#012x}  {c.attrib:#x}")
    return 0


def cmd_extract(args: argparse.Namespace) -> int:
    container = parse_container(args.image)
    key = _load_key(args)
    plain = decrypt_container(container, key, verify=not args.no_verify)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    prefix = container.path.stem
    for c in container.chunks:
        if c.size == 0:
            continue
        data = plain[c.id]
        target = out / f"{prefix}_{c.id}.bin"
        target.write_bytes(data)
        print(f"{c.id:5s} {len(data):8d} -> {target}")
        if args.extract_cpio and c.id in ("LRFS", "ROOTFS", "SYSTEM"):
            # The Pigeon LRFS chunk is gzip-compressed newc cpio.
            import gzip

            blob = data
            if blob[:2] == b"\x1f\x8b":
                blob = gzip.decompress(blob)
            if blob[:6] in (b"070701", b"070702"):
                count = extract_cpio(blob, out / f"{prefix}_{c.id}.rootfs")
                print(f"       extracted {count} files -> {out / f'{prefix}_{c.id}.rootfs'}")
    return 0



def cmd_selftest(_args: argparse.Namespace) -> int:
    """Synthetic IM*H v2 round-trip test without vendor files or keys."""
    import tempfile

    try:
        _aes_ecb_decrypt(b"\x00" * 16, b"\x00" * 16)
    except RuntimeError as exc:
        print(f"selftest skipped: {exc}")
        return 0

    tbie_key = bytes(range(16))
    scram_key = bytes(range(16, 32))
    content_key = _aes_ecb_decrypt(tbie_key, scram_key)
    chunks = [("TZOS", b"tzos-test-data" * 5, 0x1F600000), ("KERN", b"kern-test-data" * 7, 0x05000000)]

    plain_stream = bytearray()
    chunk_hdrs = bytearray()
    plain_cksum = 0
    for cid, blob, addr in chunks:
        off = len(plain_stream)
        plain_stream.extend(blob)
        pad = (CHUNK_PAD - len(blob) % CHUNK_PAD) % CHUNK_PAD
        plain_stream.extend(b"\x00" * pad)
        plain_cksum = (plain_cksum + _sum32(blob)) & 0xFFFFFFFF
        chunk_hdrs.extend(struct.pack("<4sIIIQ8s", cid.encode("ascii"), off, len(blob), 0, addr, b"\x00" * 8))

    enc_payload = _aes_ctr_decrypt(content_key, bytes(plain_stream))
    header_size = HEADER_SIZE + len(chunk_hdrs)
    sig_size = 256
    total_size = header_size + sig_size + len(enc_payload)

    hdr = bytearray(HEADER_SIZE)
    hdr[0:4] = MAGIC
    struct.pack_into("<III", hdr, 4, 2, total_size, 0)
    struct.pack_into("<IIII", hdr, 16, header_size, sig_size, len(enc_payload), total_size)
    hdr[40:44] = b"PRAK"
    hdr[44:48] = b"TBIE"
    hdr[48:64] = scram_key
    hdr[64:70] = b"normal"
    struct.pack_into("<II", hdr, 152, plain_cksum, len(chunks))
    hdr[160:192] = hashlib.sha256(enc_payload).digest()

    with tempfile.TemporaryDirectory() as td:
        p = Path(td) / "selftest.img"
        p.write_bytes(bytes(hdr) + bytes(chunk_hdrs) + b"\x00" * sig_size + enc_payload)
        c = parse_container(p)
        dec = decrypt_container(c, tbie_key, verify=True)
        for cid, blob, _ in chunks:
            assert dec[cid] == blob, f"{cid} round-trip mismatch"
    print("pigeon_unpack selftest: PASS")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Offline IM*H v2 reader for DJI Pigeon firmware")
    sub = p.add_subparsers(dest="cmd", required=True)

    p_list = sub.add_parser("list", help="List chunk table without a key")
    p_list.add_argument("image", type=Path)
    p_list.add_argument("--json", action="store_true")
    p_list.set_defaults(func=cmd_list)

    p_ext = sub.add_parser("extract", help="Decrypt and extract chunks")
    p_ext.add_argument("image", type=Path)
    p_ext.add_argument("--key-hex", help="32-hex-char TBIE key")
    p_ext.add_argument("--key-file", help="Path to raw 16-byte or hex TBIE key")
    p_ext.add_argument("--ogs-path", help="Path to dji-firmware-tools directory")
    p_ext.add_argument("--key-name", default="TBIE-2020-02", help="Key name inside o-gs dji_imah_fwsig.py")
    p_ext.add_argument("--out", default="pigeon-out", help="Output directory")
    p_ext.add_argument("--extract-cpio", action="store_true", help="Also extract LRFS/ROOTFS/SYSTEM cpio")
    p_ext.add_argument("--no-verify", action="store_true", help="Skip plain_cksum verification")
    p_ext.set_defaults(func=cmd_extract)

    p_self = sub.add_parser("selftest", help="Synthetic IM*H v2 round-trip self-test")
    p_self.set_defaults(func=cmd_selftest)
    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
