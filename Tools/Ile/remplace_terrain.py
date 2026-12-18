"""Remplace le Landscape "Ile_Terrain" de L_Ile par celui du relief courant (ile_heightmap.r16, apres gen_relief.py),
sans toucher aux autres acteurs de la carte. A lancer avant build_depart.py, en commandlet :
UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=Tools/Ile/remplace_terrain.py -unattended -AllowCommandletRendering"""
import json
import os

import unreal

D = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Tools", "Ile")
MAP = "/Game/Maps/L_Ile"
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[Terrain] " + m)


meta = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
mat = None
for a in ell.get_all_level_actors():
    if a.get_class().get_name() in ("Landscape", "LandscapeStreamingProxy") and a.get_actor_label() == "Ile_Terrain":
        mat = a.get_editor_property("landscape_material")
        ell.destroy_actor(a)
        log("ancien terrain retire")
pos, sc = meta["position_cm"], meta["echelle_cm"]
land = unreal.SelvaEditorTools.create_landscape_from_raw16(
    world, os.path.join(D, "ile_heightmap.r16"), meta["nx"], meta["ny"], meta["quads_par_section"], meta["sections_par_composant"],
    unreal.Vector(pos[0], pos[1], pos[2]), unreal.Vector(sc[0], sc[1], sc[2]), mat, "Ile_Terrain")
log("terrain : %s" % (land.get_name() if land else "ECHEC"))
if land:
    land.set_folder_path("Ile")
    log("a jour : %s" % unreal.SelvaEditorTools.update_landscape_now(land))
    log("carte enregistree : %s" % unreal.EditorLoadingAndSavingUtils.save_map(world, MAP))
