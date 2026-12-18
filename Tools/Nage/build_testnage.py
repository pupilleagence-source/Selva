# Selva - construit /Game/Maps/L_TestNage : carte d'essai de la nage (bassin, berges, plage).
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin>/Tools/Nage/build_testnage.py" -unattended -nullrhi
# Copie de L_Sandbox (ciel, soleil, brume, regles du jeu) sans son terrain ni sa vegetation : un sol plat,
# le bassin d'essai (ASelvaSwimPool) devant le point de depart, et quelques reperes. Ne touche a aucune
# autre carte ni a aucun materiau d'eau.
import os

import unreal

MAP = "/Game/Maps/L_TestNage"
SRC_MAP = "/Game/Maps/L_Sandbox"
eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[Nage] " + str(m))


umap = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), "Maps", "L_TestNage.umap")
if os.path.exists(umap):
    os.remove(umap)
    log("ancienne carte effacee")
ok = eal.duplicate_asset(SRC_MAP, MAP)
log("copie de L_Sandbox : %s" % (ok is not None))
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()

removed = 0
kept = []
for a in ell.get_all_level_actors():
    n = a.get_name()
    cn = a.get_class().get_name()
    if n.startswith("SelvaTerrain") or n.startswith("SelvaScatter") or n.startswith("SelvaTree") or cn in (
            "StaticMeshActor", "Landscape", "TextRenderActor", "TargetPoint", "PointLight", "SpotLight", "DecalActor",
            "SelvaItemPickup", "SelvaWaterZone", "SelvaSwimPool", "NavMeshBoundsVolume", "SelvaRock", "SelvaBuildSite"):
        ell.destroy_actor(a)
        removed += 1
    elif cn == "PlayerStart":
        a.set_actor_location_and_rotation(unreal.Vector(-2600.0, -500.0, 120.0), unreal.Rotator(0.0, 0.0, 0.0), False, False)
        kept.append(cn)
    else:
        kept.append(cn)
log("%d acteurs retires, gardes : %s" % (removed, sorted(set(kept))))

cube = unreal.load_asset("/Engine/BasicShapes/Cube")
floor = ell.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, -50.0), unreal.Rotator(0.0, 0.0, 0.0))
smc = floor.get_component_by_class(unreal.StaticMeshComponent)
smc.set_static_mesh(cube)
floor.set_actor_scale3d(unreal.Vector(200.0, 200.0, 1.0))
mat = unreal.load_asset("/Engine/BasicShapes/BasicShapeMaterial")
if mat:
    smc.set_material(0, mat)
floor.set_actor_label("Sol")
floor.set_folder_path("Nage")

pool_class = unreal.load_class(None, "/Script/Selva.SelvaSwimPool")
pool = ell.spawn_actor_from_class(pool_class, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
pool.set_actor_label("Bassin")
pool.set_folder_path("Nage")
log("bassin pose : %s" % pool.get_name())

saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
