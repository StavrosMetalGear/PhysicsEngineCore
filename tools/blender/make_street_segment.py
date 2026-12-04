"""Generate the Phase 23 Milestone M1 street segment (Blender Python).

Run headless from the repository root, for example in Git Bash:

    "/d/Development/Blender/blender-5.2.2-windows-x64/blender.exe" --background --factory-startup \
        --python tools/blender/make_street_segment.py -- --output-dir assets/street

Writes <output-dir>/street_segment.blend and <output-dir>/street_segment.glb.
The export convention is documented in assets/street/README.md.

Geometry is specified in world / glTF coordinates (Y-up, right-handed, meters). Blender is Z-up;
world (x, y, z) = Blender (x, z, -y), and the glTF exporter's +Y Up option performs that
conversion on export.
"""

import argparse
import os
import sys

import bpy

# name -> (world minimum, world maximum, wireframe display)
BOXES = [
    ("Road", (-10.0, 0.0, -3.0), (10.0, 1.0, 3.0), False),
    ("Building", (-6.0, 0.0, -11.0), (0.0, 8.0, -5.0), False),
    ("COL_Road", (-10.0, 0.0, -3.0), (10.0, 1.0, 3.0), True),
    ("COL_Building", (-6.0, 0.0, -11.0), (0.0, 8.0, -5.0), True),
]


def parse_arguments():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(description="Generate the M1 street segment assets.")
    parser.add_argument("--output-dir", required=True, help="directory for street_segment.blend/.glb")
    return parser.parse_args(argv)


def world_to_blender(x, y, z):
    """World (x, y, z) = Blender (x, z, -y), so Blender = (x, -z, y)."""
    return (x, -z, y)


def add_box(name, world_min, world_max, wire):
    center = [(lo + hi) * 0.5 for lo, hi in zip(world_min, world_max)]
    half = [(hi - lo) * 0.5 for lo, hi in zip(world_min, world_max)]
    # Half extents along Blender axes: Blender X = world X, Blender Y = world Z, Blender Z = world Y.
    hx, hy, hz = half[0], half[2], half[1]
    vertices = [
        (-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
        (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz),
    ]
    faces = [
        (0, 3, 2, 1),  # bottom (-Z)
        (4, 5, 6, 7),  # top (+Z)
        (0, 1, 5, 4),  # -Y
        (1, 2, 6, 5),  # +X
        (2, 3, 7, 6),  # +Y
        (3, 0, 4, 7),  # -X
    ]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    obj.location = world_to_blender(*center)
    obj.rotation_mode = "XYZ"
    obj.rotation_euler = (0.0, 0.0, 0.0)
    obj.scale = (1.0, 1.0, 1.0)
    if wire:
        obj.display_type = "WIRE"
    bpy.context.scene.collection.objects.link(obj)
    return obj


def main():
    args = parse_arguments()
    output_dir = os.path.abspath(args.output_dir)
    os.makedirs(output_dir, exist_ok=True)
    blend_path = os.path.join(output_dir, "street_segment.blend")
    glb_path = os.path.join(output_dir, "street_segment.glb")

    # Start from an empty factory scene so user preferences and the default cube/camera/light
    # do not affect the output.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0  # no .blend1 backup files

    scene = bpy.context.scene
    scene.name = "StreetSegment"
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0

    for name, world_min, world_max, wire in BOXES:
        add_box(name, world_min, world_max, wire)

    bpy.ops.wm.save_as_mainfile(filepath=blend_path)

    bpy.ops.export_scene.gltf(
        filepath=glb_path,
        export_format="GLB",
        export_yup=True,
        use_selection=False,
        export_animations=False,
        export_cameras=False,
        export_lights=False,
    )
    print("street segment written:", blend_path, glb_path)


if __name__ == "__main__":
    main()
