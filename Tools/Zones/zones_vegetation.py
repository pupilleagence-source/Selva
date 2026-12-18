"""Vegetation des zones (editeur) : familles de plantes des packs installes, posees en instances (HISM) avec distances
d'affichage. Repris de Tools/Ile/build_depart.py (zone de depart) pour garder le meme rendu d'une zone a l'autre.

Fiche : "vegetation" = {famille: [[x, y, z, lacet, taille, tangage, roulis], ...]} en metres et degres.
  taille : hauteur voulue (mode "h"), plus grande dimension ("d") ou facteur d'echelle ("s"), selon la famille.
Aucun asset n'est telecharge ici : seulement des packs deja dans le projet (Megascans gratuits, DZ Sample Trees,
Shrubs, Tropical Palm Trees Pack). Voir ASSETS.md.
"""
import ast
import math
import os
import random

import unreal

eal = unreal.EditorAssetLibrary
MS = "/Game/Fab/Megascans"
DZ = "/Game/DZ_Assets/DZ_Trees/Meshes/"


def _meshes_in(folder):
    out = []
    if not eal.does_directory_exist(folder):
        return out
    for p in sorted(eal.list_assets(folder, recursive=True, include_folder=False)):
        a = eal.find_asset_data(p)
        if a.asset_class_path.asset_name == "StaticMesh":
            out.append(eal.load_asset(p))
    return out


def _plant(name):
    return _meshes_in(MS + "/Plants/" + name)


def _obj3d(name):
    return _meshes_in(MS + "/3D/" + name)


def _one(path):
    return eal.load_asset(path) if eal.does_asset_exist(path) else None


RF = "/Game/RainforestPack/Meshes/"


def _rf(*noms):
    """Maillages du Rain Forest Pack (achete par Hugo le 8 dec.) : Meshes/<dossier>/<nom>."""
    out = []
    for n in noms:
        m = _one(RF + n)
        if m:
            out.append(m)
    return out


# ------------------------------------------------------------------ familles de la zone de depart (9 dec.)
# Hugo : « utiliser les memes parametres que sur la map zone de depart pour ne pas avoir de disparite ». Les familles
# communes (especes, mode de taille, enfoncement, distances d'affichage, ombre, collision) et le choix du maillage selon
# la taille voulue sont LUS dans Tools/Ile/build_depart.py (le fichier de la zone de depart, identique a celui de la
# branche feat/zone-depart) : on n'en recopie aucun nombre. Seules les familles propres aux zones restent definies ici.
_DEPART = None
_DEPART_NOMS = {"MS", "DZ", "PALMS", "CORK", "COCO", "WINDMILL", "SHRUB_TREES", "BUSH_M", "BUSH_L", "BUSH_S", "BANANA", "RF", "T_", "P_",
                "G_", "CEIBA", "FAM", "MINFO"}
_DEPART_FONCTIONS = {"log", "V", "rot", "meshes_in", "plant", "obj3d", "rf", "mesh_info", "pick_mesh"}


def depart():
    """Espace de noms des definitions de vegetation de build_depart.py (None si le fichier manque)."""
    global _DEPART
    if _DEPART is not None:
        return _DEPART or None
    chemin = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Tools", "Ile", "build_depart.py")
    if not os.path.exists(chemin):
        _DEPART = {}
        return None
    arbre = ast.parse(open(chemin, encoding="utf-8").read(), chemin)
    garde = []
    for n in arbre.body:
        if isinstance(n, ast.FunctionDef) and n.name in _DEPART_FONCTIONS:
            garde.append(n)
        elif isinstance(n, ast.Assign) and all(isinstance(t, ast.Name) and (t.id in _DEPART_NOMS or t.id.startswith("RF_"))
                                               for t in n.targets):
            garde.append(n)
    ns = {"unreal": unreal, "eal": eal, "math": math, "rng": random.Random(7), "__name__": "build_depart_vegetation"}
    exec(compile(ast.Module(body=garde, type_ignores=[]), chemin, "exec"), ns)
    _DEPART = ns
    return ns


