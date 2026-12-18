"""Applique les zones suivantes au niveau principal L_Ile : relief des zones et sous-niveaux.

POURQUOI CE SCRIPT : L_Ile.umap est un fichier binaire, il ne se fusionne pas. Les changements que la branche
feat/zones-suivantes fait dans L_Ile (Landscape reimporte, sous-niveaux ajoutes) sont donc jetables : apres la fusion avec
une branche qui a aussi modifie L_Ile (feat/zone-depart...), garder SA version de L_Ile.umap, puis relancer ce script.
Les zones elles-memes vivent dans leurs sous-niveaux (/Game/Maps/Zones/L_Ile_*), qui ne sont touches par personne d'autre.

Chaine complete (depuis le dossier du projet) :
  python -I Tools/Ile/gen_relief.py                       relief de l'ile (Tools/Ile/ile_heightmap.r16)
  python -I Tools/Zones/relief_zones.py                   + relief des zones (Tools/Zones/zones_heightmap.r16)
  python -I Tools/Zones/gen_foret_inondee.py              fiches des zones (gen_plateau_bunker1.py, gen_mission.py)
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script="<projet>/Tools/Zones/build_zone.py foret_inondee" -unattended -AllowCommandletRendering
     (une fois par zone : foret_inondee, plateau_bunker1, mission)
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script="<projet>/Tools/Zones/appliquer_zones_suivantes.py" -unattended -AllowCommandletRendering
Ce dernier : remplace le Landscape « Ile_Terrain » de L_Ile par zones_heightmap.r16 (memes materiaux, autres acteurs
intacts) et ajoute les sous-niveaux existants en chargement permanent. On peut le relancer autant de fois que voulu.
Puis le sol (M_IleSol) et l'ambiance (Tools/Ile/ambiance_ile.py) de la zone de depart sont appliques tels quels.
Si la zone de depart (feat/zone-depart) a ete fusionnee : relancer ensuite SES scripts qui posent des choses sur le
sol (build_depart.py), le relief au pied de la falaise ouest ayant un peu change (varzea).
"""
import json
import os

import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
D = os.path.join(PROJ, "Tools", "Zones")
MAP = "/Game/Maps/L_Ile"
SOUS = ["/Game/Maps/Zones/L_Ile_ForetInondee", "/Game/Maps/Zones/L_Ile_Plateau", "/Game/Maps/Zones/L_Ile_Mission"]
ell = unreal.EditorLevelLibrary
eal = unreal.EditorAssetLibrary


def log(m):
    unreal.log("[Zones] " + m)


meta = json.load(open(os.path.join(PROJ, "Tools", "Ile", "ile_meta.json"), encoding="utf-8"))
r16 = os.path.join(D, "zones_heightmap.r16")
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()

# ------------------------------------------------------------------ relief
mat = None
for a in ell.get_all_level_actors():
    if a.get_class().get_name() in ("Landscape", "LandscapeStreamingProxy") and a.get_actor_label() == "Ile_Terrain":
        mat = a.get_editor_property("landscape_material")
        ell.destroy_actor(a)
        log("ancien terrain retire")
# 9 dec. : sol de la zone de depart (M_IleSol, construit par Tools/Ile/build_depart.py et identique a celui de feat/zone-depart)
# sur toute l'ile : plus de sol vert uni (M_IleBrouillon) dans les zones suivantes, meme terre, litiere et herbe du pack
# M_IleSol_Zones (sol_zones.py) = M_IleSol construit par la meme fonction, sans le sable de plage dans les zones (varzea a 0 m)
for SOL in ("/Game/Ile/M_IleSol_Zones", "/Game/Ile/M_IleSol"):
    if eal.does_asset_exist(SOL):
        mat = eal.load_asset(SOL)
        log("materiau du sol : %s" % SOL)
        break
pos, sc = meta["position_cm"], meta["echelle_cm"]
land = unreal.SelvaEditorTools.create_landscape_from_raw16(
    world, r16, meta["nx"], meta["ny"], meta["quads_par_section"], meta["sections_par_composant"],
    unreal.Vector(pos[0], pos[1], pos[2]), unreal.Vector(sc[0], sc[1], sc[2]), mat, "Ile_Terrain")
log("terrain : %s" % (land.get_name() if land else "ECHEC"))
if land:
    land.set_folder_path("Ile")
    log("calques fusionnes : %s" % unreal.SelvaEditorTools.update_landscape_now(land))

# ------------------------------------------------------------------ sous-niveaux
deja = set()
for lv in unreal.EditorLevelUtils.get_levels(world):
    try:
        deja.add(str(lv.get_outer().get_path_name()).split(".")[0])
    except Exception:
        pass
log("niveaux deja charges : %s" % sorted(deja))
for s in SOUS:
    if not eal.does_asset_exist(s):
        log("sous-niveau absent (zone pas encore construite) : %s" % s)
        continue
    if s in deja:
        log("sous-niveau deja present : %s" % s)
        continue
    lv = unreal.EditorLevelUtils.add_level_to_world(world, s, unreal.LevelStreamingAlwaysLoaded)
    log("sous-niveau ajoute : %s -> %s" % (s, lv))
log("carte enregistree : %s" % unreal.EditorLoadingAndSavingUtils.save_map(world, MAP))

# ------------------------------------------------------------------ ambiance de la zone de depart
# soleil, ciel, brume et etalonnage : le script de la zone de depart lui-meme (Tools/Ile/ambiance_ile.py), pas une copie
amb = os.path.join(PROJ, "Tools", "Ile", "ambiance_ile.py")
if os.path.exists(amb):
    # seulement les acteurs du niveau principal : les volumes de post-traitement des zones (PP_Mission_Lumiere...) gardent les leurs
    def _acteurs_persistants():
        return [a for a in unreal.EditorLevelLibrary.get_all_level_actors() if a.get_path_name().startswith(MAP + ".")]
    src = open(amb, encoding="utf-8").read().replace("ell.get_all_level_actors()", "_acteurs_persistants()")
    exec(compile(src, amb, "exec"), {"__name__": "__main__", "_acteurs_persistants": _acteurs_persistants})
    log("ambiance de la zone de depart appliquee (%s)" % amb)
else:
    log("ambiance_ile.py absent : ambiance inchangee")
