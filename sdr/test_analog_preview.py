"""Host-only checks of the IQ stream -> PPM boundary. No radio or device required."""
import array
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
HEADER = b"P6\n640 480\n255\n"
FRAME = len(HEADER) + 640 * 480 * 3


class Preview(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.work = Path(temp.name)
        cls.binary = cls.work / "preview"
        base = [os.environ.get("CC", "cc"), "-O3", "-Wall", "-Wextra", "-std=gnu11"]
        subprocess.run(base + ["analog_preview.c", "fm_cvbs_demod.c", "-lm",
                              "-o", cls.binary], cwd=HERE, check=True)
        generator = os.environ.get("ODJI_TEST_CVBS_BINARY")
        if not generator:
            generator = cls.work / "generator"
            subprocess.run(base + ["-DODJI_FM_CVBS_TEST", "test_fm_cvbs.c", "fm_cvbs_demod.c",
                                   "rx_diversity.c", "-lm", "-o", generator], cwd=HERE, check=True)
        env = {k: v for k, v in os.environ.items() if not k.startswith("ODJI_")}
        env.update(ODJI_DUMP_IQ16="ntsc.iq", ODJI_DUMP_PAL_IQ16="pal.iq", ODJI_DUMP_PHASE="phase.s8")
        subprocess.run([Path(generator).resolve()], cwd=cls.work, env=env, check=True,
                       stdout=subprocess.DEVNULL, timeout=120)
        cls.ntsc = (cls.work / "ntsc.iq").read_bytes()
        cls.pal = (cls.work / "pal.iq").read_bytes()
        cls.phase = (cls.work / "phase.s8").read_bytes()

    def preview(self, data, fmt="pair0", *opts, rate="15360000", rc=0):
        proc = subprocess.run([self.binary, fmt, rate, *opts], input=data, capture_output=True,
                              timeout=15)
        self.assertEqual(proc.returncode, rc, proc.stderr)
        if rc == 0:
            self.assertGreaterEqual(len(proc.stdout), 2 * FRAME)
            self.assertEqual(len(proc.stdout) % FRAME, 0)
            for i in range(0, len(proc.stdout), FRAME):
                self.assertEqual(proc.stdout[i:i+len(HEADER)], HEADER)
        elif rc != 3:
            self.assertFalse(proc.stdout, proc.stderr)
        return proc

    def test_pal_and_ntsc(self):
        for source, standard in ((self.ntsc, b"NTSC"), (self.pal, b"PAL")):
            r = self.preview(source)
            self.assertIn(b"first_field=" + standard, r.stderr)
            # The test bars contain a bright patch on the left and a black patch on the right.
            pixels = r.stdout[-640*480*3:]
            def luma(x):
                offset = 3 * (640 * 94 + x)
                return sum(pixels[offset:offset+3]) // 3
            self.assertGreater(luma(36) - luma(610), 100)

    def test_interleaving_and_lane(self):
        samples = array.array("h", self.ntsc)
        single = array.array("h", [0]) * (len(samples) // 2)
        single[::2], single[1::2] = samples[::4], samples[1::4]
        expected = self.preview(self.ntsc).stdout
        self.assertTrue(self.preview(single.tobytes(), "iq16").stdout == expected)
        self.preview(self.ntsc, "pair1", rc=1)
        swapped = array.array("h", [0]) * len(samples)
        swapped[2::4], swapped[3::4] = samples[::4], samples[1::4]
        self.assertTrue(self.preview(swapped.tobytes(), "pair1").stdout == expected)
        if sys.byteorder == "big":
            single.byteswap()
        scale = max(abs(v) for v in single) / 126
        iq8 = array.array("b", (round(v / scale) for v in single))
        self.preview(iq8.tobytes(), "iq8")

    def test_phase_and_mono(self):
        result = self.preview(self.phase, "phase8", "--mono", "--ntsc")
        pixels = result.stdout[-640*480*3:]
        self.assertTrue(pixels[::3] == pixels[1::3] == pixels[2::3])

    def test_partial_is_opt_in(self):
        short = self.ntsc[:155000 * 8]
        self.preview(short, rc=1)
        result = self.preview(short, "pair0", "--partial", rc=3)
        self.assertTrue(result.stdout.startswith(b"P6\n# PARTIAL"))
        self.assertLess(len(result.stdout), FRAME)
        self.assertIn(b"frames=0", result.stderr)

    def test_no_false_frames(self):
        for data in (b"", bytes(3200000), random.Random(8).randbytes(3600000)):
            self.preview(data, "pair0", "--partial", rc=1)

    def test_input_errors(self):
        self.preview(b"\x01" * 7, rc=2)
        self.preview(b"", "bad", rc=2)
        self.preview(b"", "iq16", "--ntsc", "--pal", rc=2)
        self.preview(b"", rate="0", rc=2)


if __name__ == "__main__":
    unittest.main()
