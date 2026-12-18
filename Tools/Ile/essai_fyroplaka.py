"""Rochers de Fyroplaka (Fab, 70 Water, propose par Hugo le 9 dec.) decoupes de leur plaque de sable (gen_fyroplaka.py)
et poses le long de l'eau sur la plage d'arrivee.
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script=Tools/Ile/essai_fyroplaka.py -unattended -AllowCommandletRendering"""
import json
import os
import random
import sys

import unreal

D = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, D)
import cirque_depart  # noqa: E402

MAP = "/Game/Maps/L_Ile"
SRC = "/Game/Fab/Rocks_on_the_beach_of_Fyroplaka/rocks_on_the_beach_of_fyroplaka/StaticMeshes/rocks_on_the_beach_of_fyroplaka"
OUT = "/Game/Ile/Plage"
ell, eal = unreal.EditorLevelLibrary, unreal.EditorAssetLibrary
V = unreal.Vector


def log(m):
    unreal.log("[Fyro] " + m)


ell.load_level(MAP)
world = ell.get_editor_world()
n = 0
for a in ell.get_all_level_actors():
    lab = a.get_actor_label()
    if lab.startswith("Essai_Fyro") or lab.startswith("Plage_Fyro"):
        ell.destroy_actor(a)
        n += 1
mat = eal.load_asset(SRC).static_materials[0].material_interface
meshes = []
for i, r in enumerate(json.load(open(os.path.join(D, "fyroplaka_rochers.json")))):
    nom = "SM_Plage_Fyro_%d" % i
    m = unreal.SelvaEditorTools.create_static_mesh_asset(
        OUT, nom, [V(*p) for p in r["v"]], [k for f in r["f"] for k in f], [unreal.Vector2D(u, v) for u, v in r["uv"]],
        [unreal.LinearColor(1, 1, 1, 1)] * len(r["v"]), [V(*q) for q in r["n"]], mat, True)
    eal.save_asset(OUT + "/" + nom)
    meshes.append(m)
log("anciens %d ; %d rochers decoupes, matiere %s" % (n, len(meshes), mat.get_path_name()))
rnd = random.Random(19)
pose = 0
for k in range(400):
    if pose >= 16 or not meshes:
        break
    x, y = rnd.uniform(256300, 259600), rnd.uniform(107000, 109000)
    z = cirque_depart.sol(world, x, y, 300.0)
    if z is None or not (-70.0 < z < 45.0):                 # le long de l'eau : du sable mouille aux premiers decimetres d'eau
        continue
    sc = rnd.choice((1.3, 1.6, 2.0, 2.0, 2.6, 3.2))
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(x, y, z - 4.5 * sc), unreal.Rotator(rnd.uniform(-4, 4), rnd.uniform(-4, 4), rnd.uniform(0, 360)))
    a.static_mesh_component.set_static_mesh(meshes[pose % len(meshes)])
    a.set_actor_scale3d(V(sc, sc, sc * rnd.uniform(0.9, 1.25)))
    a.set_actor_label("Plage_Fyro_%d" % pose)
    a.set_folder_path("Depart/Plage")
    pose += 1
log("poses : %d ; carte enregistree : %s" % (pose, ell.save_current_level()))
