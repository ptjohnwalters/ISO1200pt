import csv
import re
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
A = {1, 3, 7, 12, 15, 16, 17, 18}
EXTRAS = {
    "ROTATE": {5, 6, 8, 9},
    "ROTATE LOCK": {5, 9, 10, 14},
    "TONGUE": {10, 11, 14},
    "SET TONGUE LOCK": {10, 14},
    "INNER": set(),
    "LIMITED LIFT": {2, 4},
    "FULL LIFT": {2, 4},
    "LIFT": {2, 4},
    "NONE": set(),
}
ROWS = {
    "UNFOLD": [
        ("ROTATE BAR", "BACK", "ROTATE"),
        ("SET ROTATE LOCK", "BACK", "ROTATE LOCK"),
        ("RETRACT TONGUE", "FORWARD", "TONGUE"),
        ("SET TONGUE LOCK", "FORWARD", "SET TONGUE LOCK"),
        ("INNER MARKER", "FORWARD", "INNER"),
        ("BAR RAISE", "LIMITED", "LIMITED LIFT"),
    ],
    "FOLD": [
        ("BAR RAISE", "FULL", "FULL LIFT"),
        ("INNER MARKER", "BACK", "INNER"),
        ("EXTEND TONGUE", "BACK", "TONGUE"),
        ("SET TONGUE LOCK", "FLOAT", "SET TONGUE LOCK"),
        ("ROTATE BAR", "FORWARD", "ROTATE"),
        ("SET ROTATE LOCK", "FORWARD", "ROTATE LOCK"),
    ],
    "PLANT": [
        ("", "", "LIFT"),
    ],
}


class HydraulicTableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.executable = Path(cls.temp.name) / "hydraulic_tests"
        subprocess.run(
            [
                "g++", "-std=c++17", "-pthread",
                "-I", str(ROOT / "test/host_stubs"),
                "-I", str(ROOT / "examples/1200PT/include"),
                str(ROOT / "test/hydraulic_tests.cpp"),
                str(ROOT / "examples/1200PT/src/fold_sequence.cpp"),
                str(ROOT / "examples/1200PT/src/plant_control.cpp"),
                "-o", str(cls.executable),
            ],
            check=True,
        )
        with (ROOT / "docs/solenoid_tables.csv").open(newline="") as source:
            cls.rows = list(csv.DictReader(source))
        cls.objects = {
            element.get("name"): element
            for element in ET.parse(ROOT / "object_pool").getroot().iter()
            if element.tag != "include_object"
        }

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_host_state_machine_and_output_driver(self):
        subprocess.run([str(self.executable)], check=True)
        subprocess.run([str(self.executable), "--fault"], check=True)

    def test_csv_matches_owner_mappings_and_actual_firmware_outputs(self):
        dumped = subprocess.check_output([str(self.executable), "--dump"], text=True)
        actual = {}
        for line in dumped.splitlines():
            screen, row, outputs, function = line.split(",")
            actual.setdefault((screen, int(row)), []).append((int(outputs), function))

        self.assertEqual(len(self.rows), sum(map(len, ROWS.values())))
        self.assertEqual(len(actual), len(self.rows))
        seen = set()
        screen_masks = {"UNFOLD": set(), "FOLD": set()}
        for row in self.rows:
            screen, number = row["screen"], int(row["row"])
            key = (screen, number)
            self.assertNotIn(key, seen)
            seen.add(key)
            self.assertIn(screen, ROWS)
            self.assertGreaterEqual(number, 1)
            self.assertLessEqual(number, len(ROWS[screen]))
            self.assertEqual((row["label"], row["button"], row["function"]), ROWS[screen][number - 1])
            numbers = [int(value) for value in row["solenoids"].split()]
            self.assertEqual(len(numbers), len(set(numbers)))
            self.assertTrue(all(1 <= value <= 18 for value in numbers))
            self.assertNotIn(13, numbers)
            self.assertLessEqual(len(numbers), 12)
            expected = set() if row["function"] == "NONE" else A | EXTRAS[row["function"]]
            self.assertEqual(set(numbers), expected)
            mask = sum(1 << (value - 1) for value in numbers)
            expected_actual = (mask, row["function"])
            expected_copies = 2 if screen == "PLANT" else 1
            self.assertEqual(actual[key], [expected_actual] * expected_copies, key)
            if screen in screen_masks:
                self.assertNotIn(mask, screen_masks[screen], key)
                screen_masks[screen].add(mask)

    def test_labels_and_buttons_belong_to_the_expected_mask_row(self):
        header = (ROOT / "examples/1200PT/include/objectPoolObjects.h").read_text()
        main = (ROOT / "examples/1200PT/src/main.cpp").read_text()
        for screen in ("UNFOLD", "FOLD"):
            direction = screen.title()
            data_mask = self.objects[f"DataMask_{direction}"]
            included = {child.get("name") for child in data_mask if child.tag == "include_object"}
            for index, (label, text, _) in enumerate(ROWS[screen], 1):
                label_name = f"Label_{direction}Step{index}"
                button_name = f"Btn_{direction}Action{index}"
                text_name = f"Str_{direction}Action{index}"
                self.assertIn(label_name, included)
                self.assertIn(button_name, included)
                button = self.objects[button_name]
                self.assertEqual([child.get("name") for child in button], [text_name])
                self.assertEqual(self.objects[label_name].get("value"), label)
                self.assertEqual(self.objects[text_name].get("value"), text)
                self.assertEqual(int(self.objects[label_name].get("y")), int(button.get("y")) + 2)
                for symbol, obj in (
                    (f"Button_{direction}Action{index}", button),
                    (f"VarStr_{direction}Action{index}", self.objects[text_name]),
                ):
                    match = re.search(rf"^#define\s+{symbol}\s+(\d+)\b", header, re.MULTILINE)
                    self.assertIsNotNone(match, symbol)
                    self.assertEqual(match.group(1), obj.get("id"), symbol)
                self.assertRegex(
                    main,
                    rf"case Button_{direction}Action{index}:\s*"
                    rf"handle_{screen.lower()}_action_button\({index}\);\s*break;",
                )
            for kind, prefix in (("BTN", "Button"), ("STR", "VarStr")):
                match = re.search(rf"\b{screen}_{kind}_IDS\[6\]\s*=\s*\{{([^}}]+)\}}", main)
                self.assertIsNotNone(match)
                symbols = re.findall(rf"{prefix}_{direction}Action\d+", match.group(1))
                self.assertEqual(symbols, [f"{prefix}_{direction}Action{i}" for i in range(1, 7)])

    def test_plant_table_reuses_shared_lift_functions_without_output_handlers(self):
        source = (ROOT / "examples/1200PT/src/plant_control.cpp").read_text()
        valve_header = (ROOT / "examples/1200PT/include/hydraulic_valves.h").read_text()
        main = (ROOT / "examples/1200PT/src/main.cpp").read_text()
        self.assertIn("outputs_for(PLANT_TABLE[0])", source)
        self.assertIn("outputs_for(PLANT_TABLE[1])", source)
        self.assertIn("Function::LimitedLift", valve_header)
        self.assertIn("Function::FullLift", valve_header)
        for removed in (
            "case Button_PlantLower:",
            "case Button_PlantLimitedLift:",
            "case Button_PlantFullLift:",
            "plant_control_",
            "fold_sequence_set_cal_lift",
            "ActionGroup::Cal",
        ):
            self.assertNotIn(removed, main + valve_header)
        for mask in self.objects.values():
            if mask.tag != "datamask":
                continue
            included = {child.get("name") for child in mask if child.tag == "include_object"}
            self.assertTrue(
                included.isdisjoint({"Btn_PlantLower", "Btn_PlantLimitedLift", "Btn_PlantFullLift"})
            )


if __name__ == "__main__":
    unittest.main()
