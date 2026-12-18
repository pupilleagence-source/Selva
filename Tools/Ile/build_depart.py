# Habille la zone de depart de /Game/Maps/L_Ile (plan zone-depart-plan-v1 et concept arts valides) :
# sol texture (M_IleSol), vegetation en instances (HISM), arbres geants, arbres a abattre pres du camp,
# cascade et ruisseau, porche de G1 avec son portail, objets de la plage, brume de la cascade.
# Etapes :
#   python -I Tools/Ile/gen_relief.py   (si le relief change)
#   python -I Tools/Ile/gen_depart.py   (placement de la vegetation, masques du sol)
#   python -I Tools/Ile/gen_eau.py      (rubans de la cascade et du ruisseau)
#   python -I Tools/Ile/gen_paroi.py     (parois de la falaise)
#   python -I Tools/Ile/gen_pfs_grid.py  (grille de tri de la pousse du pack et pente du sol)
#   commandlets, dans l'ordre (chemin -script= en barres obliques, et aucun jeu ni editeur de ce projet ouvert, sinon rien ne s'enregistre) :
#     remplace_terrain.py (si le relief change), build_depart.py, pfs_depart.py (pousse du pack), enfonce_arbres.py (racines dans la terre), ambiance_ile.py
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=<chemin>/Tools/Ile/build_depart.py -unattended -AllowCommandletRendering
# Relancer le script remplace tout ce qu'il a pose (dossier « Depart » de la carte).
import json
import math
import os
import random
import sys

import unreal

D = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Tools", "Ile")
sys.path.insert(0, D)
import pose_pierres  # noqa: E402  (pierres, cailloux, roches ramassables)
MAP = "/Game/Maps/L_Ile"
OUT = "/Game/Ile/Depart"
MAT = "/Game/Ile/M_IleSol"

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
ST = unreal.SelvaEditorTools

INST = json.load(open(os.path.join(D, "depart_instances.json"), encoding="utf-8"))
PTS = json.load(open(os.path.join(D, "depart_points.json"), encoding="utf-8"))
EAU = json.load(open(os.path.join(D, "depart_eau.json"), encoding="utf-8"))
META = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))
REP = META["reperes"]
rng = random.Random(20261206)

# teinte du gres, de l'ocre rouge a l'ocre pale (3e image de Hugo : canyon de gres rouge) ; la meme fonction de la
# position sert a la roche du terrain (dans la matiere) et aux falaises posees (3 matieres teintees), pour que les
# raccords ne se voient pas
GRES_RED, GRES_PALE, GRES_BRIGHT = (1.0, 0.47, 0.30), (1.0, 0.78, 0.60), 1.2
WALL_RED, WALL_PALE, WALL_BRIGHT = (1.0, 0.50, 0.25), (1.0, 0.77, 0.52), 1.75   # 9 dec. : ocre et chamois de la photo de reference (avant : orange-rose 0.43/0.28 et 0.71/0.55)   # gres orange-rose (rechauffe pour l'ambiance verte du Rain Forest Pack)  # gres chamois, bancs rouilles (oxydes de fer)   # paroi continue : texture desaturee puis teintee
GW_X, GW_Y, GW_A = 32700.0, 50300.0, 0.11


def gres_w(x, y):
    return 0.5 + 0.5 * math.sin(2.0 * math.pi * (x / GW_X + GW_A * math.sin(2.0 * math.pi * y / GW_Y)))


def gres_tint(w):
    return tuple(a + (b - a) * w for a, b in zip(GRES_RED, GRES_PALE))


def log(m):
    unreal.log("[Depart] " + str(m))


def V(x, y, z):
    return unreal.Vector(float(x), float(y), float(z))


def rot(pitch=0.0, yaw=0.0, roll=0.0):
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = float(pitch), float(yaw), float(roll)
    return r


# ------------------------------------------------------------------ maillages
MS = "/Game/Fab/Megascans"


def meshes_in(folder, contains=None):
    out = []
    for p in sorted(eal.list_assets(folder, recursive=True, include_folder=False)):
        if contains and contains not in p:
            continue
        a = eal.find_asset_data(p)
        if a.asset_class_path.asset_name == "StaticMesh":
            out.append(eal.load_asset(p))
    return out


def plant(name):
    return meshes_in(MS + "/Plants/" + name)


def obj3d(name):
    return meshes_in(MS + "/3D/" + name)


DZ = "/Game/DZ_Assets/DZ_Trees/Meshes/"
PALMS = meshes_in("/Game/Fab/Tropical_Palm_Trees_Pack")
CORK = eal.load_asset(DZ + "Cork_Oak/SM_Cork_Oak_1")
COCO = eal.load_asset(DZ + "Coconut_Tree/SM_Coconut_Tree_1")
WINDMILL = eal.load_asset(DZ + "Windmill_Palm/SM_Windmill_Palm_1")
SHRUB_TREES = [eal.load_asset("/Game/Shrubs/Meshes/SM_Tree_01"), eal.load_asset("/Game/Shrubs/Meshes/SM_Tree_02")]
BUSH_M = [eal.load_asset("/Game/Shrubs/Meshes/SM_Bush_M_0%d" % i) for i in (1, 2, 3)]
BUSH_L = [eal.load_asset("/Game/Shrubs/Meshes/SM_Bush_L_0%d" % i) for i in (1, 2, 3)]
BUSH_S = [eal.load_asset("/Game/Shrubs/Meshes/SM_Bush_S_0%d" % i) for i in (1, 2, 3)]
BANANA = meshes_in("/Game/Fab/Banana_Plants")

# Rain Forest Pack (Kaizen Digital Interactive, Fab, achete par Hugo le 8 dec.) : arbres, plantes,
# couvre-sol, lierres et rochers de la foret, comme dans sa carte de demonstration « Showcase »
RF = "/Game/RainforestPack/Meshes/"


def rf(*names):
    out = []
    for n in names:
        p = RF + n
        a = eal.load_asset(p) if eal.does_asset_exist(p) else None
        if a:
            out.append(a)
        else:
            log("Rain Forest : maillage absent " + p)
    return out


T_ = "Trees/SM_"
P_ = "Plants/SM_"
G_ = "GroundCover/SM_"
RF_CANOPY = rf(T_ + "CeibaTree01", T_ + "ForestTreeCanopy_01", T_ + "ForestTreeCanopyVines_01", T_ + "RainForestTree_01", T_ + "MahoganyTree02",
               T_ + "MahoganyTree02_Vines", T_ + "EbonyTree01", T_ + "EbonyTreeVines01", T_ + "ForestTree_M_02_Vines")
RF_MID = rf(T_ + "ForestTree_M_01", T_ + "ForestTree_M_02", T_ + "MahoganyTree01", T_ + "MangiferaTree01", T_ + "NepheliumTree01",
            T_ + "RosewoodTree_L_01", T_ + "RainForestTree_02", T_ + "FernTree01")
RF_CHOP = rf(T_ + "ForestTree_M_01", T_ + "MangiferaTree01", T_ + "NepheliumTree01", T_ + "RosewoodTree_L_01", T_ + "MahoganyTree01")
RF_PALM = rf(T_ + "ForestPalmTree_L_01", T_ + "ForestPalmTree_M_01", T_ + "ForestPalmTree_S_01", T_ + "FernTree01", T_ + "FernTree02", T_ + "FernTree03")
RF_COCO = rf(T_ + "CoconutTree02", T_ + "CoconutTree03", T_ + "CoconutTree04", T_ + "CoconutTree05", T_ + "CoconutTree06")
RF_BANANA = rf(T_ + "BananaTree_L_01", T_ + "BananaTree_L_Vines_01", T_ + "BananaTree_M_01", T_ + "BananaTree_M_02", T_ + "BananaTree_S_01")
RF_BUSH = rf(G_ + "ForestBush01", G_ + "ForestBush02", P_ + "SmallBush01", P_ + "ThinLeafBush_01", P_ + "TiPlant_M_02", P_ + "ForestSmallTreeA_01")
RF_UNDER = rf(G_ + "ForestBush01", G_ + "ForestBush02", P_ + "SmallPalm_01", P_ + "SmallPalm_02", P_ + "SmallPalm_03", P_ + "SmallPalm_04",
              P_ + "ForestSmallTreeA_01", P_ + "ForestSmallTreeA_02", P_ + "ForestSmallTreeA_03", P_ + "ThinLeafBush_01", T_ + "RosewoodTree_S_01",
              T_ + "RosewoodTree_M_01", T_ + "ThinLeafTree_01", P_ + "TiPlant_M_01", P_ + "TiPlant_M_03", P_ + "FanPalm02")
RF_LEAVES = rf(P_ + "Monstera_01", P_ + "Monstera_02", P_ + "Taro_01", P_ + "Taro_02", P_ + "Taro_03", P_ + "BroadLeaf_02", P_ + "BroadLeaf_03",
               P_ + "BroadLeaf01_M_01", P_ + "BroadLeaf01_M_02", P_ + "BroadLeafLily_01", P_ + "BroadLeafLily_02", P_ + "BroadLeafLily_03",
               P_ + "Heliconia01", P_ + "Galanga_01", P_ + "Galanga_02", P_ + "HartTongueFern01")
RF_FERN = rf(P_ + "Fern_01", P_ + "Fern_02", P_ + "Fern_03", P_ + "Fern_04", P_ + "DrynariaFern01")
RF_LOWPALM = rf(P_ + "FanPalm01", P_ + "FanPalm02", T_ + "ForestPalmTree_S_01", T_ + "ForestPalmTree_M_01", P_ + "SmallPalm_02", P_ + "SmallPalm_03", T_ + "FernTree03")
RF_GRASS = rf("Grass/SM_MediumGrass01", "Grass/SM_TallGrass01", "Grass/SM_TallGrass02", "Grass/SM_ShortGrass02")
RF_TALLGRASS = rf("Grass/SM_TallGrass01", "Grass/SM_TallGrass02", "Grass/SM_MediumGrass01")
RF_COVER = rf(G_ + "GroundCover01_high", G_ + "GroundCover03", G_ + "GroundIvy_01", G_ + "GroundIvy_02", G_ + "GroundIvy_C_01", G_ + "GroundIvy_C_02",
              G_ + "GroundIvy_C_03", G_ + "GroundIvy_C_04", G_ + "GroundLeaves01", G_ + "GroundLeaves02")
RF_DEAD = rf("DeadLeaves/SM_DeadLeaves01", "DeadLeaves/SM_DeadLeaves02", "DeadLeaves/SM_DeadLeaves03", "DeadLeaves/SM_DeadLeaves04", "DeadLeaves/SM_DeadBranch01")
RF_IVY = rf("Ivy/SM_Ivy_A_01", "Ivy/SM_Ivy_A_02", "Ivy/SM_Ivy_A_03", "Ivy/SM_Ivy_A_04", "Ivy/SM_Ivy_B_01", "Ivy/SM_Ivy_B_02", "Ivy/SM_Ivy_B_03", "Ivy/SM_Ivy_B_04")
RF_WALLPLANT = rf("Ivy/SM_MonsteraWall01", "Ivy/SM_PhiloWall01")
RF_MOSSROCK = rf("Rocks/SM_Stone01_Moss", "Rocks/SM_Rock01_Moss", "Rocks/SM_RockGroup01_A_2", "Rocks/SM_RockGroup01_A_3", "Rocks/SM_RockGroup01_B", "Rocks/SM_SmallStones01")
RF_WETROCK = rf("Rocks/Wet_Rocks/SM_Rock01_Wet", "Rocks/Wet_Rocks/SM_Stone01_Wet", "Rocks/Wet_Rocks/SM_RockGroup01_B_Wet", "Rocks/Wet_Rocks/SM_RockGroup01_C_Wet")
RF_STUMP = rf(T_ + "DeadTrunk01", T_ + "DeadTrunk02")
CEIBA = rf(T_ + "CeibaTree01")[0] if rf(T_ + "CeibaTree01") else CORK

# famille -> (maillages, mode de taille, enfoncement en m, cull debut/fin en m, ombre, collision)
#   mode "h" : la taille du plan est la hauteur voulue ; "d" : la plus grande dimension ; "s" : un facteur d'echelle
#   pour les modes h et d, on prend un maillage dont la taille naturelle est proche de la taille voulue (pick_mesh)
FAM = {
    "noix_coco": (obj3d("Coconut_udrlcdmqx"), "s", 0.03, 25, 35, False, False),
    "bois_flotte": (obj3d("Wooden_Log_riqga") + obj3d("Mossy_Wooden_Log_rhfdj"), "s", 0.08, 120, 150, True, True),
    "rocher_plage": (obj3d("Coast_African_Rock_M_11_wg2hcj2") + obj3d("Granite_Rock_pjEr1"), "d", 0.25, 200, 260, True, True),
    "herbe_plage": (plant("Wild_Grass_vlkhcbxia"), "h", 0.02, 35, 45, False, False),
    "cocotier": (RF_COCO or PALMS + [COCO], "h", 0.3, 900, 1000, True, True),
    "palmier_bas": (RF_LOWPALM, "h", 0.05, 160, 200, True, False),
    "buisson_lisiere": (RF_BUSH, "h", 0.05, 90, 110, True, False),
    "herbe": (RF_GRASS, "h", 0.02, 40, 50, False, False),
    "canopee": (RF_CANOPY, "h", 0.4, 1400, 1500, True, True),
    "arbre_moyen": (RF_MID, "h", 0.3, 900, 1000, True, True),
    "palmier_foret": (RF_PALM, "h", 0.1, 250, 300, True, False),
    "sous_bois": (RF_UNDER, "h", 0.05, 90, 110, True, False),
    "grandes_feuilles": (RF_LEAVES, "h", 0.05, 70, 90, True, False),
    "fougere": (RF_FERN, "h", 0.03, 50, 65, False, False),
    "couvre_sol": (RF_COVER, "s", 0.02, 35, 45, False, False),
    "bananier": (RF_BANANA, "h", 0.05, 160, 200, True, False),
    "rocher_mousse": (RF_MOSSROCK, "d", 0.25, 220, 260, True, True),
    "tronc_mort": (obj3d("Mossy_Wooden_Log_rhfdj") + obj3d("Wooden_Log_riqga"), "s", 0.12, 140, 170, True, True),
    "debris": (RF_DEAD + obj3d("Tree_Debris_Pack_vdqjfjhiw"), "s", 0.02, 30, 40, False, False),
    "liane": (RF_IVY, "h", 0.0, 200, 250, False, False),
    "herbe_haute": (RF_TALLGRASS, "h", 0.02, 50, 60, False, False),
    "souche": (RF_STUMP + obj3d("Dead_Tree_qjovi"), "h", 0.2, 150, 180, True, True),
    "berge": (rf(P_ + "BroadLeafLily_01", P_ + "BroadLeafLily_03", P_ + "Taro_02", P_ + "Galanga_02", P_ + "Fern_03", "Grass/SM_TallGrass02"), "h", 0.03, 60, 80, False, False),
    "arbre_mort": (obj3d("Dead_Tree_qjovi") + obj3d("Dead_Tree_qlEtl"), "h", 0.4, 400, 500, True, True),
}

