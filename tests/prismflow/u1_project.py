"""Small, self-contained U1 projects for the release slicer. No user presets."""
import json
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

PROFILES = Path(__file__).resolve().parents[2] / "resources/profiles/Snapmaker"
DEFAULT = (1, 2, 3, 4)
HEADS = tuple(h for h in DEFAULT for _ in range(4))
MIRROR = HEADS[::-1]
PRINTER = "Snapmaker U1 (0.4 nozzle)"


def preset(kind, name):
    path = PROFILES / kind / (name + ".json")
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    parent = data.pop("inherits", None)
    for key in ("type", "setting_id", "name", "from", "instantiation", "compatible_printers"):
        data.pop(key, None)
    return {**(preset(kind, parent) if parent else {}), **data}


def configuration(heads, mode, spectrum):
    printer = preset("machine", PRINTER)
    process = printer["default_print_profile"]
    count = len(heads)
    settings = {**printer, **preset("process", process)}
    settings.update(
        printer_settings_id=PRINTER, print_settings_id=process, version="02.05.01.52",
        filament_map_mode="Manual", filament_map=list(map(str, heads)),
        filament_printable=["15"] * count, filament_type=["PLA"] * count,
        filament_settings_id=["Generic PLA @System"] * count, filament_ids=["OGFL99"] * count,
        filament_colour=[f"#{(i + 1) * 0x0F2317:06X}" for i in range(count)],
        nozzle_temperature=["220"] * count, nozzle_temperature_initial_layer=["220"] * count,
        flush_volumes_matrix=["0" if i == j else "200" for i in range(count) for j in range(count)],
        flush_volumes_vector=["100"] * (2 * count), flush_multiplier=["1"] * 4,
        wipe_tower_type="type3", enable_prime_tower="1", wipe_tower_x=["25"], wipe_tower_y=["28"],
        rainbow_print_mode=mode, enable_rainbow16="0" if mode == "normal" else "1",
        rainbow16_full_spectrum_mode="2.0", rainbow16_full_spectrum_recipes="",
    )
    if spectrum:
        recipe = "|".join(f"{slot}:1" for slot in spectrum)
        settings["rainbow16_full_spectrum_recipes"] = "u1,e1,d0,m1,w0,n434d59,p23333333333333,c" + recipe
    settings.update(
        extruder_type=["Direct Drive"] * 4, extruder_variant_list=["Direct Drive Standard"] * 4,
        nozzle_volume_type=["Standard"] * 4, default_nozzle_volume_type=["Standard"] * 4,
        printer_extruder_id=["1", "2", "3", "4"], printer_extruder_variant=["Direct Drive Standard"] * 4,
        filament_extruder_variant=["Direct Drive Standard"] * count,
    )
    settings["flush_volumes_matrix"] *= 4
    settings["filament_self_index"] = [str(i + 1) for i in range(count)]
    pla = json.loads(Path(__file__).with_name("pla.json").read_text(encoding="utf-8"))
    settings.update({key: [value] * count for key, value in pla.items()})
    return settings


def model(slots, spectrum):
    # A 20 x 20 x 4 mm box. Paint either physical slots or the first virtual recipe.
    vertices = "".join(f'<vertex x="{x}" y="{y}" z="{z}"/>' for z in (-2, 2)
                       for x, y in ((-10, -10), (10, -10), (10, 10), (-10, 10)))
    faces = ("021", "032", "456", "467", "015", "054", "126", "165", "237", "276", "304", "347")
    palette = ["4", "8"] + [f"{i:X}C" for i in range(14)]
    triangles = []
    for i, (a, b, c) in enumerate(faces):
        color = "EC" if spectrum else palette[slots[i % len(slots)] - 1]
        paint = f' paint_color="{color}"' if spectrum or len(slots) > 1 else ""
        triangles.append(f'<triangle v1="{a}" v2="{b}" v3="{c}"{paint}/>')
    return f"""<model unit="millimeter" xml:lang="en-US"
 xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"
 xmlns:BambuStudio="http://schemas.bambulab.com/package/2021">
 <metadata name="Application">BambuStudio-02.05.01.52</metadata>
 <metadata name="OrcaSlicer">2.4.0-dev</metadata>
 <metadata name="BambuStudio:3mfVersion">1</metadata>
 <resources><object id="2" type="model"><mesh><vertices>{vertices}</vertices>
 <triangles>{''.join(triangles)}</triangles></mesh></object></resources>
 <build><item objectid="2" transform="1 0 0 0 1 0 0 0 1 130 130 2"/></build></model>"""


def write_project(path, slots, heads=HEADS, mode="rainbow16", spectrum=False):
    settings = configuration(heads, mode, slots if spectrum else ())
    with ZipFile(path, "w", ZIP_DEFLATED) as out:
        out.writestr("[Content_Types].xml", """<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
 <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
 <Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>""")
        out.writestr("_rels/.rels", """<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
 <Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>""")
        out.writestr("3D/3dmodel.model", model(slots, spectrum))
        out.writestr("Metadata/project_settings.config", json.dumps(settings))
        out.writestr("Metadata/model_settings.config", f"""<config>
 <object id="2"><metadata key="name" value="Coupon"/><metadata key="extruder" value="{1 if spectrum else slots[0]}"/></object>
 <plate><metadata key="filament_map_mode" value="Manual"/>
 <metadata key="filament_maps" value="{' '.join(map(str, heads))}"/><metadata key="plater_id" value="1"/>
 <model_instance><metadata key="object_id" value="2"/><metadata key="instance_id" value="0"/></model_instance></plate></config>""")
