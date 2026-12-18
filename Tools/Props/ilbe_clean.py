# Script Blender (blender -b --factory-startup -P <script> -- <arguments>), pour préparer les modèles Fab de Selva.
# Sac USMC ILBE : garde le scan détaillé (Object_4), retire le sol scanné sous <coupe> mètres.
# usage : ilbe_clean.py -- scene.gltf out.fbx apercu.png 0.12
import bpy, sys, mathutils, math, bmesh
argv = sys.argv[sys.argv.index("--")+1:]
cut = float(argv[3])
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=argv[0])
for o in list(bpy.data.objects):
    if o.type=='MESH' and o.name!='Object_4': bpy.data.objects.remove(o)
o=bpy.data.objects['Object_4']
bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active=o
bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM')
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
bm=bmesh.new(); bm.from_mesh(o.data)
dead=[f for f in bm.faces if f.calc_center_median().z < cut]
bmesh.ops.delete(bm, geom=dead, context='FACES')
bm.to_mesh(o.data); bm.free()
print("CUT", len(dead))
o.name="ILBE"
bpy.ops.export_scene.fbx(filepath=argv[1], use_selection=True, mesh_smooth_type='FACE', bake_space_transform=False)
for ob in list(bpy.data.objects):
    if ob.type!='MESH': bpy.data.objects.remove(ob)
cs=[o.matrix_world @ mathutils.Vector(c) for c in o.bound_box]
mn=mathutils.Vector([min(c[i] for c in cs) for i in range(3)]); mx=mathutils.Vector([max(c[i] for c in cs) for i in range(3)])
print("BOUNDS", [round(v*100,1) for v in mn], [round(v*100,1) for v in mx])
ctr=(mn+mx)/2; size=max(mx-mn)
cam=bpy.data.cameras.new("c"); cam.type='ORTHO'; cam.ortho_scale=size*1.15
co=bpy.data.objects.new("c",cam); bpy.context.scene.collection.objects.link(co)
co.location=ctr+mathutils.Vector((size*3,-size*1.5,size)); 
d=(ctr-co.location); co.rotation_euler=d.to_track_quat('-Z','Y').to_euler()
bpy.context.scene.camera=co
s=bpy.context.scene; s.render.engine='BLENDER_WORKBENCH'; s.render.resolution_x=900; s.render.resolution_y=900
s.display.shading.light='FLAT'; s.display.shading.color_type='TEXTURE'
s.render.filepath=argv[2]; bpy.ops.render.render(write_still=True)

