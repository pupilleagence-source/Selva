"""Pousse procedurale de la zone de depart avec les generateurs du Rain Forest Pack (comme ses cartes de demo).
A lancer en commandlet APRES build_depart.py (la simulation pousse sur le Landscape et les maillages poses) :
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script=Tools/Ile/pfs_depart.py -unattended -AllowCommandletRendering
Etapes : retire le feuillage precedent, leve le filtre par couches de Landscape des types du pack (en memoire seulement, les
actifs du pack ne sont pas enregistres : notre sol n'a pas ces couches), pose 4 volumes sur l'emprise de la zone, simule,
puis trie les instances d'apres depart_pfs_grid.bin (gen_pfs_grid.py) : rien sur les sentiers, les plages, l'eau, les places.
Ensuite, lancer enfonce_arbres.py (racines dans la terre selon la pente), puis ambiance_ile.py."""
import json
import os

import unreal

D = os.path.dirname(os.path.abspath(__file__))
G = json.load(open(os.path.join(D, "depart_pfs_grid.json"), encoding="utf-8"))
eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
ST = unreal.SelvaEditorTools
MAP = "/Game/Maps/L_Ile"
PFS = "/Game/RainforestPack/Procedural/"
FT_DIR = PFS + "FoliageType"


def log(m):
    unreal.log("[PFS] " + m)


ell.load_level(MAP)
world = ell.get_editor_world()

# --- feuillage precedent et anciens volumes
n = ST.clear_all_foliage(world)
log("feuillage precedent retire : %d instances" % n)
for a in ell.get_all_level_actors():
    if isinstance(a, unreal.ProceduralFoliageVolume):
        ell.destroy_actor(a)

# --- types du pack : plus de filtre par couches du Landscape (en memoire)
TYPES = {}
for p in eal.list_assets(FT_DIR, recursive=True):
    t = eal.load_asset(p)
    if isinstance(t, unreal.FoliageType):
        t.set_editor_property("landscape_layers", [])
        if t.get_name().lower().startswith(("ft_rock", "ft_stone")) and "cliff" not in t.get_name().lower():
            # 8 dec. : Hugo voit moins de rochers que dans les demos : densite x1,5 (en memoire seulement, l actif n est pas enregistre)
            t.set_editor_property("density", t.get_editor_property("density") * 1.5)
        TYPES[t.get_name()] = t
log("types du pack : %d, filtre de couches leve" % len(TYPES))

# --- volumes sur l'emprise de la zone
c, e = G["centre_cm"], G["demi_cm"]
vols = []
for name in ("PFS_LargeTrees", "PFS_MediumTrees", "PFS_Reeds", "PFS_Rocks_Plants"):
    sp = eal.load_asset(PFS + name)
    v = ST.spawn_procedural_foliage_volume(world, unreal.Vector(c[0], c[1], c[2]), unreal.Vector(e[0], e[1], e[2]), sp, "Depart_" + name, "Depart/PFS")
    o, bx = v.get_actor_bounds(False)
    log("volume %s : centre (%.0f, %.0f, %.0f) m, demi-taille (%.0f, %.0f, %.0f) m" % (name, o.x / 100, o.y / 100, o.z / 100, bx.x / 100, bx.y / 100, bx.z / 100))
    vols.append(v)

# --- simulation (celle de l'editeur : bouton Resimulate)
unreal.ProceduralFoliageEditorLibrary.resimulate_procedural_foliage_volumes(vols)
total = 0
for a in ell.get_all_level_actors():
    if isinstance(a, unreal.InstancedFoliageActor):
        for comp in a.get_components_by_class(unreal.FoliageInstancedStaticMeshComponent):
            total += comp.get_instance_count()
log("simulation : %d instances posees" % total)

# --- tri par biome : bit demande par type (voir gen_pfs_grid.py)
TREE, FIELD, GROUND, REED, ROCK, HANG, TREE_FLAT, TREE_MID, NONE = 0, 1, 2, 3, 4, 5, 6, 7, -1
bits = {}
for nm in TYPES:
    n_ = nm.lower()
    if "hanging" in n_:
        b = HANG
    elif "reed" in n_ or "cattail" in n_ or "papyrus" in n_:
        b = REED
    elif "distantcliff" in n_ or "rockcliff" in n_:
        b = NONE
    elif n_.startswith("ft_rock") or n_.startswith("ft_stone"):
        b = ROCK
    elif "ceiba" in n_:
        b = TREE_FLAT   # 8 dec. : contreforts de 4,5 m, seulement sur sol presque plat
    elif "rainforesttree" in n_:
        b = TREE_MID
    elif any(k in n_ for k in ("groundcover", "groundleaves", "groundivy", "grass", "deadleaves", "deadbranch", "smallstones", "smallbush")):
        b = GROUND
    elif any(k in n_ for k in ("ceiba", "coconut", "ebony", "forestpalmtree", "foresttree_m", "foresttreecanopy", "mahogany", "mangifera",
                               "nephelium", "rainforesttree", "rosewoodtree_l")):
        b = TREE
    else:
        b = FIELD
    bits[nm] = b
removed = ST.filter_foliage_by_grid(world, os.path.join(D, "depart_pfs_grid.bin"), G["nx"], G["ny"], G["ox_cm"], G["oy_cm"], G["cell_cm"], bits, FIELD)
log("tri par biome : %d instances retirees, %d gardees" % (removed, total - removed))

# --- arbres poses en l air (8 dec.) : la simulation pousse aussi sur les collisions des arbres a abattre, des geants et des rochers
# (jusqu a 6,6 m au-dessus du sol autour de la clairiere, vu par Hugo) : toute instance a plus de 80 cm du sol est retiree
floating = ST.remove_floating_foliage(world, os.path.join(D, "depart_height.bin"), G["nx"], G["ny"], G["ox_cm"], G["oy_cm"], G["cell_cm"], 80.0)
log("instances en l air retirees : %d" % floating)

# --- enregistrement de la carte seulement (pas les actifs du pack)
ok = ell.save_current_level()
log("carte enregistree : %s" % ok)
