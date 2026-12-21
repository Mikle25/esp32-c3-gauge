import json
import sqlite3
import unittest

import import_engine_data as imp


def row(pid, unit="-", kind="unsigned int", mul="1", add="0", info="Öltemperatur °C", res="-", result="R", label="t_oel"):
    return ["ARG", pid, result, info, unit, label, "-", kind, "-", mul, "1.0", add, "-", "22;2C", "-", res]


class ImportTest(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        self.db.execute('create table table_row(sgbd text, "table" text, idx int, cells text)')
        self.db.execute("create table dtc(sgbd text, code text, location_text text, location_text_en text)")

    def add_rows(self, *rows):
        for index, cells in enumerate(rows):
            self.db.execute("insert into table_row values('e', 'SG_FUNKTIONEN', ?, ?)", (index, json.dumps(cells)))

    def test_pressure_becomes_bar_and_text_becomes_ascii(self):
        self.add_rows(row("0x4205", unit="hPa", mul="0.078125"), row("0x4205", unit="hPa", mul="0.078125"))
        (item,) = imp.catalog(self.db, "e")
        self.assertEqual((item["pid"], item["units"], item["label"], item["decimals"]), ("4205", "bar", "TOEL", 2))
        self.assertAlmostEqual(item["multiply"], 0.000078125)
        self.assertEqual(item["description"], "Oeltemperatur C")

    def test_skips_what_device_cannot_decode(self):
        self.add_rows(row("0x1000", kind="string"), row("0x1001", res="TAB"),
                      row("0x1002", result="A"), row("0x1002", result="B"), row("0x0000"))
        self.assertEqual(imp.catalog(self.db, "e"), [])

    def test_dtc_lines_sorted_unique_english_preferred(self):
        self.db.executemany("insert into dtc values('e', ?, ?, ?)", [
            ("0x29E000", "Gemisch zu mager", None), ("0x29E000", "x", "Mixture too lean"),
            ("0x021208", "DME, Kodierung: fehlt " + "ü" * 80, None), ("0x021300", "", None)])
        lines = imp.dtc_lines(self.db, "e")
        self.assertEqual([line[:6] for line in lines], ["021208", "29E000"])
        self.assertEqual(lines[1], "29E000 Mixture too lean")
        self.assertLessEqual(len(lines[0]), 7 + imp.DTC_TEXT_MAX)


if __name__ == "__main__":
    unittest.main()
