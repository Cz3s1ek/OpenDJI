#!/usr/bin/env python3
"""Unit tests for tools/pigeon/pigeon_repack.py (synthetic data only)."""

from __future__ import annotations

import gzip
import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

_THIS_DIR = Path(__file__).resolve().parent
if str(_THIS_DIR) not in sys.path:
    sys.path.insert(0, str(_THIS_DIR))

import pigeon_patch_analog as pa
import pigeon_repack as pr
import pigeon_unpack as pu


def _make_newc_entry(name: str, data: bytes, mode: int = 0o100755) -> bytes:
    name_b = name.encode("utf-8") + b"\x00"
    hdr = (
        f"070701"
        f"{1:08X}{mode:08X}{0:08X}{0:08X}{1:08X}{0:08X}"
        f"{len(data):08X}{0:08X}{0:08X}{0:08X}{0:08X}"
        f"{len(name_b):08X}{0:08X}"
    ).encode("ascii")
    assert len(hdr) == 110
    out = bytearray(hdr)
    out.extend(name_b)
    out.extend(b"\x00" * pr._pad4(len(hdr) + len(name_b)))
    out.extend(data)
    out.extend(b"\x00" * pr._pad4(len(data)))
    return bytes(out)


def _make_synthetic_cpio(files: dict[str, bytes]) -> bytes:
    out = bytearray()
    for name, data in files.items():
        out.extend(_make_newc_entry(name, data))
    out.extend(_make_newc_entry("TRAILER!!!", b"", mode=0))
    return bytes(out)


def _make_synthetic_container(path: Path, tbie_key: bytes, chunks: list[tuple[str, bytes, int]]) -> Path:
    scram_key = bytes(range(16))
    content_key = pu._aes_ecb_decrypt(tbie_key, scram_key)
    plain_stream = bytearray()
    chunk_hdrs = bytearray()
    plain_cksum = 0
    for cid, blob, addr in chunks:
        off = len(plain_stream)
        plain_stream.extend(blob)
        pad = (pu.CHUNK_PAD - len(blob) % pu.CHUNK_PAD) % pu.CHUNK_PAD
        plain_stream.extend(b"\x00" * pad)
        plain_cksum = (plain_cksum + pr._fast_sum32(blob)) & 0xFFFFFFFF
        chunk_hdrs.extend(struct.pack("<4sIIIQ8s", cid.encode("ascii"), off, len(blob), 0, addr, b"\x00" * 8))

    enc_payload = pu._aes_ctr_decrypt(content_key, bytes(plain_stream))
    header_size = pu.HEADER_SIZE + len(chunk_hdrs)
    sig_size = 256
    total_size = header_size + sig_size + len(enc_payload)
    digest = hashlib.sha256(enc_payload).digest()

    hdr = bytearray(pu.HEADER_SIZE)
    hdr[0:4] = pu.MAGIC
    struct.pack_into("<III", hdr, 4, 2, total_size, 0)
    struct.pack_into("<IIII", hdr, 16, header_size, sig_size, len(enc_payload), total_size)
    hdr[40:44] = b"PRAK"
    hdr[44:48] = b"TBIE"
    hdr[48:64] = scram_key
    hdr[64:70] = b"normal"
    hdr[96:100] = b"TKRN"
    struct.pack_into("<II", hdr, 152, plain_cksum, len(chunks))
    hdr[160:192] = digest

    full_hdr = bytearray(hdr) + chunk_hdrs
    sum_all = (pr._fast_sum32(bytes(full_hdr)) + pr._fast_sum32(enc_payload)) & 0xFFFFFFFF
    struct.pack_into("<I", full_hdr, 108, (-sum_all) & 0xFFFFFFFF)

    path.write_bytes(bytes(full_hdr) + b"\x00" * sig_size + enc_payload)
    return path


