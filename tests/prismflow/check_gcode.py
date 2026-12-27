"""Offline regression check for a sliced Rainbow16 plate with the stock U1 tool-change macro. No printer connection.

Example: python tests/prismflow/check_gcode.py plate_1.gcode --slots 1,5,9,13 --require-tower
Use --heads 4,4,4,4,3,3,3,3,2,2,2,2,1,1,1,1 to check a calibrated assignment.
"""

import argparse
import re
from pathlib import Path

CHANGE = re.compile(r"^;R16_CHANGE COLOR=(\d+) TOOL=(\d+) LANE=(\d+)\b")
WALL = re.compile(r"^; R16 WT3 layer wall tool=(\d+) ref=(\d+)\b")
PHYSICAL = re.compile(r"^(?:T|M10[49]\b[^;]*?\bT|SM_PRINT_PREEXTRUDE_FILAMENT\s+INDEX=)(\d+)\b")


def numbers(text):
    return [int(value) for value in text.split(",")]


def check(path, slots=None, heads=None, require_tower=False):
    mode, mapping, materials = "", [], []
    events, walls = [], []
    pending_tool = None
    with Path(path).open(encoding="utf-8-sig", errors="replace") as stream:
        for n, line in enumerate(stream, 1):
            if line.startswith(";R16_PRINT_MODE MODE="):
                mode = line.split("=", 1)[1].strip()
            elif line.startswith("; filament_map = "):
                mapping = numbers(line.split("=", 1)[1])
            elif line.startswith("; filament_type = "):
                materials = [s.strip().upper() for s in line.split("=", 1)[1].split(";")]
            elif line.startswith(";R16_CHANGE"):
                if pending_tool is not None:
                    raise ValueError(f"line {n}: missing T{pending_tool} before next change")
                match = CHANGE.match(line)
                if not match:
                    raise ValueError(f"line {n}: malformed change marker")
                event = re.search(r"\bEVENT=(\d+)", line)
                if event and int(event[1]) != len(events) + 1:
                    raise ValueError(f"line {n}: discontinuous change sequence")
                pending_tool = int(match[2])
                events.append((n, *map(int, match.groups())))
            elif line.startswith("; R16 WT3 layer wall"):
                match = WALL.match(line)
                if not match:
                    raise ValueError(f"line {n}: malformed tower marker")
                walls.append((n, *map(int, match.groups())))
            else:
                cmd = PHYSICAL.match(line.lstrip())
                if cmd and int(cmd[1]) > 3:
                    raise ValueError(f"line {n}: tool {cmd[1]} is outside T0..T3")

                if pending_tool is not None and cmd and cmd[0].startswith("T"):
                    if int(cmd[1]) != pending_tool:
                        raise ValueError(f"line {n}: expected T{pending_tool}, found {cmd[0]}")
                    pending_tool = None

    if pending_tool is not None:
        raise ValueError(f"missing T{pending_tool} after final change")
    if mode != "RAINBOW16" or not mapping:
        raise ValueError("expected a Rainbow16 export with a filament map")
    if not events:
        raise ValueError("no Rainbow16 change markers")
    if heads is not None and mapping != list(heads):
        raise ValueError(f"expected head map {heads}, found {mapping}")
    used = set()
    for n, slot, tool, lane in events:
        if not (1 <= slot <= min(len(mapping), 16) and 0 <= tool < 4):
            raise ValueError(f"line {n}: invalid slot or tool")
        if mapping[slot - 1] != tool + 1 or lane != (slot - 1) % 4 + 1:
            raise ValueError(f"line {n}: slot {slot} does not match T{tool} lane {lane}")
        used.add(slot)
    if slots is not None and used != set(slots):
        raise ValueError(f"expected marked slots {sorted(slots)}, found {sorted(used)}")
    if require_tower and not walls:
        raise ValueError("no Type 3 wall markers")
    if walls:
        ref = walls[0][2]
        for n, slot, reference in walls:
            if reference != ref or max(slot, ref) >= len(materials):
                raise ValueError(f"line {n}: inconsistent tower reference or slot")
            if not materials[ref] or materials[slot] != materials[ref]:
                raise ValueError(f"line {n}: tower material changed from {materials[ref]} to {materials[slot]}")
    return len(events), sorted(used), len(walls)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gcode", type=Path)
    parser.add_argument("--slots", type=numbers, help="expected set of marked 1-based slots")
    parser.add_argument("--heads", type=numbers, help="expected 1-based head of each slot")
    parser.add_argument("--require-tower", action="store_true")
    args = parser.parse_args()
    try:
        count, used, layers = check(args.gcode, args.slots, args.heads, args.require_tower)
    except (OSError, ValueError) as error:
        raise SystemExit(f"FAIL: {error}")
    print(f"PASS: {count} change markers, slots {used}, {layers} tower wall markers")