# repere propre a chaque maillage : pre-rotation (tiges couchees redressees), bas, hauteur, plus grande dimension
MINFO = {}


def mesh_info(m):
    if m in MINFO:
        return MINFO[m]
    bb = m.get_bounding_box()
    ex = bb.max - bb.min
    pre = 0.0
    lo = bb.min.z
    hgt = ex.z
    if m.get_name().startswith("wdoicd0") and max(ex.x, ex.y) > 2.0 * ex.z:   # liane livree couchee : on la dresse
        pre = 90.0 if ex.x >= ex.y else 0.0
        hgt = ex.x if ex.x >= ex.y else ex.y
        lo = bb.min.x if ex.x >= ex.y else bb.min.y
    info = (pre, lo, hgt, max(ex.x, ex.y, ex.z))
    MINFO[m] = info
    return info


def spawn_emitter(ps, loc, label, folder, scale=1.0):
    """Emetteur Cascade du Rain Forest Pack (spawn_actor_from_object ne marche pas en commandlet pour un ParticleSystem)."""
    em = ell.spawn_actor_from_class(unreal.Emitter, loc, rot())
    if not em:
        return None
    pc = em.get_component_by_class(unreal.ParticleSystemComponent)
    pc.set_editor_property("template", ps)
    pc.set_editor_property("auto_activate", True)
    if scale != 1.0:
        em.set_actor_scale3d(V(scale, scale, scale))
    em.set_actor_label(label)
    em.set_folder_path(folder)
    return em


def pick_mesh(meshes, mode, size):
    """Un maillage dont la taille naturelle (hauteur en mode h, plus grande dimension en mode d) est proche de la taille
    voulue : un arbre de 30 m n'est pas reduit a 9 m (tronc grele, feuilles minuscules), on prend un arbre moyen."""
    if mode not in ("h", "d") or len(meshes) == 1:
        return meshes[rng.randrange(len(meshes))]
    scored = []
    for m in meshes:
        pre, lo, hgt, dmax = mesh_info(m)
        ref = hgt if mode == "h" else dmax
        scored.append((abs(math.log(max(size * 100.0, 1.0) / max(ref, 1.0))), m))
    ok = [m for d_, m in scored if d_ < 0.37]          # entre 0,7 et 1,45 fois sa taille
    if ok:
        return ok[rng.randrange(len(ok))]
    return min(scored, key=lambda t: t[0])[1]


def transform_for(m, mode, row, sink):
    x, y, z, yaw, size, tp, tr = row
    pre, lo, hgt, dmax = mesh_info(m)
    if mode == "h":
        s = size * 100.0 / max(hgt, 1.0)
    elif mode == "d":
        s = size * 100.0 / max(dmax, 1.0)
    else:
        s = size
    loc = V(x, y, z - lo * s - sink * 100.0)
    if pre:
        r = rot(pre + tp, yaw, tr)
    else:
        r = rot(tp, yaw, tr)
    return unreal.Transform(loc, r, V(s, s, s))


# ------------------------------------------------------------------ texture des masques et matiere du sol
def import_masks():
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(D, "depart_masques.png"))
    task.set_editor_property("destination_path", "/Game/Ile")
    task.set_editor_property("destination_name", "T_DepartMasques")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    t = eal.load_asset("/Game/Ile/T_DepartMasques")
    t.set_editor_property("srgb", False)
    t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    eal.save_asset("/Game/Ile/T_DepartMasques")
    return t


def import_masks2():
    """Second masque (8 dec.) : R lit de l'eau, G berge (gen_depart.py) ; None s'il manque."""
    src = os.path.join(D, "depart_masques2.png")
    if not os.path.exists(src):
        return None
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", "/Game/Ile")
    task.set_editor_property("destination_name", "T_DepartMasques2")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    t = eal.load_asset("/Game/Ile/T_DepartMasques2")
    t.set_editor_property("srgb", False)
    t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    eal.save_asset("/Game/Ile/T_DepartMasques2")
    return t


SURF = MS + "/Surfaces/"
SAND_DIR = SURF + "Thai_Trampled_Beach_Sand_tedndbsq/Medium/tedndbsq_tier_2/Textures"
SAND_SRC = os.path.join(os.path.expanduser("~"), "Documents", "Fab-sources", "thai_trampled_beach_sand_2k")


def import_sand():
    """Thai Trampled Beach Sand (Quixel Megascans, Fab, gratuit) : importe ici si l'installation Fab n'a pas ete enregistree."""
    for k, comp, srgb in (("B", unreal.TextureCompressionSettings.TC_DEFAULT, True), ("N", unreal.TextureCompressionSettings.TC_NORMALMAP, False),
                          ("ORM", unreal.TextureCompressionSettings.TC_MASKS, False)):
        name = "T_tedndbsq_2K_" + k
        if eal.does_asset_exist(SAND_DIR + "/" + name):
            continue
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(SAND_SRC, name + ".png"))
        task.set_editor_property("destination_path", SAND_DIR)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        tools.import_asset_tasks([task])
        t = eal.load_asset(SAND_DIR + "/" + name)
        t.set_editor_property("srgb", srgb)
        t.set_editor_property("compression_settings", comp)
        eal.save_asset(SAND_DIR + "/" + name)
        log("sable importe : " + name)


def tex(path):
    t = eal.load_asset(path)
    if not t:
        log("texture absente : " + path)
    return t


