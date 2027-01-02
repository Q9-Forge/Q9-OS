#!/usr/bin/env python3
"""Check that incomplete, corrupt and silently resealed modules fail the audit."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools/image/common'))
from resident_integrity import resident_snapshot, assert_resident_unchanged


class IntegrityTest(unittest.TestCase):
    def test_bad_driver(self):
        def command(line):
            if line == "mdir -u":
                return b"kernel\r\nscf\r\n"
            return (b" 1 $0C01 $A000 $123456 . kernel\r\n"
                    b" 1 $0D01 $A000 $654321 ? scf\r\n"
                    b" 1 $0101 $8000 $00CAFE . ident\r\n")

        with self.assertRaisesRegex(AssertionError, "CRC or header parity for scf"):
            resident_snapshot(command)

    def test_truncated_directory(self):
        with self.assertRaisesRegex(AssertionError, "truncated resident module directory"):
            resident_snapshot(lambda _: b"kernel\r\nsc")

    def test_resealed_driver(self):
        before = {"kernel": "123456", "scf": "ABCDEF"}
        after = {"kernel": "123456", "scf": "654321"}
        with self.assertRaisesRegex(AssertionError, "different CRCs.*scf"):
            assert_resident_unchanged(before, after)


if __name__ == "__main__":
    unittest.main()
