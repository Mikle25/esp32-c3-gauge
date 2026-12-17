import re
import unittest

from gen_pids import (ADMIN_CSV_PATH, ADMIN_FACTORY_PATH, COLUMNS, CSV_PATH, FACTORY_PATH, HEADER_PATH,
                      ROOT, factory_json, render)

# файлы прошивки, которые ссылаются на PID по номеру
PID_USERS = ["include/config/obd_config.h", "include/config/trip_config.h", "src/health/health_rules.cpp",
             "src/data/factory_settings.h", "src/data/gauge_pids.h"]

HEAD = ",".join(COLUMNS)
ROW = "4300,Coolant temperature,C,unsigned char,0.75,1,-48,CLNT,0"


class GenPidsTest(unittest.TestCase):
    def test_committed_header_matches_csv(self):
        with CSV_PATH.open(encoding="utf-8-sig", newline="") as source:
            self.assertEqual(render(source), HEADER_PATH.read_text(encoding="utf-8"),
                             "run: python3 tools/gen_pids.py")

    def test_admin_copies_are_fresh(self):
        self.assertEqual(ADMIN_CSV_PATH.read_bytes(), CSV_PATH.read_bytes(), "run: python3 tools/gen_pids.py")
        self.assertEqual(ADMIN_FACTORY_PATH.read_text(encoding="utf-8"),
                         factory_json(FACTORY_PATH.read_text(encoding="utf-8")), "run: python3 tools/gen_pids.py")

    def test_pids_used_by_firmware_are_in_csv(self):
        with CSV_PATH.open(encoding="utf-8-sig", newline="") as source:
            known = {line.split(",", 1)[0].upper() for line in source}
        for name in PID_USERS:
            text = (ROOT / name).read_text(encoding="utf-8")
            used = re.findall(r'(?:0x|")([45][0-9A-F]{3})\b', text)
            self.assertTrue(used, name)
            self.assertEqual(set(used) - known, set(), name)

    def test_row_is_rendered_sorted_and_escaped(self):
        out = render([HEAD, ROW, '4201,"Say ""hi"", ok",bar,unsigned int,0.01,256,0,AMBP,2'])
        self.assertIn('{0x4300, "Coolant temperature", "C", "unsigned char", 0.75, 1, -48, "CLNT", 0},', out)
        self.assertIn('"Say \\"hi\\", ok"', out)
        self.assertLess(out.index("0x4201"), out.index("0x4300"))

    def test_rejects_bad_rows(self):
        bad = [ROW.replace("4300", "43"), ROW.replace("unsigned char", "float"),
               ROW.replace(",1,-48", ",0,-48"), ROW.replace("0.75", "x"), ROW + ",extra", "4300,x",
               ROW.replace("4300", "-123"), ROW.replace("4300", "0x43"), ROW.replace("0.75", "010"),
               ROW.replace("0.75", "nan"), ROW.replace("0.75", "1_000"), ROW[:-1] + "09"]
        for row in bad:
            with self.subTest(row=row), self.assertRaises(ValueError):
                render([HEAD, row])
        with self.assertRaises(ValueError):
            render([HEAD, ROW, ROW])
        with self.assertRaises(ValueError):
            render([HEAD])
        with self.assertRaises(ValueError):
            render(["pid,label", "4300,x"])


if __name__ == "__main__":
    unittest.main()