def familles():
    """famille -> (maillages, mode de taille, enfoncement en m, cull debut/fin en m, ombre, collision).
    Rain Forest Pack d'abord (8 dec.) ; s'il manque (autre machine), les packs gratuits d'avant prennent la place.
    Composition inspiree de sa carte Showcase : acajous et grands arbres de canopee, palmiers de foret, fougeres
    arborescentes, taros, heliconias, lys a larges feuilles, lierre pendant et racines tracantes."""
    palms = _meshes_in("/Game/Fab/Tropical_Palm_Trees_Pack")
    cork = _one(DZ + "Cork_Oak/SM_Cork_Oak_1")
    coco = _one(DZ + "Coconut_Tree/SM_Coconut_Tree_1")
    windmill = _one(DZ + "Windmill_Palm/SM_Windmill_Palm_1")
    shrub_trees = [_one("/Game/Shrubs/Meshes/SM_Tree_01"), _one("/Game/Shrubs/Meshes/SM_Tree_02")]
    bush_m = [_one("/Game/Shrubs/Meshes/SM_Bush_M_0%d" % i) for i in (1, 2, 3)]
    bush_l = [_one("/Game/Shrubs/Meshes/SM_Bush_L_0%d" % i) for i in (1, 2, 3)]
    banana = _meshes_in("/Game/Fab/Banana_Plants")
    ph = lambda i: _one("/Game/PolyHaven/%s/SM_%s" % (i, i))   # Poly Haven CC0 (import_polyhaven.py)
    T, P, G = "Trees/", "Plants/", "GroundCover/"

    def ou(rf, avant):
        return rf if rf else avant

    # familles de repli (pas de build_depart.py) et familles propres aux zones ; celles de la zone de depart les remplacent
    propres = {
        "canopee": (ou(_rf(T + "SM_MahoganyTree02", T + "SM_MahoganyTree02_Vines", T + "SM_MahoganyTree01", T + "SM_ForestTreeCanopy_01",
                           T + "SM_ForestTreeCanopyVines_01", T + "SM_RainForestTree_01", T + "SM_EbonyTreeVines01"), [cork] + shrub_trees),
                    "h", 0.4, 650, 750, True, True),
        "arbre_moyen": (ou(_rf(T + "SM_ForestTree_M_01", T + "SM_ForestTree_M_02", T + "SM_ForestTree_M_02_Vines", T + "SM_EbonyTree01",
                               T + "SM_RosewoodTree_L_01", T + "SM_RainForestTree_02"), shrub_trees + [cork, windmill]), "h", 0.3, 420, 480, True, True),
        "palmier_foret": (ou(_rf(T + "SM_ForestPalmTree_L_01", T + "SM_ForestPalmTree_M_01", T + "SM_ForestPalmTree_S_01", T + "SM_FernTree01",
                                 T + "SM_FernTree02", T + "SM_FernTree03"),
                             _plant("Tropical_Palm_rkqjj") + [windmill] + _plant("Alexandra_Palm_ukgkcilia")), "h", 0.1, 200, 240, False, False),
        "cocotier": (_rf(T + "SM_CoconutTree01", T + "SM_CoconutTree02", T + "SM_CoconutTree03", T + "SM_CoconutTree04") + palms + [coco],
                     "h", 0.3, 900, 1000, True, True),
        "palmier_bas": (ou(_rf(P + "SM_FanPalm01", P + "SM_FanPalm02", P + "SM_SmallPalm_01", P + "SM_SmallPalm_02", P + "SM_SmallPalm_03",
                               P + "SM_SmallPalm_04"),
                           _plant("Alexandra_Palm_ukgkcilia") + _plant("Chinese_Fan_Palm_ud4geejja") + _plant("Broadleaf_Lady_Palm_shqke")),
                        "h", 0.05, 110, 140, False, False),
        "sous_bois": (ou(_rf(G + "SM_ForestBush01", G + "SM_ForestBush02", P + "SM_BroadLeafLily_01", P + "SM_BroadLeafLily_02",
                             P + "SM_BroadLeafLily_03", P + "SM_BroadLeaf_02", P + "SM_BroadLeaf_03", P + "SM_Taro_02", P + "SM_Taro_03",
                             P + "SM_Galanga_01", P + "SM_Heliconia01", P + "SM_Monstera_01", P + "SM_Monstera_02", P + "SM_TiPlant_M_01",
                             P + "SM_ThinLeafBush_01", P + "SM_ForestSmallTreeA_01", P + "SM_ForestSmallTreeA_02"),
                         _plant("Broadleaf_Lady_Palm_shqke") + _plant("Cat_Palm_tjejafeia") + bush_l + bush_m), "h", 0.05, 60, 75, False, False),
        "fougere": (ou(_rf(P + "SM_Fern_01", P + "SM_Fern_02", P + "SM_Fern_03", P + "SM_Fern_04", P + "SM_DrynariaFern01",
                           P + "SM_HartTongueFern01"),
                       _plant("Common_Fern_rhDso") + _plant("Lady_Fern_wdvlditia") + _plant("Leather_Fern_tkytbjdia")), "h", 0.03, 35, 45, False, False),
        "fougere_ph": ([ph("fern_02")], "s", 0.02, 35, 45, False, False),   # 2 m de large a l'echelle 1 : taille = facteur
        "herbe": (ou(_rf("Grass/SM_ShortGrass01", "Grass/SM_ShortGrass02", "Grass/SM_MediumGrass01", G + "SM_GroundCover01_high",
                         G + "SM_GroundCover03", G + "SM_GroundIvy_01", G + "SM_GroundIvy_02"),
                     _plant("Grass_Clumps_rbdoo") + _plant("Wild_Grass_vlkhcbxia")), "h", 0.02, 35, 45, False, False),
        "herbe_haute": (ou(_rf("Grass/SM_TallGrass01", "Grass/SM_TallGrass02"), _plant("Wild_Grass_vlkhcbxia")), "h", 0.02, 30, 40, False, False),
        "berge": (ou(_rf(P + "SM_Taro_01", P + "SM_Taro_02", P + "SM_Taro_03", P + "SM_BroadLeafLily_02", "Grass/SM_TallGrass01", P + "SM_Fern_03"),
                     _plant("Leather_Fern_tkytbjdia") + _plant("Wild_Grass_vlkhcbxia") + _plant("Broadleaf_Lady_Palm_shqke")),
                  "h", 0.03, 40, 50, False, False),
        "bananier": (ou(_rf(T + "SM_BananaTree_L_01", T + "SM_BananaTree_L_Vines_01", T + "SM_BananaTree_M_01", T + "SM_BananaTree_M_02"), banana),
                     "h", 0.05, 160, 200, True, False),
        # lierre et fougeres pendantes du pack (4 a 9 m) ; la liane Megascans reste pour les tres grandes hauteurs
        "liane": (_rf("Ivy/SM_Ivy_A_01", "Ivy/SM_Ivy_A_03", "Ivy/SM_Ivy_A_04", "Ivy/SM_Ivy_B_01", "Ivy/SM_Ivy_B_03", "Ivy/SM_Ivy_B_04")
                  or _obj3d("Long_Liana_Stem_wdoicd0"), "h", 0.1, 90, 120, False, False),
        "vigne": (ou(_rf(G + "SM_GroundIvy_C_01", G + "SM_GroundIvy_C_02", G + "SM_GroundIvy_C_03", G + "SM_GroundIvy_C_04"),
                     _plant("Mile_-_a_-_Minute_Vine_sfqns")), "h", 0.05, 60, 80, False, False),
        "rocher_mousse": (ou(_rf("Rocks/SM_Rock01_Moss", "Rocks/SM_Stone01_Moss", "Rocks/SM_RockGroup01_B", "Rocks/SM_RockGroup01_C"),
                             _obj3d("Mossy_Rock_tjtsfbpfa") + _obj3d("Mossy_Rock_Formation_plFhY") + _obj3d("Forest_European_Broadleaf_Rock_L_06_xlnkecr")),
                          "d", 0.25, 180, 220, True, True),
        "tronc_mort": (_obj3d("Mossy_Wooden_Log_rhfdj") + _obj3d("Wooden_Log_riqga") + [ph("dead_tree_trunk_02")] + _rf(T + "SM_DeadTrunk01", T + "SM_DeadTrunk02"),
                       "s", 0.12, 140, 170, True, True),
        "debris": (_rf("DeadLeaves/SM_DeadLeaves01", "DeadLeaves/SM_DeadLeaves02", "DeadLeaves/SM_DeadLeaves04", "DeadLeaves/SM_DeadBranch01",
                       G + "SM_GroundLeaves01", G + "SM_GroundLeaves02") or _obj3d("Tree_Debris_Pack_vdqjfjhiw"), "s", 0.02, 25, 30, False, False),
        # couvre-sol du pack (feuilles, lierre au sol) le long des sentiers, comme dans sa carte de demonstration
        "couvre_sol": (_rf(G + "SM_GroundCover01_high", G + "SM_GroundCover03", G + "SM_GroundIvy_01", G + "SM_GroundIvy_02",
                           G + "SM_GroundIvy_C_01", G + "SM_GroundIvy_C_02", G + "SM_GroundLeaves01", G + "SM_GroundLeaves02"),
                       "s", 0.02, 35, 45, False, False),
        # racines tracantes du pack (7 a 10 m de long) au pied des grands arbres
        "racine": (_rf("Ivy/SM_Root01", "Ivy/SM_Root02", "Ivy/SM_Root03", "Ivy/SM_TendrilRootA", "Ivy/SM_TendrilRootB", "Ivy/SM_TendrilRootA1",
                       "Ivy/SM_TendrilRootB1", "Ivy/SM_ThinRoot01", "Ivy/SM_ThinRoot02"), "s", 0.15, 90, 120, False, True),
        # arbre mort Megascans (Nanite) : sans ombre (moins de pages d'ombres virtuelles). Le plantage GPU en Epique qu'on lui
        # attribuait d'abord vient des ressources reservees quand la memoire video est pleine (Config/DefaultEngine.ini).
        "arbre_mort": (_obj3d("Dead_Tree_qjovi") + _obj3d("Dead_Tree_qlEtl"), "h", 0.4, 400, 500, False, True),
        # fromager : le vrai ceiba du pack (32 m a l'echelle 1)
        "geant": (ou(_rf(T + "SM_CeibaTree01"), [cork]), "h", 0.4, 0, 0, True, True),
        # verger de la mission : petits arbres Poly Haven (3-5 m) et manguiers / ramboutans du pack ; jacaranda (19,5 m)
        "fruitier": ([ph("island_tree_01"), ph("island_tree_02")], "s", 0.1, 250, 300, True, True),
        "fruitier_rf": (_rf(T + "SM_MangiferaTree01", T + "SM_NepheliumTree01"), "h", 0.2, 300, 350, True, True),
        "jacaranda": ([ph("jacaranda_tree")], "s", 0.3, 0, 0, False, True),   # sans ombre portee : 31 -> ~70 fps en Epique dans la cour
        "tombe": (_obj3d("Old_Gravestone_wjuvdfeqx"), "d", 0.15, 120, 150, True, True),
        "tombeau": (_obj3d("Old_Tomb_uexlag0fa"), "d", 0.1, 150, 180, True, True),
    }
    dep = depart()
    if dep:
        for nom, f in dep["FAM"].items():
            if [m for m in f[0] if m]:
                propres[nom] = f
    return propres


