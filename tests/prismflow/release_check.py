"""Slice fresh 3MF projects serially using the release binary. No device I/O."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_gcode import check
from u1_project import DEFAULT, HEADS, MIRROR, write_project


def cases():
    for slot in range(1, 17):
        yield f"slot-{slot}", [slot], HEADS, "rainbow16", False
    yield "slot-1-T3", [1], MIRROR, "rainbow16", False
    yield "slot-13-T0", [13], MIRROR, "rainbow16", False
    yield "cfs-and-direct", [1, 2, 3, 4, 5], HEADS, "rainbow16", False
    yield "reversed", [1, 5, 9, 13], MIRROR, "rainbow16", False
    layouts = Path(__file__).with_name("layouts.jsonl").read_text(encoding="utf-8").splitlines()
    if len(layouts) != 16:
        raise ValueError("expected 16 PrismFlow connection layouts")
    for mask, line in enumerate(layouts):
        slots = [i + 1 for i in range(16) if i % 4 == 0 or mask & (1 << (i // 4))]
        rows = json.loads(line)["result"]["value"].values()
        actual = sorted((int(row["lane"]) + 1, row["cfs"], row["cfs_slot"], row["physical_head"])
                        for row in rows)
        if actual != [(s, HEADS[s - 1], (s - 1) % 4 + 1, HEADS[s - 1]) for s in slots]:
            raise ValueError(f"mismatched PrismFlow inventory for layout {mask}")
        yield f"layout-{mask}", slots, HEADS, "rainbow16", True
    yield "normal", [1], DEFAULT, "normal", False
    yield "rainbow5", [1], (1, 2, 3, 4, 4), "rainbow5", False


def verify(path, slots, heads, mode):
    data = path.read_text(encoding="utf-8-sig", errors="replace")
    if re.findall(r"^;R16_PRINT_MODE MODE=(\w+)", data, re.M) != [mode.upper()]:
        raise ValueError("missing, duplicated or wrong mode")
    if ";LAYER_CHANGE" not in data:
        raise ValueError("missing sliced layers")
    if mode != "rainbow16":
        if ";R16_CHANGE" in data:
            raise ValueError("unexpected PrismFlow change")
        return
    count, _, _ = check(path, slots, heads, require_tower=len(slots) > 1)
    if len(slots) == 1 and count != 1:
        raise ValueError("expected exactly one initial change")
    first = data.index(";R16_CHANGE")
    if first > data.index(";LAYER_CHANGE"):
        raise ValueError("initial change after first layer start")
    tools = re.findall(r"^T(\d+)\b", data[:first], re.M)
    expected = re.search(r"\bTOOL=(\d+)", data[first:])[1]
    if not tools or any(t != expected for t in tools):
        raise ValueError("incorrect initial tool")
    previous = 0
    for index, line in enumerate(re.findall(r"^;R16_CHANGE.*", data, re.M), 1):
        timing = re.search(r"\bEVENT=(\d+) ELAPSED_MS=(\d+) REMAINING_MS=(\d+)\b", line)
        if not timing or int(timing[1]) != index or int(timing[2]) < previous:
            raise ValueError(f"invalid timing or sequence at event {index}")
        previous = int(timing[2])


def run(binary, folder):
    for number, (name, slots, heads, mode, spectrum) in enumerate(cases(), 1):
        job = folder / name
        job.mkdir()
        project = job / "test.3mf"
        write_project(project, slots, heads, mode, spectrum)
        print(f"PrismFlow {number} {name}", flush=True)
        result = subprocess.run([str(binary), "--debug", "2", "--slice", "0", "--outputdir",
                                 str(job), str(project)], cwd=job, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        if result.returncode:
            raise RuntimeError(f"{name} exited {result.returncode}\n" +
                               result.stdout[-1500:].decode(errors="replace"))
        verify(job / "plate_1.gcode", slots, heads, mode)
    print(f"PrismFlow compatibility passed for {number} exports")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("slicer", type=Path)
    parser.add_argument("--keep", type=Path, help="New directory for offline firmware replay")
    args = parser.parse_args()
    binary = args.slicer.resolve(strict=True)
    subprocess.run([sys.executable, "-m", "unittest", "discover", "-s",
                    str(Path(__file__).resolve().parent)], check=True)
    if args.keep:
        args.keep.mkdir(parents=True)
        run(binary, args.keep.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="prismflow-") as directory:
            run(binary, Path(directory).resolve())
