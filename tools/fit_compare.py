# Side-by-side pictures of what `ubeconv-cli fitcheck` wrote: the 3BA original, today's fit, the field fit, the field fit
# with the preset; whole figure front and back, and the armor. Needs Blender with PyNifly. Not part of the mod.
#   blender -b --python tools/fit_compare.py -- <fitcheck folder> <picture folder> [<n> ...]
# The body is a plain dark figure: skin that comes through shows as a dark spot on the armor.
import os, sys
import bpy, mathutils
import numpy as np
from io_scene_nifly.pyn.pynifly import NifFile

COLUMNS = [("original", "3BA original"), ("fast", "Fast (today)"), ("field", "Field"), ("field_preset", "Field + preset")]
W, H = 520, 640
SKIN = (0.05, 0.05, 0.07, 1)
CLOTH = [(0.55, 0.65, 0.85, 1), (0.85, 0.75, 0.45, 1), (0.55, 0.8, 0.6, 1), (0.85, 0.6, 0.65, 1), (0.7, 0.65, 0.9, 1)]


def is_skin(shape):
    diffuse = (shape.textures.get("Diffuse") or "").lower().replace("/", "\\")
    return "!ube\\body" in diffuse or any(k in diffuse for k in ("femalebody", "femalehands", "femalefeet"))


def load(nif, armor):
    """Imports one file, colors it and returns the armor's bounding box. `armor`: shape names to show, None for all."""
    bpy.ops.wm.read_homefile(use_empty=True)
    bpy.ops.import_scene.pynifly(filepath=nif, import_tris=False, import_collisions=False)
    shapes = {s.name: s for s in NifFile(nif).shapes}
    lo, hi, i, shown = [1e9] * 3, [-1e9] * 3, 0, []
    scene = bpy.context.scene
    two_sided = False
    for o in [o for o in scene.objects if o.type == "MESH"]:
        name = o.name if o.name in shapes else o.name.rsplit(".", 1)[0]
        s = shapes.get(name)
        skin = s is not None and is_skin(s)
        o.hide_render = s is None or bool(s.flags & 1) or not (s.textures.get("Diffuse")) or not (skin or armor is None or name in armor)
        o.data.materials.clear()
        o.color = SKIN if skin else CLOTH[i % len(CLOTH)]
        if skin or o.hide_render:
            continue
        i += 1
        shown.append(name)
        two_sided |= bool(s.shader.properties.Shader_Flags_2 & 0x10)
        for v in o.data.vertices:
            p = o.matrix_world @ v.co
            lo, hi = [min(a, b) for a, b in zip(lo, p)], [max(a, b) for a, b in zip(hi, p)]
    # Like the game: the inside of single-sided cloth is not drawn (Workbench can only choose for all).
    scene.display.shading.show_backface_culling = not two_sided
    return lo, hi, shown


def shot(path, label, target, scale, back=False):
    s = bpy.context.scene
    s.render.engine = "BLENDER_WORKBENCH"
    s.display.shading.light, s.display.shading.color_type = "STUDIO", "OBJECT"
    s.render.resolution_x, s.render.resolution_y = W, H
    s.world = s.world or bpy.data.worlds.new("W")
    s.world.color = (0.8, 0.8, 0.8)
    for k in ("date", "time", "render_time", "frame", "frame_range", "scene", "camera", "filename", "memory", "hostname", "lens", "marker", "sequencer_strip"):
        if hasattr(s.render, "use_stamp_" + k):
            setattr(s.render, "use_stamp_" + k, False)
    s.render.use_stamp, s.render.use_stamp_note, s.render.stamp_note_text = True, True, label
    s.render.stamp_font_size = 22
    s.render.stamp_foreground, s.render.stamp_background = (0, 0, 0, 1), (1, 1, 1, 1)
    s.view_settings.view_transform = "Standard"
    if not s.camera:
        s.camera = bpy.data.objects.new("C", bpy.data.cameras.new("C"))
        s.collection.objects.link(s.camera)
    cam = s.camera
    cam.data.type, cam.data.ortho_scale = "ORTHO", scale
    cam.location = target + mathutils.Vector((0, -200 if back else 200, 0))
    cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
    s.render.filepath = path
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(path)
    px = np.array(img.pixels[:], dtype=np.float32).reshape(H, W, 4)
    os.remove(path)
    return px


def sheet(folder, out, n):
    names = load(os.path.join(folder, f"{n}_fast.nif"), None)[2]
    columns = []
    for kind, label in COLUMNS:
        nif = os.path.join(folder, f"{n}_{kind}.nif")
        tmp = os.path.join(out, f"{n}_{kind}.tmp.png")
        try:
            lo, hi, shown = load(nif, names)
            whole = mathutils.Vector((0, 0, 62))
            middle = mathutils.Vector([(a + b) / 2 for a, b in zip(lo, hi)])
            # Never closer than half a figure.
            size = max(60.0, 1.1 * (hi[2] - lo[2]), 1.1 * (hi[0] - lo[0]) * H / W)
            columns.append(np.concatenate([shot(tmp, label + ", armor", middle, size),
                                           shot(tmp, label + ", back", whole, 135, True),
                                           shot(tmp, label, whole, 135)]))  # Blender's rows go bottom up
        except Exception as e:
            print("SKIPPED", nif, e)
            columns.append(np.full((3 * H, W, 4), 0.5, dtype=np.float32))
    px = np.concatenate(columns, axis=1)
    img = bpy.data.images.new("sheet", px.shape[1], px.shape[0])
    img.pixels = px.ravel()
    img.filepath_raw, img.file_format = os.path.join(out, f"{n}.png"), "PNG"
    img.save()
    print("SHEET", img.filepath_raw)


folder, out, *only = sys.argv[sys.argv.index("--") + 1:]
folder, out = os.path.abspath(folder), os.path.abspath(out)
os.makedirs(out, exist_ok=True)
for n in only or sorted({f.split("_")[0] for f in os.listdir(folder) if f.endswith("_fast.nif")}, key=int):
    sheet(folder, out, n)
