# Selva - outil d'import automatique : lecture d'un fichier 3D dans Blender (sans fenetre).
#   blender -b --factory-startup --python blender_inspecter.py -- <fichier> <rapport.json> [<fbx_prepare>]
# Ecrit dans <rapport.json> ce que contient le fichier : maillages, squelette (noms des os), animations, taille.
# Si <fbx_prepare> est donne, ecrit aussi un FBX que l'import Unreal sait lire :
#   - fichier .blend : export FBX de la scene ;
#   - animation seule (squelette sans maillage) : on ajoute un minuscule maillage invisible lie a chaque os,
#     sinon Unreal ne sait pas creer le squelette.
import bpy
import json
import os
import sys

args = sys.argv[sys.argv.index("--") + 1:]
src, out_json = args[0], args[1]
prep = args[2] if len(args) > 2 else ""
res = {"ok": False, "erreur": "", "maillages": 0, "sommets": 0, "maillages_lies": 0, "squelette": False,
       "os": [], "animations": [], "taille_m": [0, 0, 0], "fbx_prepare": ""}


def finish():
    with open(out_json, "w", encoding="utf-8") as f:
        json.dump(res, f, ensure_ascii=False, indent=1)


try:
    ext = os.path.splitext(src)[1].lower()
    if ext == ".blend":
        bpy.ops.wm.open_mainfile(filepath=src)
    else:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        if ext == ".fbx":
            bpy.ops.import_scene.fbx(filepath=src)
        elif ext in (".glb", ".gltf"):
            bpy.ops.import_scene.gltf(filepath=src)
        elif ext == ".obj":
            bpy.ops.wm.obj_import(filepath=src)
        else:
            raise RuntimeError("format non lu par Blender : " + ext)
    sc = bpy.context.scene
    meshes = [o for o in sc.objects if o.type == 'MESH']
    arms = [o for o in sc.objects if o.type == 'ARMATURE']
    res["maillages"] = len(meshes)
    res["sommets"] = sum(len(o.data.vertices) for o in meshes)
    res["maillages_lies"] = sum(1 for o in meshes if any(m.type == 'ARMATURE' for m in o.modifiers) or (o.parent and o.parent.type == 'ARMATURE' and o.vertex_groups))
    if arms:
        res["squelette"] = True
        bones = []
        for a in arms:
            bones += [b.name for b in a.data.bones]
        res["os"] = bones
    fps = sc.render.fps / (sc.render.fps_base or 1)
    # Blender cree une action par objet anime et par prise (« objet|prise|calque ») : on compte les prises,
    # pas les actions (un paquet de 50 prises sur 25 objets donnait 1250 « animations »).
    prises = {}
    for act in bpy.data.actions:
        fr = act.frame_range
        if fr[1] - fr[0] < 1:
            continue
        parts = act.name.split("|")
        nom = parts[1] if len(parts) >= 3 else act.name
        if nom not in prises or fr[1] - fr[0] > prises[nom][1] - prises[nom][0]:
            prises[nom] = fr
    for nom, fr in prises.items():
        res["animations"].append({"nom": nom, "images": int(round(fr[1] - fr[0])) + 1, "ips": fps,
                                  "duree_s": round((fr[1] - fr[0]) / fps, 2)})
    # taille en metres (boite englobante de tous les maillages, pose de repos)
    import mathutils
    lo = [1e18] * 3
    hi = [-1e18] * 3
    for o in meshes:
        for c in o.bound_box:
            w = o.matrix_world @ mathutils.Vector(c)
            for i in range(3):
                lo[i] = min(lo[i], w[i])
                hi[i] = max(hi[i], w[i])
    if meshes:
        res["taille_m"] = [round(hi[i] - lo[i], 4) for i in range(3)]
    elif arms:  # squelette seul : taille du squelette
        for a in arms:
            for b in a.data.bones:
                for p in (b.head_local, b.tail_local):
                    w = a.matrix_world @ p
                    for i in range(3):
                        lo[i] = min(lo[i], w[i])
                        hi[i] = max(hi[i], w[i])
        res["taille_m"] = [round(hi[i] - lo[i], 4) for i in range(3)]

    if prep:
        if arms and not meshes:
            # minuscule triangle par os, lie a cet os (invisible en pratique, supprime ensuite cote Unreal)
            import bmesh
            a = arms[0]
            me = bpy.data.meshes.new("SelvaPorteur")
            ob = bpy.data.objects.new("SelvaPorteur", me)
            sc.collection.objects.link(ob)
            bm = bmesh.new()
            groups = []
            for b in a.data.bones:
                h = a.matrix_world @ b.head_local
                vs = [bm.verts.new(h), bm.verts.new(h + mathutils.Vector((0.001, 0, 0))), bm.verts.new(h + mathutils.Vector((0, 0.001, 0)))]
                bm.faces.new(vs)
                groups.append((b.name, len(bm.verts) - 3))
            bm.to_mesh(me)
            bm.free()
            for name, start in groups:
                vg = ob.vertex_groups.new(name=name)
                vg.add([start, start + 1, start + 2], 1.0, 'REPLACE')
            mod = ob.modifiers.new("Armature", 'ARMATURE')
            mod.object = a
            ob.parent = a
            res["porteur_ajoute"] = True
        # plage d'images = celle des animations (sinon Blender exporte 250 images)
        rngs = [act.frame_range for act in bpy.data.actions if act.frame_range[1] - act.frame_range[0] >= 1]
        if rngs:
            sc.frame_start = int(min(r[0] for r in rngs))
            sc.frame_end = int(round(max(r[1] for r in rngs)))
        bpy.ops.export_scene.fbx(filepath=prep, add_leaf_bones=False, bake_anim=True, bake_anim_use_all_actions=False,
                                 bake_anim_use_nla_strips=False, use_selection=False)
        res["fbx_prepare"] = prep
    res["ok"] = True
except Exception as ex:
    res["erreur"] = str(ex)
finish()
