# Script Blender (blender -b --factory-startup -P <script> -- <arguments>), pour préparer les modèles Fab de Selva.
# Assemble les pièces choisies d'un kit modulaire (M4, pistolet 9 mm) en un seul maillage.
# export.py -- in.fbx out.fbx regex
import bpy, sys, re
argv = sys.argv[sys.argv.index("--")+1:]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=argv[0])
rx = re.compile(argv[2])
sel = [o for o in bpy.data.objects if o.type=='MESH' and rx.search(o.name)]
for o in list(bpy.data.objects):
    if o not in sel: bpy.data.objects.remove(o)
bpy.ops.object.select_all(action='DESELECT')
for o in sel: o.select_set(True)
bpy.context.view_layer.objects.active = sel[0]
bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM')
bpy.ops.object.join()
o = bpy.context.view_layer.objects.active
o.name = "Mesh"
bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
print("JOINED", len(sel), [m.name for m in o.data.materials])
bpy.ops.export_scene.fbx(filepath=argv[1], use_selection=True, mesh_smooth_type='FACE', bake_space_transform=False)

