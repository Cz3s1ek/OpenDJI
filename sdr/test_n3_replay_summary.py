"""Both NTSC replay trace versions, without hardware or a timed run."""
import tempfile
import unittest
from pathlib import Path

from n3_replay_summary import summarize


class TraceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.log = Path(tmp.name) / "replay.log"
        self.header = "field,edge_us,ready_us,color,rows"
        self.records = [f"{i},{i*16683},{i*16683+2000},1,240" for i in range(1, 1800)]

    def report(self):
        self.log.write_text("\n".join(["preamble", self.header, *self.records]))
        return summarize(self.log)

    def test_legacy_has_unknown_repair_counts(self):
        self.assertEqual(self.report()[-4:], [240, "", "", ""])

    def test_rows(self):
        self.header += ",interpolated,held,blank"
        self.records = [line + ",0,0,0" for line in self.records]
        self.records[0] = "1,16683,18683,1,190,40,9,1"
        self.assertEqual(self.report()[-4:], [190, 40, 9, 1])
        self.records[0] = "1,16683,18683,1,240,40,9,1"
        with self.assertRaisesRegex(ValueError, "row counts"):
            self.report()

    def test_duplicate(self):
        self.records[10] = self.records[9]
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.report()


if __name__ == "__main__":
    unittest.main()
