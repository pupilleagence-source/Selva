# Script Blender (blender -b --factory-startup -P <script> -- <arguments>), pour préparer les modèles Fab de Selva.
# sword_split.py -- in.fbx out_dir
# Ã‰pÃ©e seule (lame, poignÃ©e) et Ã©pÃ©e rangÃ©e dans son fourreau (lame dÃ©calÃ©e de +28,1 cm en X).
import bpy, sys, re, mathutils, math, os
argv = sys.argv[sys.argv.index("--")+1:]
src, out = argv[0], argv[1]
SWORD = re.compile(r"^(Blade|Handle|Handle Attach|Protector)")

def load():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=src)

def join_export(objs, path):
    for o in list(bpy.data.objects):
        if o not in objs: bpy.data.objects.remove(o)
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs: o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM')
    bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active
    o.name = "Mesh"
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    print("JOINED", path, [m.name for m in o.data.materials])
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, mesh_smooth_type='FACE', bake_space_transform=False)
    return o

def render(path):
    objs = [o for o in bpy.data.objects if o.type == 'MESH']
    cs = [o.matrix_world @ mathutils.Vector(c) for o in objs for c in o.bound_box]
    mn = mathutils.Vector([min(c[i] for c in cs) for i in range(3)]); mx = mathutils.Vector([max(c[i] for c in cs) for i in range(3)])
    ctr = (mn + mx) / 2; size = max(mx - mn)
    cam = bpy.data.cameras.new("c"); cam.type = 'ORTHO'; cam.ortho_scale = size * 1.1
    co = bpy.data.objects.new("c", cam); bpy.context.scene.collection.objects.link(co)
    co.location = ctr + mathutils.Vector((0, 0, size * 3)); co.rotation_euler = (0, 0, 0)
    bpy.context.scene.camera = co
    s = bpy.context.scene; s.render.engine = 'BLENDER_WORKBENCH'; s.render.resolution_x = 500; s.render.resolution_y = 1000
    s.display.shading.light = 'STUDIO'; s.display.shading.color_type = 'MATERIAL'
    s.render.filepath = path; bpy.ops.render.render(write_still=True)

# 1) Ã©pÃ©e seule
load()
join_export([o for o in bpy.data.objects if o.type == 'MESH' and SWORD.search(o.name)], os.path.join(out, "TemplarSword_Blade.fbx"))
render(os.path.join(out, "TemplarSword_Blade.png"))
# 2) Ã©pÃ©e au fourreau
load()
for o in bpy.data.objects:
    if o.type == 'MESH' and SWORD.search(o.name) and o.parent is None:
        o.location = o.location + mathutils.Vector((0.281, 0, 0))
join_export([o for o in bpy.data.objects if o.type == 'MESH'], os.path.join(out, "TemplarSword_Sheathed.fbx"))
render(os.path.join(out, "TemplarSword_Sheathed.png"))