# Distance (m) au-dela de laquelle une famille n'ondule plus (World Position Offset coupe) : les plantes lointaines
# deviennent fixes, leur ombre virtuelle reste en cache et Nanite les trace sans le rasteriseur programmable.
# Mesure du 8 dec. (varzea, Epique) : les ombres de la vegetation coutaient 10 ms par image.
WPO_LOIN = {"canopee": 60, "arbre_moyen": 50, "cocotier": 70, "palmier_foret": 45, "palmier_bas": 35, "bananier": 40,
            "sous_bois": 30, "fougere": 25, "herbe": 25, "herbe_haute": 25, "berge": 25, "liane": 30, "vigne": 25,
            "arbre_mort": 50, "geant": 90, "racine": 30, "fruitier_rf": 50}

_MINFO = {}


def _mesh_info(m):
    if m in _MINFO:
        return _MINFO[m]
    bb = m.get_bounding_box()
    ex = bb.max - bb.min
    pre, lo, hgt = 0.0, bb.min.z, ex.z
    if m.get_name().startswith("wdoicd0") and max(ex.x, ex.y) > 2.0 * ex.z:   # liane livree couchee : on la dresse
        pre = 90.0 if ex.x >= ex.y else 0.0
        hgt = ex.x if ex.x >= ex.y else ex.y
        lo = bb.min.x if ex.x >= ex.y else bb.min.y
    _MINFO[m] = (pre, lo, hgt, max(ex.x, ex.y, ex.z))
    return _MINFO[m]