def build_ground_material(masks, masks2=None):
    if eal.does_asset_exist(MAT):
        eal.delete_asset(MAT)
    m = tools.create_asset("M_IleSol", "/Game/Ile", unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def link(a, b, inp, out=""):
        mel.connect_material_expressions(a, out, b, inp)

    def const(v, x, y):
        return node(unreal.MaterialExpressionConstant, x, y, r=v)

    def op(cls, a, b, x, y, oa="", ob=""):
        n = node(cls, x, y)
        if isinstance(a, (int, float)):
            n.set_editor_property("const_a", float(a))
        else:
            link(a, n, "A", oa)
        if isinstance(b, (int, float)):
            n.set_editor_property("const_b", float(b))
        else:
            link(b, n, "B", ob)
        return n

    def ramp(src, a, b, x, y, out=""):
        s = node(unreal.MaterialExpressionSubtract, x, y, const_b=a)
        link(src, s, "A", out)
        d = node(unreal.MaterialExpressionDivide, x + 120, y, const_b=(b - a))
        link(s, d, "A")
        t = node(unreal.MaterialExpressionSaturate, x + 240, y)
        link(d, t, "")
        return t

    def lerp(a, b, alpha, x, y, oa="", ob="", oal=""):
        l_ = node(unreal.MaterialExpressionLinearInterpolate, x, y)
        link(a, l_, "A", oa)
        link(b, l_, "B", ob)
        if isinstance(alpha, (int, float)):
            l_.set_editor_property("const_alpha", float(alpha))
        else:
            link(alpha, l_, "Alpha", oal)
        return l_

    def mask(src, x, y, r=False, g=False, b=False, a=False):
        n = node(unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=a)
        link(src, n, "")
        return n

    def col(r, g, b, x, y):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(r, g, b, 1.0))

    SH = unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS

    def sample(texture, uv, kind, x, y):
        st = {"B": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, "N": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
              "ORM": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS}[kind]
        n = node(unreal.MaterialExpressionTextureSample, x, y, texture=texture, sampler_type=st, sampler_source=SH)
        link(uv, n, "UVs")
        return n

    wp = node(unreal.MaterialExpressionWorldPosition, -3000, 0)
    xy = mask(wp, -2850, 0, r=True, g=True)
    z = mask(wp, -2850, 100, b=True)
    zm = op(unreal.MaterialExpressionDivide, z, 100.0, -2700, 100)
    nrm = node(unreal.MaterialExpressionVertexNormalWS, -3000, 300)
    nz = mask(nrm, -2850, 300, b=True)

    def uvw(tile_m, y, src=None):
        return op(unreal.MaterialExpressionDivide, src or xy, tile_m * 100.0, -2600, y)

    # surfaces Megascans (qualite moyenne, 2K)
    FL, MO, GR, RK = "Jungle_Floor_wdjkeed/Medium/wdjkeed_tier_2/Textures/T_wdjkeed_2K_", "Mossy_Forest_Floor_vfylbge/Medium/vfylbge_tier_2/Textures/T_vfylbge_2K_", \
        "Jungle_Ground_tjeiabug/Medium/tjeiabug_tier_2/Textures/T_tjeiabug_2K_", "Weathered_Sandstone_Cliff_temmbgfp/Medium/temmbgfp_tier_2/Textures/T_temmbgfp_2K_"
    u_fl, u_mo, u_gr = uvw(3.0, -900), uvw(3.7, -600), uvw(2.6, -300)
    RFT = "/Game/RainforestPack/Textures/Landscape/T_"
    if eal.does_asset_exist(RFT + "ForestGround02_D"):
        # sol du Rain Forest Pack, teintes de sa carte de demo (MI_Landscape_RainForest) : feuilles mortes rousses
        # (Forest), litiere claire (Forest Field) en grandes taches, herbe sombre de clairiere, terre du sentier.
        # Essai 11 (8 dec.) : teintes baissees de 12 a 23 % : avec l'exposition libre et les trouees, la terre nue sortait blanche au soleil
        def rf_set(name, uv, y, tint):
            b = sample(tex(RFT + name + "_D"), uv, "B", -2450, y)
            b = op(unreal.MaterialExpressionMultiply, b, col(*tint, -2450, y + 60), -2300, y, "RGB")
            return b, sample(tex(RFT + name + "_N"), uv, "N", -2300, y + 100), sample(tex(RFT + name + "_ORH"), uv, "ORM", -2300, y + 200)
        flB, flN, flO = rf_set("ForestGround02", u_fl, -1000, (0.58, 0.38, 0.28))
        # essai 14 (8 dec.) : litiere claire encore baissee de 23 % : la butte derriere le pont de tronc sortait blanche au soleil
        moB, moN, moO = rf_set("ForestGround01", u_mo, -650, (0.60, 0.50, 0.37))
        grB, grN, grO = rf_set("Grass01", u_gr, -300, (0.50, 0.55, 0.45))
        paB = rf_set("GroundDirt01", u_gr, -2200, (1.0, 0.55, 0.36))[0]
        OB = ""
        log("sol : textures du Rain Forest Pack")
    else:
        flB, flN, flO = sample(tex(SURF + FL + "B"), u_fl, "B", -2300, -1000), sample(tex(SURF + FL + "N"), u_fl, "N", -2300, -900), sample(tex(SURF + FL + "ORM"), u_fl, "ORM", -2300, -800)
        moB, moN, moO = sample(tex(SURF + MO + "B"), u_mo, "B", -2300, -650), sample(tex(SURF + MO + "N"), u_mo, "N", -2300, -550), sample(tex(SURF + MO + "ORM"), u_mo, "ORM", -2300, -450)
        grB, grN, grO = sample(tex(SURF + GR + "B"), u_gr, "B", -2300, -300), sample(tex(SURF + GR + "N"), u_gr, "N", -2300, -200), sample(tex(SURF + GR + "ORM"), u_gr, "ORM", -2300, -100)
        paB, OB = grB, "RGB"
    macro = sample(tex(SURF + MO + "B"), uvw(43.0, -1200), "B", -2300, -1200)
    # roche : projection laterale sur les deux axes (les falaises ne sont pas etirees)
    yz = node(unreal.MaterialExpressionAppendVector, -2700, 500)
    link(mask(wp, -2850, 500, g=True), yz, "A")
    link(z, yz, "B")
    xz = node(unreal.MaterialExpressionAppendVector, -2700, 600)
    link(mask(wp, -2850, 600, r=True), xz, "A")
    link(z, xz, "B")
    u_rx, u_ry = uvw(11.0, 500, yz), uvw(11.0, 600, xz)
    rkB1, rkN1 = sample(tex(SURF + RK + "B"), u_rx, "B", -2300, 450), sample(tex(SURF + RK + "N"), u_rx, "N", -2300, 550)
    rkB2, rkN2 = sample(tex(SURF + RK + "B"), u_ry, "B", -2300, 650), sample(tex(SURF + RK + "N"), u_ry, "N", -2300, 750)
    ax = node(unreal.MaterialExpressionAbs, -2700, 800)
    link(mask(nrm, -2850, 800, r=True), ax, "")
    ay = node(unreal.MaterialExpressionAbs, -2700, 880)
    link(mask(nrm, -2850, 880, g=True), ay, "")
    wy = op(unreal.MaterialExpressionDivide, ay, op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionAdd, ax, ay, -2550, 840), 0.001, -2450, 840), -2350, 860)
    rkB_big = lerp(rkB1, rkB2, wy, -2000, 600, "RGB", "RGB")
    rkN_big = lerp(rkN1, rkN2, wy, -2000, 700, "RGB", "RGB")
    # deuxieme echelle (4,3 m, decalee) : casse la repetition des 13 m
    u_dx, u_dy = uvw(4.3, 1000, yz), uvw(4.3, 1100, xz)
    rkB3, rkN3 = sample(tex(SURF + RK + "B"), u_dx, "B", -2300, 1000), sample(tex(SURF + RK + "N"), u_dx, "N", -2300, 1100)
    rkB4, rkN4 = sample(tex(SURF + RK + "B"), u_dy, "B", -2300, 1200), sample(tex(SURF + RK + "N"), u_dy, "N", -2300, 1300)
    rkB_sm = lerp(rkB3, rkB4, wy, -2000, 1100, "RGB", "RGB")
    rkN_sm = lerp(rkN3, rkN4, wy, -2000, 1200, "RGB", "RGB")
    rkB_mix = lerp(rkB_big, rkB_sm, 0.3, -1850, 650)
    # coulures : bruit etire a la verticale (6 m de large, 45 m de haut), assombrit la paroi par bandes
    stx = node(unreal.MaterialExpressionAppendVector, -2700, 1400)
    link(op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionAdd, mask(wp, -2850, 1400, r=True), mask(wp, -2850, 1450, g=True), -2780, 1420), 600.0, -2650, 1400), stx, "A")
    link(op(unreal.MaterialExpressionDivide, z, 4500.0, -2650, 1480), stx, "B")
    streak_t = sample(tex(SURF + MO + "B"), stx, "B", -2300, 1450)
    streak = ramp(streak_t, 0.08, 0.30, -2000, 1450, "R")
    shade = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, streak, 0.3, -1850, 1450), 0.72, -1750, 1450)
    gx_ = op(unreal.MaterialExpressionDivide, mask(wp, -2850, 1600, r=True), GW_X, -2700, 1600)
    gy_ = op(unreal.MaterialExpressionDivide, mask(wp, -2850, 1700, g=True), GW_Y, -2700, 1700)
    sy_ = node(unreal.MaterialExpressionSine, -2550, 1700, period=1.0)
    link(gy_, sy_, "")
    sx_ = node(unreal.MaterialExpressionSine, -2250, 1600, period=1.0)
    link(op(unreal.MaterialExpressionAdd, gx_, op(unreal.MaterialExpressionMultiply, sy_, GW_A, -2450, 1700), -2350, 1600), sx_, "")
    gw = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, sx_, 0.5, -2150, 1600), 0.5, -2050, 1600)
    grey = lerp(col(*[c * GRES_BRIGHT for c in GRES_RED], -2000, 1550), col(*[c * GRES_BRIGHT for c in GRES_PALE], -2000, 1650), gw, -1850, 760)
    rkB = op(unreal.MaterialExpressionMultiply, op(unreal.MaterialExpressionMultiply, rkB_mix, grey, -1700, 650), shade, -1600, 650)
    # relief de la roche accentue (x et y du normal doubles) : la paroi ne doit pas paraitre lisse
    rkN = op(unreal.MaterialExpressionMultiply, lerp(rkN_big, rkN_sm, 0.35, -1950, 800), col(2.0, 2.0, 1.0, -1950, 880), -1850, 800)

    # masques de la zone de depart (R sentier, G clairiere, B sous-bois, A sable sec) sur l'emprise
    x0, y0, x1, y1 = PTS["emprise_cm"]
    org = node(unreal.MaterialExpressionConstant2Vector, -2850, -1500, r=-x0, g=-y0)
    ext = node(unreal.MaterialExpressionConstant2Vector, -2850, -1400, r=x1 - x0, g=y1 - y0)
    muv = op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionAdd, xy, org, -2700, -1500), ext, -2550, -1500)
    mk = node(unreal.MaterialExpressionTextureSample, -2300, -1500, texture=masks,
              sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    link(muv, mk, "UVs")
    mu, mv = mask(muv, -2400, -1700, r=True), mask(muv, -2400, -1600, g=True)
    om_u = node(unreal.MaterialExpressionOneMinus, -2250, -1700)
    link(mu, om_u, "")
    om_v = node(unreal.MaterialExpressionOneMinus, -2250, -1600)
    link(mv, om_v, "")
    edge = op(unreal.MaterialExpressionMin, op(unreal.MaterialExpressionMin, mu, om_u, -2100, -1700), op(unreal.MaterialExpressionMin, mv, om_v, -2100, -1600), -1950, -1650)
    inside = node(unreal.MaterialExpressionSaturate, -1700, -1650)
    link(op(unreal.MaterialExpressionMultiply, edge, 60.0, -1820, -1650), inside, "")
    # second masque (8 dec.) : R lit de l'eau (fleuve, claire, bassin, ruisseau, foret inondee), G berge (fondu 1-7 m) : l'herbe du
    # terrain poussait a travers la surface du ruisseau, l'humidite ci-dessous ne valant qu'au niveau de la mer
    m_eau = m_berge = m_nu = None
    if masks2:
        mk2 = node(unreal.MaterialExpressionTextureSample, -2300, -1250, texture=masks2,
                   sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        link(muv, mk2, "UVs")
        m_eau = op(unreal.MaterialExpressionMultiply, mk2, inside, -1950, -1250, "R")
        m_berge = op(unreal.MaterialExpressionMultiply, mk2, inside, -1950, -1180, "G")
        m_nu = op(unreal.MaterialExpressionMultiply, mk2, inside, -1950, -1110, "B")   # essai 18 : terre nue autour des pierres
    mR = op(unreal.MaterialExpressionMultiply, mk, inside, -1950, -1450, "R")
    mG = op(unreal.MaterialExpressionMultiply, mk, inside, -1950, -1380, "G")
    mB = op(unreal.MaterialExpressionMultiply, mk, inside, -1950, -1310, "B")
    mA = op(unreal.MaterialExpressionMultiply, mk, 1.0, -1950, -1240, "A")

    # poids
    sand_low = node(unreal.MaterialExpressionOneMinus, -1900, -1100)
    link(ramp(zm, 2.0, 3.5, -2200, -1100), sand_low, "")
    sand_dry = lerp(sand_low, mA, inside, -1750, -1150)
    wet_h = node(unreal.MaterialExpressionOneMinus, -1900, -1000)
    link(ramp(zm, 0.1, 0.9, -2200, -1000), wet_h, "")
    no_forest = node(unreal.MaterialExpressionOneMinus, -1900, -950)
    link(mB, no_forest, "")
    wet = op(unreal.MaterialExpressionMultiply, wet_h, no_forest, -1750, -1000)
    moss_w = ramp(macro, 0.18, 0.32, -2000, -1250, "R")
    rock_w = node(unreal.MaterialExpressionOneMinus, -1900, 900)
    link(ramp(nz, 0.6, 0.8, -2200, 900), rock_w, "")

    # couleurs
    SD = SAND_DIR + "/T_tedndbsq_2K_"
    u_sd = uvw(2.2, -1950)
    sdB, sdN, sdO = sample(tex(SD + "B"), u_sd, "B", -2300, -1950), sample(tex(SD + "N"), u_sd, "N", -2300, -1850), sample(tex(SD + "ORM"), u_sd, "ORM", -2300, -1750)
    sdB2 = sample(tex(SD + "B"), uvw(9.5, -2050), "B", -2300, -2050)
    # deux echelles melangees + variation large (meme bruit que la mousse) pour ne pas voir la tuile de 2,2 m
    sd_mix = lerp(sdB, sdB2, 0.35, -2000, -1950, "RGB", "RGB")
    sd_var = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, macro, 0.35, -1900, -1880, "R"), 0.86, -1800, -1880)
    sand = op(unreal.MaterialExpressionMultiply, sd_mix, sd_var, -1450, -760)
    wet_sand = op(unreal.MaterialExpressionMultiply, sand, col(0.50, 0.48, 0.45, -1450, -680), -1350, -700)
    path_col = op(unreal.MaterialExpressionMultiply, paB, 0.8, -1700, -300, OB)
    c1 = lerp(flB, moB, moss_w, -1500, -900, OB, OB)
    c2 = lerp(c1, sand, sand_dry, -1300, -900)
    c3 = lerp(c2, wet_sand, wet, -1150, -900)
    c4 = lerp(c3, grB, mG, -1000, -900, "", OB)
    c5 = lerp(c4, path_col, mR, -850, -900)
    # mousse sur la roche, par taches (meme bruit large que le sol)
    moss_rock = node(unreal.MaterialExpressionSaturate, -900, -1100)
    link(op(unreal.MaterialExpressionSubtract, op(unreal.MaterialExpressionMultiply, macro, 2.2, -1100, -1100, "R"), 0.55, -1000, -1100), moss_rock, "")
    rock_col = lerp(rkB, op(unreal.MaterialExpressionMultiply, moB, 0.7, -1000, -1000, OB), op(unreal.MaterialExpressionMultiply, moss_rock, 0.75, -850, -1100), -800, -1050)
    c6 = lerp(c5, rock_col, rock_w, -700, -900)
    mel.connect_material_property(c6, "", unreal.MaterialProperty.MP_BASE_COLOR)

    flat = col(0.0, 0.0, 1.0, -1700, 100)
    sand_n = lerp(flat, sdN, 0.8, -1500, 100, "", "RGB")
    n1 = lerp(flN, moN, moss_w, -1500, 0, "RGB", "RGB")
    n2 = lerp(n1, sand_n, sand_dry, -1300, 0)
    n3 = lerp(n2, lerp(flat, sdN, 0.35, -1300, 120, "", "RGB"), wet, -1150, 0)
    n4 = lerp(n3, grN, op(unreal.MaterialExpressionMax, mG, mR, -1300, 200), -1000, 0, "", "RGB")
    n5 = lerp(n4, rkN, rock_w, -700, 0)
    mel.connect_material_property(n5, "", unreal.MaterialProperty.MP_NORMAL)

    r1 = lerp(flO, moO, moss_w, -1500, 300, "G", "G")
    r2 = lerp(r1, sdO, sand_dry, -1300, 300, "", "G")
    r3 = lerp(r2, const(0.32, -1300, 400), wet, -1150, 300)
    r4 = lerp(r3, grO, mG, -1000, 300, "", "G")
    r5 = lerp(r4, const(0.8, -850, 400), rock_w, -700, 300)
    mel.connect_material_property(r5, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # herbe du terrain (8 dec.) : comme la matiere de demo du pack (M_Landscape_RainForest), les 10 types d herbe du GrassTool
    # poussent par le sol (herbe, fougeres, feuilles mortes, petites pierres) ; sans eux "pas d herbe" (Hugo). Poids = ceux des
    # couches de couleur ci-dessus (lerp successifs), roche et sable exclus. Les cartes d herbe sont construites a la fin.
    GT = "/Game/RainforestPack/Procedural/GrassTool/"
    if eal.does_asset_exist(GT + "GT_Forest_Grass"):
        try:
            def om(src, x, y):
                o = node(unreal.MaterialExpressionOneMinus, x, y)
                link(src, o, "")
                return o

            def mul(a, b, x, y):
                return op(unreal.MaterialExpressionMultiply, a, b, x, y)
            no_rock, no_path, no_clear = om(rock_w, -1500, 1900), om(mR, -1500, 1980), om(mG, -1500, 2060)
            wet_g = wet
            if m_eau is not None:
                wet_g = op(unreal.MaterialExpressionMax, wet, m_berge, -1600, 2140)   # berges du ruisseau et du fleuve aussi
            no_wet, no_sand = om(wet_g, -1500, 2140), om(sand_dry, -1500, 2220)
            soil = mul(mul(mul(mul(no_rock, no_path, -1350, 1900), no_clear, -1250, 1900), no_wet, -1150, 1900), no_sand, -1050, 1900)
            soil = mul(soil, no_sand, -1000, 1960)   # 8 dec. : (1 - sable)^2, plus de tapis d herbe et de fougeres jusqu a la plage
            no_eau = om(m_eau, -1500, 2380) if m_eau is not None else None
            if no_eau is not None:
                soil = mul(soil, no_eau, -1000, 2020)   # rien dans les lits de l eau
            no_nu = om(m_nu, -1500, 2460) if m_nu is not None else None
            if no_nu is not None:
                soil = mul(soil, no_nu, -1000, 2080)   # essai 18 : terre nue autour des pierres, cailloux et roches ramassables
            w_forest = mul(soil, om(moss_w, -1150, 2000), -950, 1900)
            w_field = mul(soil, moss_w, -950, 2000)
            w_clear = mul(mul(mG, no_path, -1350, 2100), no_rock, -950, 2100)
            w_path = mul(mR, no_rock, -950, 2200)
            w_wet = mul(mul(mul(wet_g, no_clear, -1350, 2300), no_path, -1250, 2300), no_rock, -950, 2300)
            if no_eau is not None:
                w_clear, w_path, w_wet = mul(w_clear, no_eau, -850, 2100), mul(w_path, no_eau, -850, 2200), mul(w_wet, no_eau, -850, 2300)
            if no_nu is not None:
                w_clear, w_path, w_wet = mul(w_clear, no_nu, -750, 2100), mul(w_path, no_nu, -750, 2200), mul(w_wet, no_nu, -750, 2300)
            groups = {"Foret": (w_forest, ("GT_Forest_Grass", "GT_Forest_Ferns", "GT_Forest_Ground_Small", "GT_Forest_Rocks")),
                      "Litiere": (w_field, ("GT_ForestField_Grass", "GT_ForestField_Ferns", "GT_ForestField_Leaves")),
                      "Clairiere": (w_clear, ("GT_GroundGrass",)), "Sentier": (w_path, ("GT_GroundPath",)), "Berge": (w_wet, ("GT_RiverDirt",))}
            go = node(unreal.MaterialExpressionLandscapeGrassOutput, -500, 2000)
            inputs = []
            for grp, (w, names) in groups.items():
                for nm in names:
                    gt = eal.load_asset(GT + nm)
                    if gt:
                        gi = unreal.GrassInput()
                        gi.set_editor_property("name", nm[3:])
                        gi.set_editor_property("grass_type", gt)
                        inputs.append((w, nm[3:], gi))
            go.set_editor_property("grass_types", [gi for _, _, gi in inputs])
            for w, nm, _ in inputs:
                link(w, go, nm)
            log("herbe du terrain : %d types du pack branches (%s)" % (len(inputs), ", ".join(nm for _, nm, _ in inputs)))
        except Exception as e:
            log("herbe du terrain : ECHEC %s" % e)
    mel.recompile_material(m)
    eal.save_asset(MAT)
    return eal.load_asset(MAT)


masks = import_masks()
masks2 = import_masks2()
import_sand()
ground = build_ground_material(masks, masks2)
log("matiere du sol : %s" % ground.get_path_name())

# ------------------------------------------------------------------ carte
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
removed = 0
for a in ell.get_all_level_actors():
    fp = str(a.get_folder_path())
    lab = a.get_actor_label()
    if fp.startswith("Depart") or (fp == "Ile/Reperes" and lab != "Barque_provisoire"):
        ell.destroy_actor(a)
        removed += 1
log("acteurs retires : %d" % removed)
land = None
for a in ell.get_all_level_actors():
    if isinstance(a, unreal.Landscape):
        land = a
if land:
    land.set_editor_property("landscape_material", ground)
    ST.update_landscape_now(land)
    log("sol : %s" % land.get_actor_label())

# ------------------------------------------------------------------ vegetation et objets en instances
# places degagees (cm) : bouche de G1, barque, pied de la cascade, terrasse, pirogue
CLEAR = [(EAU["porche"]["x_cm"], EAU["porche"]["y_cm"], 1500.0), (REP["barque"][0] * 100, REP["barque"][1] * 100, 1000.0),
         (EAU["cascade_pied_cm"][0], EAU["cascade_pied_cm"][1], 1800.0), (REP["terrasse"][0] * 100, REP["terrasse"][1] * 100, 1000.0),
         (REP["pirogue"][0] * 100, REP["pirogue"][1] * 100, 600.0), (REP["bassin"][0] * 100, REP["bassin"][1] * 100, 3300.0)]
geants = PTS["geants"]
cl = REP["clairiere"]
choppable = []
total = 0
for fam, rows in INST.items():
    if fam in pose_pierres.FAMILLES:
        continue   # pierres, cailloux et roches : poses plus bas par pose_pierres.poser
    if fam not in FAM:
        log("famille sans maillage : %s" % fam)
        continue
    meshes, mode, sink, c0, c1, shadow, coll = FAM[fam]
    meshes = [m for m in meshes if m]
    if not meshes:
        log("famille %s : aucun maillage trouve" % fam)
        continue
    buckets = {}
    small = fam in ("herbe", "fougere", "debris", "herbe_plage", "noix_coco", "couvre_sol")
    for row in rows:
        if any(math.hypot(row[0] - cx, row[1] - cy) < (rr * 0.6 if small and rr < 3000 else rr) for cx, cy, rr in CLEAR):
            continue
        if fam == "arbre_moyen" and len(choppable) < 70 and math.hypot(row[0] / 100 - cl[0], row[1] / 100 - cl[1]) < 140:
            choppable.append(row)
            continue
        m = pick_mesh(meshes, mode, row[4])
        buckets.setdefault(m, []).append(transform_for(m, mode, row, sink))
    for m, ts in buckets.items():
        ST.spawn_instanced_mesh_actor(world, m, ts, "Depart_%s_%s" % (fam, m.get_name()), "Depart/Vegetation/" + fam,
                                      c0 * 100.0, c1 * 100.0, shadow, coll)
        total += len(ts)
log("instances posees : %d" % total)

# arbres geants : fromagers (Ceiba, le geant de l'Amazonie, contreforts au pied) de 40 a 48 m, lierres pendus aux
# premieres branches, rochers moussus au pied
liana = obj3d("Long_Liana_Stem_wdoicd0")[0]
mossy = obj3d("Mossy_Rock_tjtsfbpfa")[0]
g_tr, r_tr, gi_tr = [], [], {}
for gx, gy, gz in geants:
    h = rng.uniform(40.0, 48.0)
    g_tr.append(transform_for(CEIBA, "h", [gx, gy, gz, rng.uniform(0, 360), h, 0, 0], 0.8))
    for k in range(7 if RF_IVY else 0):
        a = rng.uniform(0, 2 * math.pi)
        rr = rng.uniform(3.5, 8.0) * 100
        iv = RF_IVY[rng.randrange(len(RF_IVY))]
        ln = rng.uniform(6.0, 11.0)
        top = h * rng.uniform(0.42, 0.55)                  # sous les premieres grosses branches
        gi_tr.setdefault(iv, []).append(transform_for(iv, "h", [gx + math.cos(a) * rr, gy + math.sin(a) * rr, gz + (top - ln) * 100.0, rng.uniform(0, 360), ln, 0, 0], 0.0))
    for k in range(3):
        a = rng.uniform(0, 2 * math.pi)
        rr = rng.uniform(5.0, 8.0) * 100
        mm = (RF_MOSSROCK or [mossy])[rng.randrange(len(RF_MOSSROCK or [mossy]))]
        r_tr.append((mm, transform_for(mm, "d", [gx + math.cos(a) * rr, gy + math.sin(a) * rr, gz, rng.uniform(0, 360), rng.uniform(1.5, 3.0), 0, 0], 0.3)))
ST.spawn_instanced_mesh_actor(world, CEIBA, g_tr, "Depart_Geants", "Depart/Geants", 0, 0, True, True)
for iv, ts in gi_tr.items():
    ST.spawn_instanced_mesh_actor(world, iv, ts, "Depart_Geants_Lierres_" + iv.get_name(), "Depart/Geants", 0, 30000, False, False)
# lianes pendues au rebord des falaises : retirees, la tige raide se lisait comme des piquets devant les falaises de gres
lf = []
for x, y, ztop, yaw, h in []:
    lf.append(transform_for(liana, "h", [x, y, ztop - h * 100.0, yaw, h, 0, 0], -0.3))
if lf:
    ST.spawn_instanced_mesh_actor(world, liana, lf, "Depart_Falaise_Lianes", "Depart/Vegetation/liane", 0, 40000, False, False)
log("lianes de falaise : %d" % len(lf))
rb_g = {}
for mm, t in r_tr:
    rb_g.setdefault(mm, []).append(t)
for mm, ts in rb_g.items():
    ST.spawn_instanced_mesh_actor(world, mm, ts, "Depart_Geants_Rochers_" + mm.get_name(), "Depart/Geants", 0, 25000, True, True)
log("arbres geants : %d (%s)" % (len(g_tr), CEIBA.get_name()))

# pierres ramassables (Stone), cailloux (Pebble, 1 a 3) et roches portees a deux mains (ASelvaRock) : voir pose_pierres.py.
# Les cailloux et les roches ne sont poses que si le code de feat/pierres est dans la branche (sinon le journal le dit).
n_pierres = pose_pierres.poser(world, INST, CLEAR, log)
log("pierres ramassables : %d, cailloux : %d, roches : %d" % (n_pierres["pierre"], n_pierres["caillou"], n_pierres["roche"]))

# arbres a abattre autour du camp (ASelvaTree : la hache les fait tomber et donne des buches)
for row in choppable:
    x, y, z, yaw, size = row[:5]
    m = pick_mesh(RF_CHOP, "h", size) if RF_CHOP else SHRUB_TREES[rng.randrange(2)]
    pre, lo, hh, dm = mesh_info(m)
    s = size * 100.0 / max(hh, 1.0)
    t = ell.spawn_actor_from_class(unreal.SelvaTree, V(x, y, z - 30.0), rot(0, yaw, 0))
    t.set_editor_property("model_mesh", m)
    t.set_editor_property("model_scale", s)
    t.set_editor_property("model_z_offset", -lo * s)
    t.set_editor_property("trunk_height", size * 100.0 * 0.45)
    t.set_actor_label("Depart_Arbre_%03d" % len(choppable))
    t.set_folder_path("Depart/Arbres_abattables")
log("arbres a abattre : %d" % len(choppable))

# particules d'ambiance du Rain Forest Pack (comme sa demo) : feuilles qui tombent au-dessus des sentiers de foret,
# poussiere dans la lumiere autour des arbres geants
LEAF_PS, DUST_PS = "/Game/RainforestPack/ParticleSystems/P_LeafFallen", "/Game/RainforestPack/ParticleSystems/P_AmbientDust"
n_ps = 0
if eal.does_asset_exist(LEAF_PS):
    lps = eal.load_asset(LEAF_PS)
    for nm_, pts_ in PTS["sentiers"].items():
        for q in pts_[6::9]:
            if any(math.hypot(q[0] - cx, q[1] - cy) < rr for cx, cy, rr in CLEAR) or q[2] < 150.0:
                continue
            if spawn_emitter(lps, V(q[0], q[1], q[2] + 600.0), "Depart_Feuilles_%s_%d" % (nm_, n_ps), "Depart/Ambiance"):
                n_ps += 1
if eal.does_asset_exist(DUST_PS):
    dps = eal.load_asset(DUST_PS)
    for gx, gy, gz in geants:
        if spawn_emitter(dps, V(gx + 600.0, gy, gz + 250.0), "Depart_Poussiere_%d" % n_ps, "Depart/Ambiance"):
            n_ps += 1
log("particules d'ambiance : %d" % n_ps)

# ------------------------------------------------------------------ eau
WATER = eal.load_asset("/Game/Materials/M_SelvaWater")
FALL = eal.load_asset("/Game/Materials/M_SelvaWaterfall")

# eau du bassin et du ruisseau : eau du jeu (single layer water) propre a la zone, plus sombre et verte que M_SelvaWater
# (qui paraissait blanche : ciel reflete sur une surface plate et eau trop diffusante), vaguelettes en mouvement.
WATER_D = "/Game/Ile/Depart/M_Depart_Eau"
WN = "/Game/Ile/Depart/T_Depart_EauNormale"


def build_basin_water():
    if not eal.does_asset_exist(WN):
        src = unreal.load_asset("/DatasmithContent/Materials/Water/Textures/T_WaterNormal01_N.T_WaterNormal01_N")
        log("eau : normale source %s" % src)
        if src:
            tools.duplicate_asset("T_Depart_EauNormale", "/Game/Ile/Depart", src)
            eal.save_asset(WN)
    if eal.does_asset_exist(WATER_D):
        eal.delete_asset(WATER_D)
    m = tools.create_asset("M_Depart_Eau", "/Game/Ile/Depart", unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def col(r, g, b, x, y):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(r, g, b, 1.0))

    wp = node(unreal.MaterialExpressionWorldPosition, -1400, 0)
    nt = eal.load_asset(WN)
    samples = []
    for i, (size_m, sx, sy) in enumerate(((5.5, 0.018, 0.011), (13.0, -0.009, 0.014))):
        div = node(unreal.MaterialExpressionDivide, -1250, i * 220, const_b=size_m * 100.0)
        mel.connect_material_expressions(wp, "", div, "A")
        msk = node(unreal.MaterialExpressionComponentMask, -1120, i * 220, r=True, g=True, b=False, a=False)
        mel.connect_material_expressions(div, "", msk, "")
        pan = node(unreal.MaterialExpressionPanner, -980, i * 220, speed_x=sx, speed_y=sy)
        mel.connect_material_expressions(msk, "", pan, "Coordinate")
        t = node(unreal.MaterialExpressionTextureSample, -820, i * 220, texture=nt, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pan, "", t, "UVs")
        samples.append(t)
    add = node(unreal.MaterialExpressionAdd, -600, 100)
    mel.connect_material_expressions(samples[0], "RGB", add, "A")
    mel.connect_material_expressions(samples[1], "RGB", add, "B")
    nrm = node(unreal.MaterialExpressionLinearInterpolate, -450, 100, const_alpha=0.55)
    mel.connect_material_expressions(col(0.0, 0.0, 1.0, -600, 250), "", nrm, "A")
    mel.connect_material_expressions(add, "", nrm, "B")
    mel.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(col(0.015, 0.04, 0.035, -450, -200), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(node(unreal.MaterialExpressionConstant, -450, -100, r=0.06), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(node(unreal.MaterialExpressionConstant, -450, -20, r=0.08), "", unreal.MaterialProperty.MP_SPECULAR)   # reflet du ciel limite : sous 0,02 de F0 le moteur attenue aussi le Fresnel rasant (le bassin ne blanchit plus de loin)
    out = node(unreal.MaterialExpressionSingleLayerWaterMaterialOutput, -200, 400)
    for pin, v in (("ScatteringCoefficients", col(0.012, 0.035, 0.03, -450, 380)), ("AbsorptionCoefficients", col(0.55, 0.16, 0.2, -450, 480)),
                   ("PhaseG", node(unreal.MaterialExpressionConstant, -450, 580, r=0.25))):
        try:
            log("eau : entree %s reliee : %s" % (pin, mel.connect_material_expressions(v, "", out, pin)))
        except Exception as e:
            log("eau : entree %s : %s" % (pin, e))
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    mel.recompile_material(m)
    eal.save_asset(WATER_D)
    return eal.load_asset(WATER_D)


BASIN = build_basin_water()



def mesh_from(d, name, mat):
    verts = [V(*p) for p in d["vertices"]]
    uvs = [unreal.Vector2D(u, v) for u, v in d["uvs"]]
    cols = [unreal.LinearColor(*c) for c in d["colors"]]
    nrms = [V(*n) for n in d["normals"]]
    t = d["triangles"]
    tris = [t[k + o] for k in range(0, len(t), 3) for o in (0, 2, 1)]     # sens d'Unreal : face visible vers le haut
    m = ST.create_static_mesh_asset(OUT, name, verts, tris, uvs, cols, nrms, mat, False)
    eal.save_asset(OUT + "/" + name)
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
    a.static_mesh_component.set_static_mesh(m)
    a.static_mesh_component.set_collision_profile_name("NoCollision")
    a.static_mesh_component.set_cast_shadow(False)
    a.set_actor_label("Depart_" + name)
    a.set_folder_path("Depart/Eau")
    return a


CHUTE = json.load(open(os.path.join(D, "depart_chute.json"), encoding="utf-8")) if os.path.exists(os.path.join(D, "depart_chute.json")) else None
CHUTE_MAT = "/Game/Ile/Depart/M_Depart_Chute"


def build_fall_material():
    """Eau de la chute (concept art de Hugo) : blanche, translucide, en stries qui defilent vers le bas ; filets (R = 1)
    stries longues et rapides, voiles sur les gradins (R = 0) plus courtes et plus lentes ; alpha des sommets = couverture."""
    if eal.does_asset_exist(CHUTE_MAT):
        eal.delete_asset(CHUTE_MAT)
    m = tools.create_asset("M_Depart_Chute", "/Game/Ile/Depart", unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    try:
        m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
    except Exception as e:
        log("chute : eclairage translucide %s" % e)

    def nd(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k_, v_ in props.items():
            e.set_editor_property(k_, v_)
        return e

    NOISE_T = eal.load_asset("/Engine/EngineMaterials/Good64x64TilingNoiseHighFreq")
    WATER_T = "/Game/RainforestPack/Textures/Water/T_Water_D"
    rf_water = eal.does_asset_exist(WATER_T)
    if rf_water:                                       # stries d'eau du Rain Forest Pack (texture de sa cascade)
        NOISE_T = eal.load_asset(WATER_T)
    ST_NOISE = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if rf_water else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE
    tc = nd(unreal.MaterialExpressionTextureCoordinate, -1600, 0)
    vc = nd(unreal.MaterialExpressionVertexColor, -1600, 400)
    outs = []
    for i, (sx, sy, sp) in enumerate(((0.55, 0.045, 0.75), (1.1, 0.12, 0.42), (0.9, 0.22, 0.22))):
        mul = nd(unreal.MaterialExpressionMultiply, -1400, i * 200)
        mel.connect_material_expressions(tc, "", mul, "A")
        mel.connect_material_expressions(nd(unreal.MaterialExpressionConstant2Vector, -1550, i * 200 + 80, r=sx, g=sy), "", mul, "B")
        pan = nd(unreal.MaterialExpressionPanner, -1250, i * 200, speed_x=0.0, speed_y=-sp)
        mel.connect_material_expressions(mul, "", pan, "Coordinate")
        t = nd(unreal.MaterialExpressionTextureSample, -1100, i * 200, texture=NOISE_T, sampler_type=ST_NOISE)
        mel.connect_material_expressions(pan, "", t, "UVs")
        outs.append(t)
    fall_p = nd(unreal.MaterialExpressionMultiply, -900, 0)            # filets : deux stries longues
    mel.connect_material_expressions(outs[0], "R", fall_p, "A")
    mel.connect_material_expressions(outs[1], "R", fall_p, "B")
    veil_p = nd(unreal.MaterialExpressionMultiply, -900, 250)          # voiles : stries courtes, plus d'ecume
    mel.connect_material_expressions(outs[1], "R", veil_p, "A")
    mel.connect_material_expressions(outs[2], "R", veil_p, "B")
    pat = nd(unreal.MaterialExpressionLinearInterpolate, -750, 100)
    mel.connect_material_expressions(veil_p, "", pat, "A")
    mel.connect_material_expressions(fall_p, "", pat, "B")
    mel.connect_material_expressions(vc, "R", pat, "Alpha")
    # voiles (R = 0) : gain 3,8 + 0,22 (essai 4, juste) ; filets (R = 1) : gain plus bas pour garder les stries
    # visibles (a 3,8 les filets saturaient en deux planches blanches unies)
    k_l = nd(unreal.MaterialExpressionLinearInterpolate, -700, 300, const_a=3.8, const_b=2.6)
    mel.connect_material_expressions(vc, "R", k_l, "Alpha")
    a_l = nd(unreal.MaterialExpressionLinearInterpolate, -700, 400, const_a=0.22, const_b=0.3)
    mel.connect_material_expressions(vc, "R", a_l, "Alpha")
    k_ = nd(unreal.MaterialExpressionMultiply, -600, 100)
    mel.connect_material_expressions(pat, "", k_, "A")
    mel.connect_material_expressions(k_l, "", k_, "B")
    add = nd(unreal.MaterialExpressionAdd, -500, 100)
    mel.connect_material_expressions(k_, "", add, "A")
    mel.connect_material_expressions(a_l, "", add, "B")
    satn = nd(unreal.MaterialExpressionSaturate, -400, 100)
    mel.connect_material_expressions(add, "", satn, "")
    op_ = nd(unreal.MaterialExpressionMultiply, -300, 200)
    mel.connect_material_expressions(satn, "", op_, "A")
    mel.connect_material_expressions(vc, "A", op_, "B")
    op2 = nd(unreal.MaterialExpressionMultiply, -200, 200, const_b=0.92)
    mel.connect_material_expressions(op_, "", op2, "A")
    mel.connect_material_property(op2, "", unreal.MaterialProperty.MP_OPACITY)
    white = nd(unreal.MaterialExpressionConstant3Vector, -400, -200, constant=unreal.LinearColor(0.82, 0.87, 0.88, 1.0))
    # clarte modulee par les stries (eau plus dense = plus blanche) : la chute ne se lit plus comme un faisceau uni
    shade_ = nd(unreal.MaterialExpressionMultiply, -500, -300, const_b=0.45)
    mel.connect_material_expressions(pat, "", shade_, "A")
    shade2 = nd(unreal.MaterialExpressionAdd, -420, -300, const_b=0.68)
    mel.connect_material_expressions(shade_, "", shade2, "A")
    wcol = nd(unreal.MaterialExpressionMultiply, -330, -250)
    mel.connect_material_expressions(white, "", wcol, "A")
    mel.connect_material_expressions(shade2, "", wcol, "B")
    mel.connect_material_property(wcol, "", unreal.MaterialProperty.MP_BASE_COLOR)
    em = nd(unreal.MaterialExpressionMultiply, -250, -100, const_b=0.14)
    mel.connect_material_expressions(wcol, "", em, "A")
    mel.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(nd(unreal.MaterialExpressionConstant, -250, 0, r=0.3), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(m)
    eal.save_asset(CHUTE_MAT)
    return eal.load_asset(CHUTE_MAT)


mesh_from(EAU["cascade"], "SM_Depart_Cascade", BASIN if CHUTE else FALL)   # ruisseau du plateau jusqu'a la levre
if CHUTE:
    mesh_from(CHUTE["rideau"], "SM_Depart_Chute", build_fall_material())
    log("chute : rideau de %d sommets (filets puis voiles), levre a %.1f m, impact a %.1f m"
        % (len(CHUTE["rideau"]["vertices"]), CHUTE["levre_cm"][2] / 100.0, CHUTE["impact_m"]))
mesh_from(EAU["ruisseau"], "SM_Depart_Ruisseau", BASIN)
mesh_from(EAU["bassin"], "SM_Depart_Bassin", BASIN)
# la mer et le fleuve : eau opaque turquoise sombre (l'eau du jeu sur un plan de plusieurs km renvoie un ciel blanc) ;
# le bassin de la cascade prend l'eau du jeu
SEA = "/Game/Ile/MI_Ile_Mer"
if not eal.does_asset_exist(SEA):
    sea = tools.create_asset("MI_Ile_Mer", "/Game/Ile", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(sea, eal.load_asset("/Game/Blockout/M_Bloc"))
    mel.set_material_instance_vector_parameter_value(sea, "Couleur", unreal.LinearColor(0.010, 0.075, 0.085, 1.0))
    eal.save_asset(SEA)
for a in ell.get_all_level_actors():
    if a.get_actor_label().startswith("Eau_") and isinstance(a, unreal.StaticMeshActor):
        if a.get_actor_label() == "Eau_bassin_cascade":
            ell.destroy_actor(a)          # remplace par le maillage du bassin (bords qui suivent le terrain)
        else:
            a.static_mesh_component.set_material(0, eal.load_asset(SEA))
# volumes de nage (ASelvaWaterVolume, memes regles d'apnee que l'eau des grottes) : mer, lacs, bassin de la cascade.
# Le haut de chaque boite est la surface ; la boite par defaut fait 20 x 20 x 6 m, on l'etire par l'echelle.
def swim_volume(name, x_cm, y_cm, top_cm, hx_cm, hy_cm, depth_cm):
    v = ell.spawn_actor_from_class(unreal.SelvaWaterVolume, V(x_cm, y_cm, top_cm - depth_cm * 0.5), rot())
    v.set_actor_scale3d(V(hx_cm / 1000.0, hy_cm / 1000.0, depth_cm * 0.5 / 300.0))
    v.set_actor_label(name)
    v.set_folder_path("Depart/Nage")
    return v


swim_volume("Nage_Mer", 0.0, 0.0, 0.0, (META["taille_m"][0] + 4000.0) * 50.0, (META["taille_m"][1] + 4000.0) * 50.0, 8000.0)
for lk in META["lacs"]:
    swim_volume("Nage_" + lk["nom"], lk["centre_m"][0] * 100.0, lk["centre_m"][1] * 100.0, lk["niveau_m"] * 100.0,
                lk["taille_m"][0] * 50.0, lk["taille_m"][1] * 50.0, 3000.0)
swim_volume("Nage_Bassin", REP["bassin"][0] * 100.0, REP["bassin"][1] * 100.0, META["bassin_cascade_niveau_m"] * 100.0, 3600.0, 3600.0, 1200.0)
# baie du cirque : boite dans l'axe bassin -> levre (le bassin remonte jusqu'au pied de la chute)
_lx, _ly = EAU["cascade_haut_cm"][0], EAU["cascade_haut_cm"][1]
_bx, _by = REP["bassin"][0] * 100.0, REP["bassin"][1] * 100.0
_nb = swim_volume("Nage_Baie", 0.5 * (_lx + _bx), 0.5 * (_ly + _by), META["bassin_cascade_niveau_m"] * 100.0,
                  0.5 * math.hypot(_lx - _bx, _ly - _by) + 600.0, 3000.0, 1200.0)
_nb.set_actor_rotation(rot(0.0, math.degrees(math.atan2(_ly - _by, _lx - _bx))), False)
log("volumes de nage : mer, %d lacs, bassin" % len(META["lacs"]))
# brume au pied de la chute : a l'impact des filets sur les gradins et a l'entree de l'eau dans le bassin
# (legere : plus dense, elle grisait tout le gres du cirque, essai 5)
foot = EAU["cascade_pied_cm"]
BRUMES = CHUTE["brume"] if CHUTE else [[foot[0], foot[1], foot[2] + 600.0, 14.0]]
for ib, (bx_, by_, bz_, br_) in enumerate(BRUMES):
    try:
        fog = ell.spawn_actor_from_class(unreal.LocalFogVolume, V(bx_, by_, bz_ + br_ * 25.0), rot())
        fog.set_actor_scale3d(V(br_, br_, br_ * 0.6))
        fc = fog.get_component_by_class(unreal.LocalFogVolumeComponent)
        for k, v in (("radial_fog_extinction", 0.016 if ib == 0 else 0.012), ("height_fog_extinction", 0.01), ("height_fog_falloff", 500.0),
                     ("fog_albedo", unreal.LinearColor(0.9, 0.93, 0.93, 1.0))):
            try:
                fc.set_editor_property(k, v)
            except Exception as e:
                log("brume %s : %s" % (k, e))
        fog.set_actor_label("Depart_Brume_cascade_%d" % ib)
        fog.set_folder_path("Depart/Eau")
    except Exception as e:
        log("brume impossible : %s" % e)
STEAM = "/Game/RainforestPack/ParticleSystems/P_Steam_Lit_MOD"
n_st = 0
if eal.does_asset_exist(STEAM):
    ps_ = eal.load_asset(STEAM)
    for ib, (bx_, by_, bz_, br_) in enumerate(BRUMES):
        for k in range(3):
            if spawn_emitter(ps_, V(bx_ + rng.uniform(-300, 300), by_ + rng.uniform(-300, 300), bz_ + 100.0), "Depart_Vapeur_cascade_%d_%d" % (ib, k), "Depart/Eau", 2.5):
                n_st += 1
    log("vapeur de la cascade : %d emetteurs" % n_st)


def tinted_mi(base, name, tint, bright=GRES_BRIGHT, sat=1.0):
    path = "/Game/Ile/Depart/" + name
    if not eal.does_asset_exist(path):
        tools.create_asset(name, "/Game/Ile/Depart", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi = eal.load_asset(path)
    mel.set_material_instance_parent(mi, base)
    mel.set_material_instance_vector_parameter_value(mi, "BaseColor Tint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Brightness", bright)
    mel.set_material_instance_scalar_parameter_value(mi, "Saturation", sat)
    eal.save_asset(path)
    return mi


# roches tombees de la paroi : meme gres chamois que la peau (texture Megascans presque desaturee puis teintee)
ROCK_TINT, ROCK_BRIGHT, ROCK_SAT = tuple(0.5 * (a + b) for a, b in zip(WALL_RED, WALL_PALE)), 1.5, 0.2


def retint(actor, mis):
    if not actor:
        log("teinte : acteur introuvable")
        return
    for c in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
        for i, mi in enumerate(mis):
            c.set_material(i, mi)


# rochers au pied et sur les bords de la chute (enfonces, une seule famille, teintes comme le gres)
cliff = obj3d("Sharp_Cliff_rcygn")[0]
rocks = obj3d("Forest_European_Broadleaf_Rock_L_06_xlnkecr")[0]
top = EAU["cascade_haut_cm"]
dx, dy = foot[0] - top[0], foot[1] - top[1]
L = math.hypot(dx, dy)
ux, uy = dx / L, dy / L
sx, sy = -uy, ux
rk = []
for side in (-1, 1):
    for t, off, sz in ((0.95, 11.0, 6.0), (1.05, 13.0, 7.5), (0.75, 9.0, 5.0)):
        px, py = top[0] + dx * t + sx * side * off * 100, top[1] + dy * t + sy * side * off * 100
        rk.append(transform_for(rocks, "d", [px, py, foot[2] - 150.0, rng.uniform(0, 360), sz, rng.uniform(-8, 8), rng.uniform(-8, 8)], 0.6))
ROCK_MI = [tinted_mi(sm.material_interface, "MI_Depart_Eboulis_%d" % i, ROCK_TINT, ROCK_BRIGHT, ROCK_SAT) for i, sm in enumerate(rocks.static_materials)]
log("parametres des Megascans : %s / %s" % ([str(n) for n in mel.get_vector_parameter_names(ROCK_MI[0])], [str(n) for n in mel.get_scalar_parameter_names(ROCK_MI[0])]))
if not CHUTE:
    retint(ST.spawn_instanced_mesh_actor(world, rocks, rk, "Depart_Cascade_Rochers", "Depart/Eau", 0, 30000, True, True), ROCK_MI)
# (les eboulis de gen_eau.py sont remplaces par ceux de gen_paroi.py, poses apres la paroi)

# paroi de gres d'un seul tenant (gen_paroi.py, demande de Hugo du 8 dec. : plus de blocs poses) : une peau de roche
# continue posee devant la paroi du terrain, sculptee en bancs de gres arrondis, grandes masses et ravines, avec ses
# surplombs. Maillages Nanite avec collision ; matiere M_Depart_Paroi (teinte du banc et masse dans les couleurs des
# sommets, mousse sur les replats). Rien sur le ruban de la cascade ni devant la bouche de G1 (la peau s'efface).
ctop, cfoot = EAU["cascade_haut_cm"], EAU["cascade_pied_cm"]


def dist_seg(px_, py_, a, b):
    ax, ay, bx_, by_ = a[0], a[1], b[0], b[1]
    vx, vy = bx_ - ax, by_ - ay
    t = max(0.0, min(1.0, ((px_ - ax) * vx + (py_ - ay) * vy) / max(vx * vx + vy * vy, 1.0)))
    return math.hypot(px_ - ax - vx * t, py_ - ay - vy * t)


# la matiere mere des Megascans doit servir aux instances et a Nanite (cadre du porche, rochers), sinon gris en jeu
MSB = eal.load_asset("/Game/Fab/Materials/Standard/M_MS_Base")
chg = False
for us in (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, unreal.MaterialUsage.MATUSAGE_NANITE):
    if not mel.has_material_usage(MSB, us):
        mel.set_material_usage(MSB, us)
        chg = True
if chg:
    mel.recompile_material(MSB)
    eal.save_loaded_asset(MSB)
    log("M_MS_Base : usages instances et Nanite ajoutes")

WALL_MAT = OUT + "/M_Depart_Paroi"


def build_wall_material():
    if eal.does_asset_exist(WALL_MAT):
        eal.delete_asset(WALL_MAT)
    m = tools.create_asset("M_Depart_Paroi", OUT, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k_, v_ in props.items():
            e.set_editor_property(k_, v_)
        return e

    def link(a, b, inp, out=""):
        mel.connect_material_expressions(a, out, b, inp)

    def const(v, x, y):
        return node(unreal.MaterialExpressionConstant, x, y, r=v)

    def op(cls, a, b, x, y, oa="", ob=""):
        n = node(cls, x, y)
        if isinstance(a, (int, float)):
            n.set_editor_property("const_a", float(a))
        else:
            link(a, n, "A", oa)
        if isinstance(b, (int, float)):
            n.set_editor_property("const_b", float(b))
        else:
            link(b, n, "B", ob)
        return n

    def lerp(a, b, alpha, x, y, oa="", ob="", oal=""):
        l_ = node(unreal.MaterialExpressionLinearInterpolate, x, y)
        link(a, l_, "A", oa)
        link(b, l_, "B", ob)
        if isinstance(alpha, (int, float)):
            l_.set_editor_property("const_alpha", float(alpha))
        else:
            link(alpha, l_, "Alpha", oal)
        return l_

    def col(c, x, y):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(c[0], c[1], c[2], 1.0))

    def sat(src, x, y, out=""):
        s_ = node(unreal.MaterialExpressionSaturate, x, y)
        link(src, s_, "", out)
        return s_

    SH = unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS

    def sample(texture, uv, kind, x, y):
        MST = unreal.MaterialSamplerType
        if kind == "auto":
            cs, srgb = texture.get_editor_property("compression_settings"), texture.get_editor_property("srgb")
            if cs in (unreal.TextureCompressionSettings.TC_GRAYSCALE, unreal.TextureCompressionSettings.TC_ALPHA):
                st = MST.SAMPLERTYPE_GRAYSCALE if srgb else MST.SAMPLERTYPE_LINEAR_GRAYSCALE
            elif cs == unreal.TextureCompressionSettings.TC_MASKS:
                st = MST.SAMPLERTYPE_MASKS
            else:
                st = MST.SAMPLERTYPE_COLOR if srgb else MST.SAMPLERTYPE_LINEAR_COLOR
        else:
            st = {"B": MST.SAMPLERTYPE_COLOR, "N": MST.SAMPLERTYPE_NORMAL, "ORM": MST.SAMPLERTYPE_MASKS}[kind]
        n = node(unreal.MaterialExpressionTextureSample, x, y, texture=texture, sampler_type=st, sampler_source=SH)
        link(uv, n, "UVs")
        return n

    RKP = SURF + "Weathered_Sandstone_Cliff_temmbgfp/Medium/temmbgfp_tier_2/Textures/T_temmbgfp_2K_"
    MOP = SURF + "Mossy_Forest_Floor_vfylbge/Medium/vfylbge_tier_2/Textures/T_vfylbge_2K_"
    Div, Mul, Add, Sub = unreal.MaterialExpressionDivide, unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd, unreal.MaterialExpressionSubtract
    tc = node(unreal.MaterialExpressionTextureCoordinate, -2700, 0)       # UV en m : le long de la paroi, en hauteur
    NOISE = eal.load_asset("/Engine/EngineMaterials/Good64x64TilingNoiseHighFreq")
    # 9 dec. (photo de reference de Hugo : gres en bancs horizontaux) : textures etirees le long de la paroi (3 a 4 pour 1),
    # leur dessin se lit comme un litage au lieu de volutes
    uv1 = op(Div, tc, node(unreal.MaterialExpressionConstant2Vector, -2650, 60, r=34.0, g=9.0), -2550, 0)
    uv2 = op(Add, op(Div, tc, node(unreal.MaterialExpressionConstant2Vector, -2650, 260, r=8.0, g=2.6), -2550, 200), node(unreal.MaterialExpressionConstant2Vector, -2550, 300, r=0.37, g=0.61), -2400, 200)
    b1, n1, o1 = sample(tex(RKP + "B"), uv1, "B", -2200, -100), sample(tex(RKP + "N"), uv1, "N", -2200, 0), sample(tex(RKP + "ORM"), uv1, "ORM", -2200, 100)
    FRW = SURF + "Forest_Rock_Wall_vispcizbw/Medium/vispcizbw_tier_2/Textures/T_vispcizbw_2K_"     # roche fissuree, casse le dessin ondule du gres
    b2, n2, o2 = sample(tex(FRW + "B"), uv2, "B", -2200, 250), sample(tex(FRW + "N"), uv2, "N", -2200, 350), sample(tex(FRW + "ORM"), uv2, "ORM", -2200, 450)
    # grande echelle (lecons de la video) : un bruit de 15 a 60 m mele les deux roches et module la clarte de la paroi
    big1 = sample(NOISE, op(Add, op(Div, tc, 420.0, -2550, 1400), node(unreal.MaterialExpressionConstant2Vector, -2550, 1500, r=0.13, g=0.57), -2400, 1400), "auto", -2200, 1400)
    big2 = sample(NOISE, op(Add, op(Div, tc, 130.0, -2550, 1600), node(unreal.MaterialExpressionConstant2Vector, -2550, 1700, r=0.71, g=0.29), -2400, 1600), "auto", -2200, 1600)
    big = op(Add, op(Mul, big1, 0.65, -2000, 1400, "R"), op(Mul, big2, 0.35, -2000, 1600, "R"), -1900, 1500)
    mixa = lerp(const(0.6, -1850, 1450), const(0.95, -1850, 1480), sat(op(Mul, op(Sub, big, 0.3, -1800, 1500), 2.5, -1750, 1500), -1700, 1500), -1650, 1450)
    bmc = lerp(b1, b2, mixa, -1900, -50, "RGB", "RGB")
    lum = node(unreal.MaterialExpressionDotProduct, -1800, -120)
    link(bmc, lum, "A")
    link(col([0.3, 0.59, 0.11], -1900, -150), lum, "B")
    bm = lerp(bmc, lum, 0.9, -1700, -50)                      # texture desaturee aux deux tiers
    vc = node(unreal.MaterialExpressionVertexColor, -2200, -500)
    tone = node(unreal.MaterialExpressionSmoothStep, -1900, -680)
    link(vc, tone, "Value", "R")
    tone.set_editor_property("const_min", 0.3)
    tone.set_editor_property("const_max", 0.7)
    # litage fin : lamines horizontales (altitude du monde), longues de plusieurs metres, qui font varier la teinte et la
    # clarte a l'interieur de chaque banc (ocre, chamois, creme, filets sombres)
    wpz = node(unreal.MaterialExpressionComponentMask, -2550, -1300, r=False, g=False, b=True, a=False)
    link(node(unreal.MaterialExpressionWorldPosition, -2700, -1300), wpz, "")
    tcu = node(unreal.MaterialExpressionComponentMask, -2550, -1200, r=True, g=False, b=False, a=False)
    link(tc, tcu, "")

    def lam_uv(len_m, thick_m, off, y):
        ap = node(unreal.MaterialExpressionAppendVector, -2300, y)
        link(op(Div, tcu, len_m, -2420, y), ap, "A")
        link(op(Add, op(Div, wpz, thick_m * 100.0, -2420, y + 60), off, -2360, y + 60), ap, "B")
        return ap
    lam1 = sample(NOISE, lam_uv(260.0, 11.0, 0.13, -1300), "auto", -2150, -1300)        # bandes de 15 a 60 cm
    lam2 = sample(NOISE, lam_uv(90.0, 2.4, 0.57, -1150), "auto", -2150, -1150)          # lamines de 4 a 15 cm
    lam = op(Add, op(Mul, lam1, 0.65, -2000, -1300, "R"), op(Mul, lam2, 0.35, -2000, -1150, "R"), -1900, -1250)
    tone2 = sat(op(Add, tone, op(Mul, op(Sub, lam, 0.5, -1800, -1250), 1.1, -1740, -1250), -1680, -1000), -1620, -1000)
    tint0 = lerp(col([c * WALL_BRIGHT for c in WALL_RED], -1900, -600), col([c * WALL_BRIGHT for c in WALL_PALE], -1900, -520), tone2, -1750, -560)
    tint = op(Mul, tint0, lerp(const(0.74, -1700, -700), const(1.12, -1700, -680), sat(op(Mul, op(Sub, lam2, 0.25, -1800, -1150, "R"), 2.2, -1740, -1150), -1680, -1150), -1640, -690), -1560, -600)
    hard = sat(op(Mul, vc, 2.0, -2000, -480, "B"), -1900, -480)                                   # B < 0,5 : durete x 0,5
    wetm = sat(op(Sub, op(Mul, vc, 2.0, -2000, -1000, "B"), 1.0, -1900, -1000), -1800, -1000)     # B > 0,5 : roche mouillee
    soft = lerp(const(0.84, -1900, -460), const(1.0, -1900, -440), hard, -1750, -450)      # bancs tendres plus sombres
    cleft = lerp(const(0.42, -1900, -420), const(1.08, -1900, -360), vc, -1750, -400, oal="G")      # creux sombres, saillies claires
    # coulures : bruit etire a la verticale (6 m de large, 40 m de haut)
    stx = op(Mul, tc, node(unreal.MaterialExpressionConstant2Vector, -2550, -800, r=1.0 / 4.0, g=1.0 / 60.0), -2400, -800)
    streak_t = sample(tex(MOP + "B"), stx, "B", -2200, -800)
    streak = sat(op(Div, op(Sub, streak_t, 0.08, -2000, -800, "R"), 0.22, -1900, -800), -1800, -800)
    shade = lerp(col([0.48, 0.52, 0.42], -1700, -900), col([1.05, 1.03, 1.0], -1700, -850), streak, -1600, -800)   # coulures humides vert-noir (algues)
    rock0 = op(Mul, op(Mul, op(Mul, op(Mul, bm, tint, -1600, -300), cleft, -1450, -300), shade, -1300, -300), soft, -1200, -300)
    rock = op(Mul, rock0, lerp(const(0.84, -1300, -200), const(1.14, -1300, -180), big, -1200, -200), -1150, -260)
    # mousse et terre sur les replats (normale vers le haut), par taches
    nrm = node(unreal.MaterialExpressionVertexNormalWS, -2200, 600)
    nz = node(unreal.MaterialExpressionComponentMask, -2050, 600, r=False, g=False, b=True, a=False)
    link(nrm, nz, "")
    patch = sample(tex(MOP + "B"), op(Div, tc, 37.0, -2400, 750), "B", -2200, 750)
    gw = op(Mul, sat(op(Div, op(Sub, nz, 0.5, -1900, 600), 0.28, -1800, 600), -1700, 600),
            sat(op(Sub, op(Mul, patch, 3.0, -1900, 750, "R"), 0.35, -1800, 750), -1700, 750), -1550, 650)
    moss = sample(tex(MOP + "B"), op(Div, tc, 3.7, -2400, 900), "B", -2200, 900)
    base0 = lerp(rock, op(Mul, moss, 0.85, -1400, 900, "RGB"), op(Mul, gw, 0.9, -1400, 650), -1100, -200)
    # pied : la roche passe a la terre de la jungle sur ~3 m (alpha des sommets = hauteur au-dessus du pied), bord bruite
    JFP = SURF + "Jungle_Floor_wdjkeed/Medium/wdjkeed_tier_2/Textures/T_wdjkeed_2K_"
    soil = sample(tex(JFP + "B"), op(Div, tc, 2.4, -2400, 1900), "B", -2200, 1900)
    hf = sample(NOISE, op(Div, tc, 11.0, -2400, 2000), "auto", -2200, 2000)
    footm = sat(op(Add, op(Sub, 1.0, op(Mul, vc, 1.25, -2000, 1800, "A"), -1900, 1800), op(Mul, op(Sub, hf, 0.5, -2000, 2000, "R"), 0.9, -1900, 2000), -1800, 1900), -1700, 1900)
    base1 = lerp(base0, op(Mul, soil, 0.8, -1700, 1950, "RGB"), op(Mul, footm, 0.92, -1600, 1900), -1000, -150)
    # roche mouillee de la chute : sombre, un peu verte (algues), brillante
    base = op(Mul, base1, lerp(col([1.0, 1.0, 1.0], -1100, -1100), col([0.46, 0.44, 0.36], -1100, -1050), wetm, -950, -1050), -850, -150)
    mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    uv3 = op(Add, op(Div, tc, node(unreal.MaterialExpressionConstant2Vector, -2650, 1160, r=2.8, g=1.0), -2550, 1100), node(unreal.MaterialExpressionConstant2Vector, -2550, 1200, r=0.71, g=0.23), -2400, 1100)
    n3 = sample(tex(FRW + "N"), uv3, "N", -2200, 1100)                # detail rapproche
    nn = op(Mul, lerp(lerp(n1, n2, mixa, -1900, 100, "RGB", "RGB"), n3, 0.35, -1800, 120, "", "RGB"), col([1.5, 1.5, 1.0], -1900, 180), -1750, 120)
    # roche mouillee : relief adouci (les reflets y faisaient ressortir des chevrons de texture etiree)
    nn = lerp(nn, op(Mul, nn, col([0.45, 0.45, 1.0], -1750, 220), -1650, 200), wetm, -1550, 160)
    mel.connect_material_property(nn, "", unreal.MaterialProperty.MP_NORMAL)
    rough0 = lerp(lerp(lerp(o1, o2, 0.35, -1900, 300, "G", "G"), const(0.9, -1900, 380), gw, -1600, 330), const(0.95, -1600, 400), footm, -1500, 360)
    rough = lerp(rough0, const(0.42, -1500, 450), wetm, -1400, 380)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(lerp(o1, o2, 0.35, -1900, 450, "R", "R"), "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.set_material_usage(m, unreal.MaterialUsage.MATUSAGE_NANITE)
    mel.recompile_material(m)
    eal.save_asset(WALL_MAT)
    return eal.load_asset(WALL_MAT)


WALL = build_wall_material()
PAR = json.load(open(os.path.join(D, "depart_paroi.json"), encoding="utf-8"))
PAROI_DIR = OUT + "/Paroi"
ses = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
n_v = n_t = 0
for k, d in enumerate(PAR["morceaux"]):
    name = "SM_Depart_Paroi_%02d" % k
    m = ST.create_static_mesh_asset(PAROI_DIR, name, [V(*p) for p in d["v"]], d["t"], [unreal.Vector2D(a_, b_) for a_, b_ in d["uv"]],
                                    [unreal.LinearColor(*c) for c in d["c"]], [V(*n) for n in d["n"]], WALL, True)
    try:
        ns = m.get_editor_property("nanite_settings")
        ns.enabled = True
        ses.set_nanite_settings(m, ns, True)
    except Exception as e:
        if k == 0:
            log("nanite impossible : %s" % e)
    eal.save_asset(PAROI_DIR + "/" + name)
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
    a.static_mesh_component.set_static_mesh(m)
    a.static_mesh_component.set_collision_profile_name("BlockAll")
    a.set_actor_label("Depart_Paroi_%02d" % k)
    a.set_folder_path("Depart/Falaises")
    n_v += len(d["v"])
    n_t += len(d["t"]) // 3
k = len(PAR["morceaux"])
while eal.does_asset_exist(PAROI_DIR + "/SM_Depart_Paroi_%02d" % k):        # morceaux d'une version plus longue
    eal.delete_asset(PAROI_DIR + "/SM_Depart_Paroi_%02d" % k)
    k += 1
log("paroi de gres : %d morceaux, %d sommets, %d triangles, nanite %s" % (len(PAR["morceaux"]), n_v, n_t, m.get_editor_property("nanite_settings").enabled))

# eboulis au pied de la paroi (gen_paroi.py, lecons de la video de Hugo) : gros blocs tombes, pierres, cailloux, graviers
# et branches, poses par un rayon vertical sur le terrain ou sur le pied de la peau, enfonces d'un tiers de leur hauteur
TT_EB = unreal.TraceTypeQuery.TRACE_TYPE_QUERY1
EB_MESH = {0: [(rocks, 0.7), (obj3d("Coast_African_Rock_M_11_wg2hcj2")[0], 0.3)],
           1: [(obj3d("Granite_Rock_pjEr1")[0], 0.4), (obj3d("Forest_European_Broadleaf_Ledge_Rock_S_05_xlpncaqs")[0], 0.3), (rocks, 0.3)],
           2: [(obj3d("Granite_Rock_pjEr1")[0], 0.35), (obj3d("Mossy_Rock_tjtsfbpfa")[0], 0.35), (rocks, 0.3)],
           3: [(obj3d("Nordic_Forest_Cluster_Rock_Small_xjijdiz")[0], 1.0)],
           4: [(obj3d("Military_Trenches_Equipment_Stick_Wood_S_01_xflicih")[0], 1.0)]}
EB_SINK = {0: 0.22, 1: 0.25, 2: 0.3, 3: 0.3, 4: 0.15}                      # part de la hauteur sous le sol
EB_CULL = {0: (0, 0), 1: (300, 380), 2: (70, 90), 3: (110, 140), 4: (45, 60)}   # m
EB_SC = {0: (True, True), 1: (True, True), 2: (True, False), 3: (True, False), 4: (False, False)}   # ombre, collision
EB_MI = {}
for cls_, lst in EB_MESH.items():
    for mm, _w in lst:
        if mm not in EB_MI:
            EB_MI[mm] = None if cls_ == 4 else [tinted_mi(sm.material_interface, "MI_Depart_Roche_%s_%d" % (mm.get_name(), i), ROCK_TINT, ROCK_BRIGHT, ROCK_SAT)
                                                for i, sm in enumerate(mm.static_materials)]
ebk, n_eb, n_skip = {}, 0, 0
EB_CLEAR = [c for c in CLEAR if (c[0], c[1]) not in ((REP["bassin"][0] * 100, REP["bassin"][1] * 100), (cfoot[0], cfoot[1]))]   # l'eau est deja ecartee par gen_paroi
for x, y, zg, yaw, size, cls_, tp, tr in PAR.get("eboulis", []):
    near = math.hypot(x - cfoot[0], y - cfoot[1]) < 9000.0
    if any(math.hypot(x - cx, y - cy) < rr for cx, cy, rr in EB_CLEAR):
        n_skip += 1
        continue
    hit = unreal.SystemLibrary.line_trace_single(world, V(x, y, zg + 1200.0), V(x, y, zg - 800.0), TT_EB, True, [], unreal.DrawDebugTrace.NONE, True)
    z = zg
    what = "rien"
    if hit is not None:
        h = hit.to_tuple()
        act = h[9]
        if h[0] and act is not None:
            what = act.get_actor_label()
            if what.startswith("Depart_Paroi"):
                if h[7].z < 0.6 or h[4].z > zg + 250.0:
                    n_skip += 1
                    if near and cls_ <= 1:
                        log("eboulis ecarte pres de la chute : (%.0f, %.0f) %s nz %.2f dz %.0f" % (x, y, what, h[7].z, h[4].z - zg))
                    continue               # contre la paroi ou sur une corniche : rien
                z = h[4].z
            elif "Landscape" in act.get_class().get_name():
                z = h[4].z
    if near and cls_ == 0:
        log("gros bloc pres de la chute : (%.0f, %.0f, %.0f) taille %.1f, rayon sur %s" % (x, y, z, size, what))
    lst = EB_MESH[cls_]
    r_, acc = rng.random() * sum(w for _m, w in lst), 0.0
    for mm, w in lst:
        acc += w
        if r_ <= acc:
            break
    pre, lo, hh, dm = mesh_info(mm)
    mode = "d"
    if cls_ == 0 and mm == rocks:
        mode, size = "h", size * 0.45                # gros bloc trapu : la taille donne sa hauteur (1,1 a 2,7 m)
        hm = size
    else:
        hm = hh * size / max(dm, 1.0)                # hauteur du maillage a cette taille (m)
    if cls_ == 0 and mm != rocks:
        tp = rng.choice((-1.0, 1.0)) * rng.uniform(12.0, 30.0)     # dalle tombee : couchee de biais, un bord plante
    ebk.setdefault((cls_, mm), []).append(transform_for(mm, mode, [x, y, z, yaw, size, tp, tr], EB_SINK[cls_] * hm))
    n_eb += 1
for (cls_, mm), trs in ebk.items():
    a = ST.spawn_instanced_mesh_actor(world, mm, trs, "Depart_Eboulis_%d_%s" % (cls_, mm.get_name()), "Depart/Falaises/Eboulis",
                                      EB_CULL[cls_][0] * 100.0, EB_CULL[cls_][1] * 100.0, EB_SC[cls_][0], EB_SC[cls_][1])
    if EB_MI[mm]:
        retint(a, EB_MI[mm])
# cirque de la cascade (concept art de Hugo) : racines et lianes pendues au rebord, gros rochers moussus au bord de l'eau
if CHUTE and CHUTE.get("racines", {}).get("vertices"):
    liana = obj3d("Long_Liana_Stem_wdoicd0")[0]
    ra = mesh_from(CHUTE["racines"], "SM_Depart_Racines", liana.static_materials[0].material_interface)
    ra.static_mesh_component.set_cast_shadow(True)
    ra.set_folder_path("Depart/Falaises")
    log("racines pendues : %d sommets" % len(CHUTE["racines"]["vertices"]))
# lierres du Rain Forest Pack sur la paroi du cirque (comme la paroi moussue de la demo) : rideaux de lierre pendus devant
# les saillies, monsteras et philodendrons plaques ou la roche est droite, fougeres pendues au rebord
if CHUTE and CHUTE.get("lierres") and RF_IVY:
    HANG = rf(P_ + "Fern_01_L_Hanging", P_ + "DrynariaFern_Hanging01")
    ivb, n_iv = {}, [0, 0, 0]
    for x, y, ztop_, yaw, L, _z, kind in CHUTE["lierres"]:
        kind = int(kind)
        nx_, ny_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        if kind == 1 and RF_WALLPLANT:
            mm = RF_WALLPLANT[rng.randrange(len(RF_WALLPLANT))]
            bb = mm.get_bounding_box()
            s = max(0.8, min(1.4, min(L, 5.5) * 100.0 / max(bb.max.z - bb.min.z, 1.0)))
            if (bb.min.x + bb.max.x) >= 0.0:            # feuilles du cote +X : +X vers le dehors, dos (min.x) contre la roche
                ym, back = yaw, -bb.min.x * s
            else:
                ym, back = yaw + 180.0, bb.max.x * s
            loc = V(x + nx_ * back, y + ny_ * back, ztop_ - bb.max.z * s)
        elif kind == 2 and HANG:
            mm = HANG[rng.randrange(len(HANG))]
            bb = mm.get_bounding_box()
            s = rng.uniform(0.9, 1.4)
            ym = yaw + rng.uniform(-40, 40)
            loc = V(x, y, ztop_ - bb.max.z * s)
        else:
            kind = 0
            mm = pick_mesh(RF_IVY, "h", L)
            bb = mm.get_bounding_box()
            ex = bb.max - bb.min
            s = max(0.7, min(1.4, L * 100.0 / max(ex.z, 1.0)))
            ym = (yaw + 90.0 if ex.x >= ex.y else yaw) + rng.uniform(-12, 12)
            loc = V(x, y, ztop_ - bb.max.z * s)
        ivb.setdefault(mm, []).append(unreal.Transform(loc, rot(0, ym, 0), V(s, s, s)))
        n_iv[kind] += 1
    for mm, ts in ivb.items():
        ST.spawn_instanced_mesh_actor(world, mm, ts, "Depart_Cirque_Lierres_" + mm.get_name(), "Depart/Falaises/Lierres", 0, 30000, True, False)
    log("lierres du cirque : %d pendus, %d plaques, %d fougeres" % tuple(n_iv))
if CHUTE and CHUTE.get("rochers_bassin"):
    MOSSY = [(obj3d("Mossy_Rock_tjtsfbpfa")[0], 0.45), (obj3d("Mossy_Rock_Formation_plFhY")[0], 0.35), (obj3d("Mossy_Rock_Face_ti2udfqda")[0], 0.2)]
    # Rain Forest Pack : roches mouillees dans l'eau et au ras de l'eau, roches moussues sur la berge
    WET = [(m_, 1.0 / len(RF_WETROCK)) for m_ in RF_WETROCK] or MOSSY
    BANK = [(m_, 1.0 / len(RF_MOSSROCK[:5])) for m_ in RF_MOSSROCK[:5]] or MOSSY
    rb = {}
    for x, y, zg, yaw, size, inw in CHUTE["rochers_bassin"]:
        r_, acc = rng.random(), 0.0
        for mm, w in (WET if inw or rng.random() < 0.5 else BANK):
            acc += w
            if r_ <= acc:
                break
        pre, lo, hh, dm = mesh_info(mm)
        rb.setdefault(mm, []).append(transform_for(mm, "d", [x, y, zg, yaw, size, rng.uniform(-8, 8), rng.uniform(-8, 8)], (0.15 if inw else 0.3) * hh * size / max(dm, 1.0)))
    for mm, trs in rb.items():
        ST.spawn_instanced_mesh_actor(world, mm, trs, "Depart_Rochers_Bassin_" + mm.get_name(), "Depart/Eau", 0, 0, True, True)
    log("rochers moussus du bassin : %d" % len(CHUTE["rochers_bassin"]))
log("eboulis du pied : %d poses (%s), %d ecartes" % (n_eb, ", ".join("%d:%d" % (c, sum(len(t) for (cc, _m), t in ebk.items() if cc == c)) for c in range(5)), n_skip))
PAR = None
PO_ = EAU["porche"]
FAR = [c for c in CLEAR if (c[0], c[1]) not in ((REP["bassin"][0] * 100, REP["bassin"][1] * 100), (cfoot[0], cfoot[1]), (PO_["x_cm"], PO_["y_cm"]))]

# vegetation des corniches (3e image de Hugo) : buissons, herbes et fougeres sur les replats des falaises et de la paroi,
# trouves par des traces verticaux depuis le haut (donc toujours visibles d'en haut), ni sur le plateau ni au pied
LEDGE = [(rf(G_ + "ForestBush01", P_ + "SmallBush01", P_ + "ThinLeafBush_01") or BUSH_S, 1.2, 2.2, 0.30, True),
         (rf(G_ + "ForestBush02", P_ + "ForestSmallTreeA_02", P_ + "SmallPalm_02") or BUSH_M, 2.0, 3.2, 0.22, True),
         (rf(P_ + "ForestSmallTreeA_03", T_ + "RosewoodTree_M_01", P_ + "FanPalm01") or BUSH_L, 2.8, 4.2, 0.10, True),
         (rf(T_ + "FernTree02", T_ + "ThinLeafTree_01", T_ + "ForestPalmTree_S_01") or SHRUB_TREES, 4.0, 7.0, 0.05, True),
         (rf("Grass/SM_MediumGrass01", "Grass/SM_TallGrass02", G_ + "GroundIvy_C_01") or plant("Grass_Clumps_rbdoo"), 0.6, 1.2, 0.22, False),
         (rf(P_ + "Fern_01", P_ + "Fern_03", P_ + "DrynariaFern01") or plant("Leather_Fern_tkytbjdia"), 0.6, 1.4, 0.16, True)]
SLOPE = LEDGE[4:]          # pentes raides (45 a 60 degres) : seulement herbes et fougeres
TT = unreal.TraceTypeQuery.TRACE_TYPE_QUERY1
led, seen, n_tr, n_hit = {}, set(), 0, 0
for x, y, zz, nx_, ny_, sl, ztop, zbot, u, sc_, jit, mir in EAU.get("falaise_gres", []):
    if any(math.hypot(x - cx, y - cy) < rr for cx, cy, rr in FAR) or dist_seg(x, y, ctop, cfoot) < 1100.0:
        continue
    for t_ in (-9.0, -6.0, -3.0, 0.0, 3.0, 6.0, 9.0):
        for d_ in (1.0, 3.0, 5.0, 7.0, 9.0, 11.0, 13.0, 16.0):
            px = x + (-ny_ * t_ + nx_ * d_ + rng.uniform(-1.0, 1.0)) * 100.0
            py = y + (nx_ * t_ + ny_ * d_ + rng.uniform(-1.0, 1.0)) * 100.0
            if dist_seg(px, py, ctop, cfoot) < 1100.0:
                continue
            n_tr += 1
            hit = unreal.SystemLibrary.line_trace_single(world, V(px, py, ztop + 2500.0), V(px, py, zbot - 500.0), TT, True, [], unreal.DrawDebugTrace.NONE, True)
            if hit is None:
                continue
            h = hit.to_tuple()
            act = h[9]
            if not h[0] or act is None:
                continue
            on_gres = act.get_actor_label().startswith("Depart_Paroi")
            if not (on_gres or "Landscape" in act.get_class().get_name()):
                continue
            hp, hn = h[4], h[7]
            # sur une falaise : jusqu'a son sommet (sous le rebord) ; sur le terrain : ni le plateau ni le pied
            if hn.z < 0.5 or hp.z < zbot + 300.0 or hp.z > (ztop + 100.0 if on_gres else ztop - 300.0):
                continue
            key = (int(hp.x // 220), int(hp.y // 220), int(hp.z // 300))
            if key in seen:
                continue
            seen.add(key)
            n_hit += 1
            if rng.random() > 0.85:
                continue
            fam = LEDGE if hn.z >= 0.72 else SLOPE
            r_, acc = rng.random() * sum(f[3] for f in fam), 0.0
            for ms, lo_, hi_, wgt, shd in fam:
                acc += wgt
                if r_ <= acc:
                    break
            mm = ms[rng.randrange(len(ms))]
            led.setdefault(mm, (shd, []))[1].append(transform_for(mm, "h", [hp.x, hp.y, hp.z, rng.uniform(0, 360), rng.uniform(lo_, hi_), rng.uniform(-10, 10), rng.uniform(-10, 10)], 0.1))
n_led = 0
for mm, (shd, trs) in led.items():
    ST.spawn_instanced_mesh_actor(world, mm, trs, "Depart_Corniches_" + mm.get_name(), "Depart/Vegetation/corniches", 0, 45000, shd, False)
    n_led += len(trs)
log("vegetation des corniches : %d plantes sur %d replats (%d traces)" % (n_led, n_hit, n_tr))

# ------------------------------------------------------------------ porche de G1 : bouche sombre au pied de la paroi, montants et linteau de roche, portail
# (le Landscape ne se troue pas : la bouche est un bloc noir enfonce dans la falaise, encadre de roche)
PO = EAU["porche"]
px, py, pz, face = PO["x_cm"], PO["y_cm"], PO["z_cm"], PO["cap"]
fx, fy = math.cos(math.radians(face)), math.sin(math.radians(face))
lx, ly = -fy, fx
dark = eal.load_asset("/Game/Blockout/MI_Bloc_Noir") if eal.does_asset_exist("/Game/Blockout/MI_Bloc_Noir") else None
if not dark:
    dark = tools.create_asset("MI_Bloc_Noir", "/Game/Blockout", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(dark, eal.load_asset("/Game/Blockout/M_Bloc"))
    mel.set_material_instance_vector_parameter_value(dark, "Couleur", unreal.LinearColor(0.004, 0.004, 0.004, 1.0))
    eal.save_asset("/Game/Blockout/MI_Bloc_Noir")
cube = eal.load_asset("/Engine/BasicShapes/Cube")
W, HH = 6.5, 5.5
# la paroi recule en montant : on mesure ou elle se trouve au niveau du haut de la bouche, pour fermer les cotes et le dessus
def wall_dist(z):
    h = unreal.SystemLibrary.line_trace_single(world, V(px + fx * 600, py + fy * 600, z), V(px - fx * 4000, py - fy * 4000, z),
                                               unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [], unreal.DrawDebugTrace.NONE, True)
    if not h:
        return 1500.0
    q = h.to_tuple()[4]
    return max(0.0, (px - q.x) * fx + (py - q.y) * fy)
D_TOP = min(max(wall_dist(pz + HH * 100 + 150), wall_dist(pz + HH * 100 - 100)), 2500.0)
log("porche : paroi a %.1f m derriere le pied au niveau du haut de la bouche" % (D_TOP / 100))
DEPTH = (D_TOP + 400.0) / 100.0
back = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(px - fx * (DEPTH * 50 + 100), py - fy * (DEPTH * 50 + 100), pz + HH * 50 - 40), rot(0, face, 0))
back.static_mesh_component.set_static_mesh(cube)
back.static_mesh_component.set_material(0, dark)
back.static_mesh_component.set_collision_profile_name("NoCollision")
back.set_actor_scale3d(V(DEPTH, W, HH))
back.set_actor_label("Depart_G1_Bouche")
back.set_folder_path("Depart/Porche_G1")
bb = cliff.get_bounding_box()
ex = bb.max - bb.min
log("falaise rcygn : %.0f x %.0f x %.0f cm, centre %s" % (ex.x, ex.y, ex.z, (bb.max + bb.min) * 0.5))
c_mid = (bb.max + bb.min) * 0.5
frame = []
# montants : roche dressee (sa longueur a la verticale, 8,5 m), son epaisseur en travers, elle sort de 2,5 m de la paroi
s_j = 850.0 / ex.x
for side in (-1, 1):
    off = W * 50 + 4.6 * s_j * 50 + 60
    cx, cy = px + lx * side * off + fx * 30, py + ly * side * off + fy * 30
    frame.append(unreal.Transform(V(cx, cy, pz + 330), rot(90, face, 0), V(s_j, s_j, s_j)))
    # joue : la meme roche couchee le long de la bouche, jusqu'a la paroi, pour cacher le cote du bloc noir
    s_c = (D_TOP + 300.0) / ex.x
    jw = W * 50 + 4.6 * s_c * 50 - 40
    sz_c = max(s_c, (HH * 100 + 250) / 1100.0)
    frame.append(unreal.Transform(V(px + lx * side * jw - fx * (D_TOP / 2 - 50), py + ly * side * jw - fy * (D_TOP / 2 - 50), pz + 11.0 * sz_c * 50 - 120),
                                  rot(0, face, 0), V(s_c, s_c, sz_c)))
# linteau en surplomb : roche couchee en travers (11 m), epaisse de 2,8 m, avancee de 3 m au-dessus de la bouche
s_l = 1100.0 / ex.x
frame.append(unreal.Transform(V(px + fx * 60, py + fy * 60, pz + HH * 100 + 110), rot(0, face + 90, 90), V(s_l, s_l, s_l)))
# toit : la meme roche couchee, de la levre jusqu'a la paroi
s_t = (D_TOP + 300.0) / 1100.0
frame.append(unreal.Transform(V(px - fx * (D_TOP / 2 - 50), py - fy * (D_TOP / 2 - 50), pz + HH * 100 + 160), rot(0, face + 90, 90), V(s_l, s_l, s_t)))
# blocs au pied des montants, a moitie enterres
frame_rocks = []
for side in (-1, 1):
    for k, (along, size) in enumerate(((0.0, 3.6), (1.6, 2.4))):
        off = W * 50 + 4.6 * s_j * 50 + 60 + along * 100
        bx_, by_ = px + lx * side * off + fx * (220 + along * 80), py + ly * side * off + fy * (220 + along * 80)
        frame_rocks.append(transform_for(rocks, "d", [bx_, by_, pz, rng.uniform(0, 360), size, rng.uniform(-10, 10), rng.uniform(-10, 10)], size * 0.35))
ST.spawn_instanced_mesh_actor(world, rocks, frame_rocks, "Depart_G1_Blocs", "Depart/Porche_G1", 0, 25000, True, True)
def centred(t):
    off = t.rotation.rotate_vector(V(c_mid.x * t.scale3d.x, c_mid.y * t.scale3d.y, c_mid.z * t.scale3d.z))
    return unreal.Transform(t.translation - off, t.rotation.rotator(), t.scale3d)


frame = [centred(t) for t in frame]
retint(ST.spawn_instanced_mesh_actor(world, cliff, frame, "Depart_G1_Cadre", "Depart/Porche_G1", 0, 0, True, True), [tinted_mi(sm.material_interface, "MI_Depart_Cadre_%d" % i, gres_tint(0.5)) for i, sm in enumerate(cliff.static_materials)])
portal = ell.spawn_actor_from_class(unreal.SelvaCavePortal, V(px - fx * 150, py - fy * 150, pz + 150), rot(0, face + 180, 0))
portal.set_editor_property("target_map", "/Game/Maps/L_Grotte_G1")
portal.set_editor_property("portal_name", "G1")
portal.set_actor_label("Depart_G1_Portail")
portal.set_folder_path("Depart/Porche_G1")
log("porche de G1 : (%.0f, %.0f, %.0f) cap %.0f" % (px / 100, py / 100, pz / 100, face))

# ------------------------------------------------------------------ plage : objets autour de la barque et lieux a fouiller
bx, by, _ = REP["barque"]
props = [("/Game/Fab/Old_Ammo_Box_Photoscan/Clean/SM_OldAmmoBox", 3), (obj3d("Rope_Coil_vcsoddfs")[0], 1), (obj3d("Military_Water_Bottle_udeuehpqx")[0], 1)]
placed = 0
for spot in [(bx * 100, by * 100)] + [tuple(PTS["lieux"][k][:2]) for k in ("canot_caisses", "abri_pecheur", "souche_creuse")]:
    for p, n in props:
        m = eal.load_asset(p) if isinstance(p, str) else p
        for k in range(n):
            a_ = rng.uniform(0, 2 * math.pi)
            rr = rng.uniform(150, 450)
            x, y = spot[0] + math.cos(a_) * rr, spot[1] + math.sin(a_) * rr
            hit = None
            sm = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(x, y, 20000), rot(rng.uniform(-6, 6), rng.uniform(0, 360), rng.uniform(-6, 6)))
            sm.static_mesh_component.set_static_mesh(m)
            sm.set_actor_label("Depart_Objet_%s_%d" % (m.get_name(), placed))
            sm.set_folder_path("Depart/Objets")
            sm.set_editor_property("tags", ["SnapToGround"])
            placed += 1
log("objets poses (a recaler au sol) : %d" % placed)

# recalage au sol des objets par lancer de rayon sur le Landscape
for a in ell.get_all_level_actors():
    if "SnapToGround" in [str(t) for t in a.tags]:
        loc = a.get_actor_location()
        hits = unreal.SystemLibrary.line_trace_single(world, V(loc.x, loc.y, 30000), V(loc.x, loc.y, -3000), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
                                                      False, [a], unreal.DrawDebugTrace.NONE, True)
        if hits:
            ht = hits.to_tuple()
            a.set_actor_location(V(loc.x, loc.y, ht[4].z - 3.0), False, False)
        a.set_editor_property("tags", [])

# cartes d herbe du terrain (sortie herbe de M_IleSol) : construites ici pour que le jeu les trouve dans la carte
# (unreal.LandscapeSubsystem n'est pas expose en Python : helper C++ USelvaEditorTools::BuildGrassMaps, a compiler ; en -game l'herbe
# se genere quand meme, c'est le jeu empaquete qui en a besoin)
try:
    if hasattr(ST, "build_grass_maps"):
        log("cartes d herbe du terrain construites : %s" % ST.build_grass_maps(world))
    else:
        log("cartes d herbe : helper BuildGrassMaps pas encore compile (sans effet en -game)")
except Exception as e:
    log("cartes d herbe : ECHEC %s" % e)
saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
