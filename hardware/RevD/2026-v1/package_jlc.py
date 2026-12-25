"""Package the Stanchion 2026 v1 Fusion CAM export for a bare board. Python 3.9+."""

import argparse
import math
from pathlib import Path
import re
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

NAME = "Stanchion-2026-v1"
MOUNTS = {(2500, 2500), (2500, 47500), (67500, 2500), (67500, 47500)}
LAYERS = {"GTL": "copper_top", "GBL": "copper_bottom", "GTS": "soldermask_top",
          "GBS": "soldermask_bottom", "GTO": "silkscreen_top", "GBO": "silkscreen_bottom"}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def outline(data):
    """Remove only the four mounting circles duplicated in the NC drill data."""
    paths = re.split(r"(?=^X\d+Y\d+D02\*)", data, flags=re.M)
    require(len(paths) == 6, "Unexpected profile geometry")
    rectangle = "X0Y0D02*\nX700000Y0D01*\nX700000Y500000D01*\nX0Y500000D01*\nX0Y0D01*\n"
    require(paths[1] == rectangle, "Expected a closed 70 x 50 mm outline")
    centers = set()
    for path in paths[2:]:
        points = re.findall(r"X(\d+)Y(\d+)D0[12]\*", path)
        require(len(points) >= 12 and points[0] == points[-1], "Unrecognized cutout")
        for x, y in points:
            p = int(x) / 10, int(y) / 10
            center = min(MOUNTS, key=lambda c: math.dist(c, p))
            require(abs(math.dist(center, p) - 1350) < 2, "Unexpected mounting circle")
            centers.add(center)
    require(centers == MOUNTS, "Wrong hole centers")
    return paths[0] + rectangle + "M02*\n"


def drill_files(data):
    """Fusion Auto Drill avoids emitting the two slot paths in both files."""
    rows = [r for r in data.splitlines() if not r.startswith(";CreationDate")]
    require("METRIC,TZ,000.000" in rows and rows[-1] == "M30", "Check drill format")
    require("T1C2.700" in rows and "T6C0.800" in rows and "T7C0.350" in rows,
            "Check drill tools")
    start = rows.index("T1")
    slot_start, slot_end = rows.index("T6"), rows.index("T7")
    holes = {f"X{x}Y{y}" for x, y in MOUNTS}
    require(holes.issubset(rows[start:rows.index("T2")]), "Missing mounting hits")
    pth = [r for r in rows[:slot_start] if r not in holes]
    npth = [r for r in rows[:start] if not r.startswith("T") or r.startswith("T1C")]
    npth += ["T1", *sorted(holes), "M30"]
    require(sum(r.startswith("X") for r in pth) == 97, "Unexpected component drill count")
    # Keep Fusion's two routed slots. Omit the redundant move to each center.
    slots = rows[slot_start + 1:slot_end]
    require(len(slots) == 10, "Recheck XT60 retention slots")
    pth.append("T6")
    seen = set()
    for i in (0, 5):
        path = slots[i:i + 5]
        y = path[0].split("Y")[-1]
        require(path == [f"G00X63960Y{y}", "M15", f"G01X65160Y{y}", "M16",
                         f"X64560Y{y}"], "Changed slot geometry")
        seen.add(y)
        pth.extend(path[:4])
    require(seen == {"29350", "42850"}, "Wrong slot position")
    require(rows[slot_end:] == ["T7", "G05", "X15900Y25140", "M30"], "Check via")
    pth.extend(rows[slot_end:])
    return "\n".join(pth) + "\n", "\n".join(npth) + "\n"


def clear_ink(legend, mask):
    """Subtract top mask openings plus 0.16 mm from ink only, using RS-274X clear polarity."""
    require("G36*" not in mask and "%LPC*%" not in mask, "Expected flashed/stroked mask")
    definitions, strokes = [], []
    for row in mask.splitlines():
        m = re.fullmatch(r"%ADD(\d+)([CR]),([0-9.X]+)\*%", row)
        if m:
            size = "X".join(f"{float(v) + 0.32:.6f}" for v in m[3].split("X"))
            definitions.append(f"%ADD{int(m[1])+50}{m[2]},{size}*%")
        elif re.fullmatch(r"D\d+\*", row):
            strokes.append(f"D{int(row[1:-1])+50}*")
        elif row.startswith("X"):
            strokes.append(row)
    require(len(definitions) == 13 and len(strokes) > 100, "Unexpected top mask")
    require(legend.endswith("M02*") and "%ADD6" not in legend, "Unexpected legend format")
    legend = legend.replace("G04 Define Apertures*", "\n".join(definitions))
    return legend[:-4] + "%LPC*%\nG01*\n" + "\n".join(strokes) + "\n%LPD*%\nM02*\n"


def package(folder, dest):
    def read(name):
        matches = list(folder.rglob(name))
        require(len(matches) == 1, f"Expected exactly one {name}")
        return matches[0].read_text(encoding="ascii").strip()

    layers = {"." + ext: read(stem + ".gbr") for ext, stem in LAYERS.items()}
    profile = read("profile.gbr")
    for data in [profile, *layers.values()]:
        require("%MOMM*%" in data and "%FSLAX34Y34*%" in data and "D01*" in data,
                "Missing layer data or unexpected Gerber units")
    layers[".GKO"] = outline(profile)
    layers["-PTH.XLN"], layers["-NPTH.XLN"] = drill_files(read("drill_1_16.xln"))
    layers[".GTO"] = clear_ink(layers[".GTO"], layers[".GTS"])
    with ZipFile(dest, "x") as z:
        for suffix, data in sorted(layers.items()):
            info = ZipInfo(NAME + suffix)
            info.external_attr = 0o100644 << 16
            z.writestr(info, data.rstrip() + "\n", compress_type=ZIP_DEFLATED)
    print(f"Wrote {dest} with {len(layers)} files. Inspect both sides and the plated slots.")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path, help="Fresh output folder from Stanchion-2L.cam")
    cli.add_argument("zip", type=Path, help="New ZIP path")
    args = cli.parse_args()
    package(args.folder, args.zip)