def _transform(m, mode, row, sink):
    x, y, z, yaw, size, tp, tr = [float(v) for v in row]
    pre, lo, hgt, dmax = _mesh_info(m)
    if mode == "h":
        s = size * 100.0 / max(hgt, 1.0)
    elif mode == "d":
        s = size * 100.0 / max(dmax, 1.0)
    else:
        s = size
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = pre + tp, yaw, tr
    return unreal.Transform(unreal.Vector(x * 100, y * 100, z * 100 - lo * s - sink * 100.0), r, unreal.Vector(s, s, s))


def poser(world, vegetation, prefixe, dossier, log, graine=7):
    """Pose toutes les familles ; renvoie le nombre d'instances."""
    fam = familles()
    rng = random.Random(graine)
    total = 0
    for nom, rows in sorted(vegetation.items()):
        if nom not in fam:
            log("vegetation : famille inconnue %s" % nom)
            continue
        meshes, mode, sink, c0, c1, ombre, coll = fam[nom]
        meshes = [m for m in meshes if m]
        if not meshes:
            log("vegetation : aucun maillage pour %s" % nom)
            continue
        buckets = {}
        dep = depart()
        if dep:
            dep["rng"] = rng
        for row in rows:
            # maillage dont la taille naturelle est proche de la taille voulue, comme la zone de depart (pick_mesh)
            m = dep["pick_mesh"](meshes, mode, float(row[4])) if dep else meshes[rng.randrange(len(meshes))]
            buckets.setdefault(m, []).append(_transform(m, mode, row, sink))
        for m, ts in buckets.items():
            a = unreal.SelvaEditorTools.spawn_instanced_mesh_actor(world, m, ts, "%s_%s_%s" % (prefixe, nom, m.get_name()),
                                                                   dossier + "/" + nom, c0 * 100.0, c1 * 100.0, ombre, coll)
            comp = a.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent) if a else None
            if comp:
                if nom in WPO_LOIN:
                    comp.set_editor_property("world_position_offset_disable_distance", int(WPO_LOIN[nom] * 100))
                if ombre:
                    # Un seul composant couvre toute la zone : en mode Auto, l'ondulation (WPO) d'une seule plante
                    # invalide l'ombre virtuelle de toutes les autres a chaque image (6 a 10 ms en Epique).
                    # Rigide : l'ombre n'est refaite que si l'instance bouge ; elle n'ondule plus, la plante si.
                    comp.set_editor_property("shadow_cache_invalidation_behavior", unreal.ShadowCacheInvalidationBehavior.RIGID)
            total += len(ts)
        log("vegetation %s : %d (%d maillages)" % (nom, len(rows), len(buckets)))
    return total