class TestPigeonRepack(unittest.TestCase):
    def test_cpio_patch_preserves_untouched_entries(self) -> None:
        orig_usb = (
            "#!/system/bin/sh\n"
            "if [ $mpstate -eq 0 ] && ([ $sec_state -eq 0 ] || [ $sec_exist -ne 0 ]); then\n"
            "  setprop sys.usb.config rndis,mass_storage,bulk,acm\n"
            "else\n"
            "  setprop sys.usb.config rndis,mass_storage,bulk,acm,adb\n"
            "fi\n"
        ).encode("utf-8")
        blob = gzip.compress(_make_synthetic_cpio({
            "system/bin/setup_usb.sh": orig_usb,
            "etc/keep.txt": b"untouched-payload-12345",
        }))
        patched_gz = pr.build_adb_patched_lrfs(blob)
        raw = gzip.decompress(patched_gz)
        self.assertIn(b"if false; then # OpenDJI volatile ADB enable", raw)
        self.assertIn(b"untouched-payload-12345", raw)

    def test_repack_identity_and_override(self) -> None:
        try:
            pu._aes_ecb_decrypt(b"\x00" * 16, b"\x00" * 16)
        except RuntimeError:
            self.skipTest("AES backend unavailable")

        key = bytes.fromhex("00112233445566778899aabbccddeeff")
        with tempfile.TemporaryDirectory() as td:
            src = _make_synthetic_container(
                Path(td) / "normal.img",
                key,
                [
                    ("TZOS", b"A" * 100, 0x1F600000),
                    ("KERN", b"B" * 333, 0x05000000),
                    ("LRFS", b"C" * 517, 0x06000000),
                ],
            )
            orig_bytes = src.read_bytes()
            c = pu.parse_container(src)
            rebuilt = pr.repack_container(c, key, zero_signature=True)
            self.assertEqual(rebuilt, orig_bytes)

            # Now override LRFS with different size and verify decrypt + checksums.
            patched = pr.repack_container(c, key, chunk_overrides={"LRFS": b"NEW_LRFS!" * 90})
            out = Path(td) / "patched.img"
            out.write_bytes(patched)
            c2 = pu.parse_container(out)
            dec = pu.decrypt_container(c2, key, verify=True)
            self.assertEqual(dec["TZOS"], b"A" * 100)
            self.assertEqual(dec["KERN"], b"B" * 333)
            self.assertEqual(dec["LRFS"], b"NEW_LRFS!" * 90)
            # Verify encr_cksum two's complement sums to 0.
            hdr_len = pu.HEADER_SIZE + pu.CHUNK_HEADER_SIZE * c2.chunk_num
            hdr_copy = bytearray(c2.data[:hdr_len])
            struct.pack_into("<I", hdr_copy, 108, 0)
            chk = (pr._fast_sum32(bytes(hdr_copy)) + pr._fast_sum32(c2.payload) + c2.encr_cksum) & 0xFFFFFFFF
            self.assertEqual(chk, 0)

    def test_patch_analog_synthetic(self) -> None:
        self.assertEqual(pa.freq_mhz_to_nf(5804), 0x0A3A)
        self.assertEqual(pa.freq_mhz_to_nf(5806), 0x0A3C)
        with self.assertRaises(ValueError):
            pa.freq_mhz_to_nf(2412)

        rtos = bytearray(0x380000)
        rtos[pa.RTOS_HOOK_CALL_OFF : pa.RTOS_HOOK_CALL_OFF + 3] = pa.RTOS_HOOK_CALL_ORIG
        hook = b"\x01\x02\x03\x04" * 16
        nf = pa.freq_mhz_to_nf(5804)
        out_rtos = pa.patch_cp_rtos(bytes(rtos), hook, nf)
        self.assertEqual(out_rtos[pa.RTOS_HOOK_CALL_OFF : pa.RTOS_HOOK_CALL_OFF + 3], pa.RTOS_HOOK_CALL_PATCH)
        self.assertEqual(out_rtos[pa.RTOS_HOOK_BIN_OFF : pa.RTOS_HOOK_BIN_OFF + len(hook)], hook)
        for off in pa.RTOS_NF_SLOTS:
            self.assertEqual(struct.unpack_from("<H", out_rtos, off)[0], nf)

        x164 = bytearray(0x100000)
        x164[pa.X164_BAND4_DESC_OFF : pa.X164_BAND4_DESC_OFF + 4] = pa.X164_BAND4_ORIG_PREFIX
        out_x164 = pa.patch_cp_x164(bytes(x164), nf)
        self.assertEqual(
            struct.unpack_from("<HHI", out_x164, pa.X164_BAND4_DESC_OFF),
            (pa.BAND4_NF_MIN, pa.BAND4_NF_MAX, pa.BAND4_BASE_KHZ),
        )
        for off in pa.X164_NF_SLOTS:
            self.assertEqual(struct.unpack_from("<H", out_x164, off)[0], nf)
        for off in pa.X164_EXTRA_NF_SLOTS:
            self.assertEqual(struct.unpack_from("<H", out_x164, off)[0], 0)

        out_rtos_all = pa.patch_cp_rtos(bytes(rtos), hook, nf, lock_all_tables=True)
        out_x164_all = pa.patch_cp_x164(bytes(x164), nf, lock_all_tables=True)
        for off in pa.RTOS_EXTRA_NF_SLOTS:
            self.assertEqual(struct.unpack_from("<H", out_rtos_all, off)[0], nf)
        for off in pa.X164_EXTRA_NF_SLOTS:
            self.assertEqual(struct.unpack_from("<H", out_x164_all, off)[0], nf)


if __name__ == "__main__":
    unittest.main()
