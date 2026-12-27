"""Run with python -m unittest discover -s tests/prismflow."""
import json
import tempfile
import unittest
from pathlib import Path

from check_gcode import check


class ExportTests(unittest.TestCase):
    SAMPLE = """;R16_PRINT_MODE MODE=RAINBOW16
;R16_CHANGE COLOR=01 TOOL=3 LANE=1 EVENT=1
M109 S220 T3
T3
; R16 WT3 layer wall tool=0 ref=0
;R16_CHANGE COLOR=06 TOOL=2 LANE=2 EVENT=2
SM_PRINT_PREEXTRUDE_FILAMENT INDEX=2
T2
; R16 WT3 layer wall tool=5 ref=0
; filament_map = 4,4,4,4,3,3,3,3,2,2,2,2,1,1,1,1
; filament_type = PLA;PETG;PLA;PLA;PLA;PLA;PETG;PLA;PLA;PETG;PLA;PETG;PETG;PETG;PETG;PETG
"""

    def validate(self, text):
        with tempfile.TemporaryDirectory() as folder:
            plate = Path(folder) / "plate.gcode"
            plate.write_text(text, encoding="utf-8")
            return check(plate, slots=[1, 6], heads=[4]*4 + [3]*4 + [2]*4 + [1]*4, require_tower=True)

    def test_rerouted_heads_and_different_slots_of_one_wall_material(self):
        self.assertEqual(self.validate(self.SAMPLE), (2, [1, 6], 2))

    def test_detects_misrouted_or_missing_commands_and_mixed_tower(self):
        for old, new in [
            ("LANE=2", "LANE=1"), ("EVENT=2", "EVENT=3"),
            ("TOOL=2", "TOOL=1"), ("INDEX=2", "INDEX=9"),
            ("M109 S220 T3", "M109 S220 T6"), ("tool=5", "tool=1"),
            ("\nT2\n", "\nT0\n"), ("\nT2\n", "\n"), ("\nT3\n", "\n"),
        ]:
            with self.subTest(old=old, new=new):
                self.assertIn(old, self.SAMPLE)
                with self.assertRaises(ValueError):
                    self.validate(self.SAMPLE.replace(old, new))


class U1ProfileTests(unittest.TestCase):
    def test_all_u1_variants_have_compatible_defaults(self):
        folder = Path(__file__).resolve().parents[2] / "resources" / "profiles"
        catalog = json.loads((folder / "Snapmaker.json").read_text(encoding="utf-8-sig"))
        files = {item["name"]: folder / "Snapmaker" / item["sub_path"]
                 for group in ("machine_model_list", "machine_list", "process_list", "filament_list")
                 for item in catalog[group]}

        def read(name):
            result = json.loads(files[name].read_text(encoding="utf-8-sig"))
            self.assertEqual(result["name"], name)
            return result

        variants = read("Snapmaker U1")["nozzle_diameter"].split(";")
        self.assertTrue({"0.4", "0.4+0.6", "0.6"}.issubset(variants))
        for variant in variants:
            printer = "Snapmaker U1 (" + variant + " nozzle)"
            with self.subTest(printer=printer):
                machine = read(printer)
                seen = {printer}
                while "inherits" in machine:
                    parent = machine.pop("inherits")
                    self.assertNotIn(parent, seen)
                    seen.add(parent)
                    machine = {**read(parent), **machine}
                self.assertEqual(machine["printer_variant"], variant)
                self.assertEqual(machine["instantiation"], "true")
                self.assertEqual(machine["rainbow_print_mode"], "rainbow16")
                self.assertEqual(len(machine["nozzle_diameter"]), 4)
                self.assertEqual(set(machine["nozzle_diameter"]), set(variant.split("+")))
                process = read(machine["default_print_profile"])
                self.assertIn(printer, process["compatible_printers"])
                for filament in machine["default_filament_profile"]:
                    read(filament)


if __name__ == "__main__":
    unittest.main()
