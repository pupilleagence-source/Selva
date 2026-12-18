# Construit /Game/Maps/L_Grotte_G1 (plan v2) a partir de la sortie de g1v2_gen.py (Saved/G1v2).
# Lancer en commandlet :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin>/build_g1v2.py" -unattended -nullrhi
# Importe les morceaux de roche et l'eau (OBJ), regle Nanite et la collision, puis refait la carte
# depuis L_Sandbox (ciel, soleil, brume) et pose les acteurs de g1v2_data.json.
import json
import os

import unreal

SRC_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "G1v2")
DATA = os.path.join(SRC_DIR, "g1v2_data.json")
MESH_DIR = "/Game/Grottes/G1/Maillages"
MAT_DIR = "/Game/Grottes/G1/Materiaux"
MAP = "/Game/Maps/L_Grotte_G1"
SRC_MAP = "/Game/Maps/L_Sandbox"
LUMENS = 120.0
ROCK_MAT = os.environ.get("G1_ROCK_MAT", MAT_DIR + "/M_G1_Roche")
MS = "/Game/Fab/Megascans/"
TEX_ROCHE = MS + "Surfaces/Forest_Rock_Wall_vispcizbw/Medium/vispcizbw_tier_2/Textures/T_vispcizbw_2K_"
PROPS = {
    "liane": MS + "3D/Long_Liana_Stem_wdoicd0/Medium/wdoicd0_tier_2/StaticMeshes/wdoicd0_tier_2",
    "granite": MS + "3D/Granite_Rock_pjEr1/Medium/pjEr1_tier_2/StaticMeshes/pjEr1_tier_2",
    "amas": MS + "3D/Nordic_Forest_Cluster_Rock_Small_xjijdiz/Medium/xjijdiz_tier_2/StaticMeshes/xjijdiz_tier_2",
    "bloc_l": MS + "3D/Forest_European_Broadleaf_Rock_L_06_xlnkecr/Medium/SM_xlnkecr_tier_2/StaticMeshes/SM_xlnkecr_tier_2",
    "dalle": MS + "3D/Coast_African_Rock_M_11_wg2hcj2/Medium/SM_wg2hcj2_tier_2/StaticMeshes/SM_wg2hcj2_tier_2",
    "corniche": MS + "3D/Forest_European_Broadleaf_Ledge_Rock_S_05_xlpncaqs/Medium/SM_xlpncaqs_tier_2/StaticMeshes/SM_xlpncaqs_tier_2",
    "cylindre": "/Engine/BasicShapes/Cylinder",   # provisoires (pivot au centre)
    "caisse": "/Engine/BasicShapes/Cube",
    # contenants de butin (voir ASSETS.md) ; pivot en bas sauf le sac (decale de PROP_ZOFF)
    "coffre": "/Game/Fab/Old_Ammo_Box_Photoscan/Clean/SM_OldAmmoBox",
    "sac": "/Game/Fab/USMC_ILBE_Backpack__SCAN_/Clean/SM_ILBE",
    "bidon": "/Game/Props/PolyHaven/MetalJerrycan/SM_MetalJerrycan",     # Poly Haven, branche feat/props
    "trousse": "/Game/Props/PolyHaven/MedicalBox/SM_MedicalBox",
}
PROP_ZOFF = {"sac": -10.4}   # cm (a l'echelle 1) : bas du maillage au-dessus de son pivot
# modele absent (pack non installe, feat/props pas encore fusionnee) : boite grise de meme taille
PROP_FALLBACK = {"coffre": [0.7, 0.64, 0.5], "sac": [0.65, 0.5, 0.7], "bidon": [0.35, 0.17, 0.45], "trousse": [0.52, 0.35, 0.1]}
CENTER_PIVOT = ("cylindre", "caisse")
WATER_MAT = MAT_DIR + "/M_G1_Eau"
SKIP_IMPORT = os.environ.get("G1_SKIP_IMPORT") == "1"

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log("[G1] " + str(m))


# --- matiere de blocage : sol beige, parois grises (selon la normale) ---
def bloc_material():
    path = MAT_DIR + "/M_G1_Bloc"
    if eal.does_asset_exist(path):
        return eal.load_asset(path)
    m = tools.create_asset("M_G1_Bloc", MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    n = mel.create_material_expression(m, unreal.MaterialExpressionVertexNormalWS, -900, 0)
    mask = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -700, 0)
    mask.set_editor_property("r", False); mask.set_editor_property("g", False); mask.set_editor_property("b", True)
    mel.connect_material_expressions(n, "", mask, "")
    sm = mel.create_material_expression(m, unreal.MaterialExpressionSmoothStep, -500, 0)
    lo = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -700, 120); lo.set_editor_property("r", 0.55)
    hi = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -700, 200); hi.set_editor_property("r", 0.85)
    mel.connect_material_expressions(lo, "", sm, "Min")
    mel.connect_material_expressions(hi, "", sm, "Max")
    mel.connect_material_expressions(mask, "", sm, "Value")
    wall = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -500, 200)
    wall.set_editor_property("constant", unreal.LinearColor(0.30, 0.30, 0.31, 1.0))
    flo = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -500, 320)
    flo.set_editor_property("constant", unreal.LinearColor(0.55, 0.49, 0.38, 1.0))
    lerp = mel.create_material_expression(m, unreal.MaterialExpressionLinearInterpolate, -250, 150)
    mel.connect_material_expressions(wall, "", lerp, "A")
    mel.connect_material_expressions(flo, "", lerp, "B")
    mel.connect_material_expressions(sm, "", lerp, "Alpha")
    mel.connect_material_property(lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rg = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -250, 350); rg.set_editor_property("r", 0.85)
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    m.set_editor_property("used_with_nanite", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    return m


def roche_material():
    """Roche de grotte : textures Megascans projetees dans le monde (pas d'UV), sol plus sombre et mouille."""
    path = MAT_DIR + "/M_G1_Roche"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset("M_G1_Roche", MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    wat = eal.load_asset("/Engine/Functions/Engine_MaterialFunctions01/Texturing/WorldAlignedTexture")
    wan = eal.load_asset("/Engine/Functions/Engine_MaterialFunctions01/Texturing/WorldAlignedNormal")
    size = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -1500, 0)
    size.set_editor_property("constant", unreal.LinearColor(260.0, 260.0, 260.0, 1.0))
    outs = {}
    for i, (suf, fn) in enumerate((("B", wat), ("ORM", wat), ("N", wat))):
        to = mel.create_material_expression(m, unreal.MaterialExpressionTextureObject, -1500, 150 + i * 220)
        to.set_editor_property("texture", eal.load_asset(TEX_ROCHE + suf))
        call = mel.create_material_expression(m, unreal.MaterialExpressionMaterialFunctionCall, -1200, 150 + i * 220)
        call.set_editor_property("material_function", fn)
        ok1 = mel.connect_material_expressions(to, "", call, "TextureObject")
        ok2 = mel.connect_material_expressions(size, "", call, "TextureSize")
        log("roche %s : %s %s" % (suf, ok1, ok2))
        outs[suf] = call
    # masque du sol (normale vers le haut)
    n = mel.create_material_expression(m, unreal.MaterialExpressionVertexNormalWS, -1200, -250)
    mask = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -1000, -250)
    mask.set_editor_property("r", False); mask.set_editor_property("g", False); mask.set_editor_property("b", True)
    mel.connect_material_expressions(n, "", mask, "")
    sm = mel.create_material_expression(m, unreal.MaterialExpressionSmoothStep, -800, -250)
    lo = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -1000, -150); lo.set_editor_property("r", 0.55)
    hi = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -1000, -80); hi.set_editor_property("r", 0.9)
    mel.connect_material_expressions(lo, "", sm, "Min"); mel.connect_material_expressions(hi, "", sm, "Max")
    mel.connect_material_expressions(mask, "", sm, "Value")
    # couleur : roche assombrie, sol encore plus sombre et un peu brun
    wall_t = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -900, 0)
    wall_t.set_editor_property("constant", unreal.LinearColor(0.62, 0.60, 0.57, 1.0))
    floor_t = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -900, 80)
    floor_t.set_editor_property("constant", unreal.LinearColor(0.36, 0.32, 0.27, 1.0))
    tint = mel.create_material_expression(m, unreal.MaterialExpressionLinearInterpolate, -700, 40)
    mel.connect_material_expressions(wall_t, "", tint, "A"); mel.connect_material_expressions(floor_t, "", tint, "B")
    mel.connect_material_expressions(sm, "", tint, "Alpha")
    bc = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -500, 100)
    mel.connect_material_expressions(outs["B"], "XYZ Texture", bc, "A")
    mel.connect_material_expressions(tint, "", bc, "B")
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    # rugosite : celle de la texture, plus lisse (mouille) au sol
    rmask = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -900, 300)
    rmask.set_editor_property("r", False); rmask.set_editor_property("g", True); rmask.set_editor_property("b", False)
    mel.connect_material_expressions(outs["ORM"], "XYZ Texture", rmask, "")
    wet = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -900, 380); wet.set_editor_property("r", 0.62)
    rl = mel.create_material_expression(m, unreal.MaterialExpressionLinearInterpolate, -600, 320)
    mel.connect_material_expressions(rmask, "", rl, "A"); mel.connect_material_expressions(wet, "", rl, "B")
    mel.connect_material_expressions(sm, "", rl, "Alpha")
    mel.connect_material_property(rl, "", unreal.MaterialProperty.MP_ROUGHNESS)
    spec = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -600, 400); spec.set_editor_property("r", 0.3)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    amask = mel.create_material_expression(m, unreal.MaterialExpressionComponentMask, -600, 450)
    amask.set_editor_property("r", True); amask.set_editor_property("g", False); amask.set_editor_property("b", False)
    mel.connect_material_expressions(outs["ORM"], "XYZ Texture", amask, "")
    mel.connect_material_property(amask, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    okn = mel.connect_material_property(outs["N"], "XYZ Texture", unreal.MaterialProperty.MP_NORMAL)
    log("roche normale : %s" % okn)
    m.set_editor_property("used_with_nanite", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    return m


def eau_material():
    """Eau de grotte : sombre, translucide (on voit le fond du siphon a la lampe), tres lisse."""
    path = MAT_DIR + "/M_G1_Eau"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset("M_G1_Eau", MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    m.set_editor_property("two_sided", True)
    bc = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -500, 0)
    bc.set_editor_property("constant", unreal.LinearColor(0.008, 0.016, 0.02, 1.0))
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    for prop, v, y in ((unreal.MaterialProperty.MP_ROUGHNESS, 0.06, 120), (unreal.MaterialProperty.MP_SPECULAR, 0.6, 200), (unreal.MaterialProperty.MP_OPACITY, 0.72, 280)):
        c = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, y); c.set_editor_property("r", v)
        mel.connect_material_property(c, "", prop)
    mel.recompile_material(m)
    eal.save_asset(path)
    return m


eau_material()


def code_material():
    """Decal du code peint : texture importee (Saved/G1v2/T_G1_Code.png), eclairee par la scene."""
    tex_path = MAT_DIR + "/T_G1_Code"
    t = unreal.AssetImportTask()
    t.filename = os.path.join(SRC_DIR, "T_G1_Code.png")
    t.destination_path = MAT_DIR
    t.destination_name = "T_G1_Code"
    t.automated = True
    t.replace_existing = True
    t.save = True
    tools.import_asset_tasks([t])
    tex = eal.load_asset(tex_path)
    path = MAT_DIR + "/M_G1_Code"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset("M_G1_Code", MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    ts = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -500, 0)
    ts.set_editor_property("texture", tex)
    mel.connect_material_property(ts, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(ts, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    rg = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 250); rg.set_editor_property("r", 0.7)
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(m)
    eal.save_asset(path)
    log("code peint : texture %s" % (tex is not None))
    return m


code_mat = code_material()


def prop_material(name, tex_dir, tex_name):
    """Matiere des modeles Poly Haven (BaseColor, ARM = AO/rugosite/metal, Normal) faite ici : leur
    matiere d'origine depend d'un parent de la branche feat/props, absent tant qu'elle n'est pas fusionnee."""
    texs = {k: eal.load_asset("%s/T_%s_%s" % (tex_dir, tex_name, k)) for k in ("BaseColor", "ARM", "Normal")}
    if not all(texs.values()):
        log("matiere %s : textures absentes %s" % (name, [k for k, v in texs.items() if not v]))
        return None
    def sampler(t):
        # le type d'echantillonneur doit suivre la compression de la texture, sinon la matiere ne compile pas
        cs = t.get_editor_property("compression_settings")
        if cs == unreal.TextureCompressionSettings.TC_NORMALMAP:
            return unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
        if cs == unreal.TextureCompressionSettings.TC_MASKS:
            return unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
        if cs == unreal.TextureCompressionSettings.TC_GRAYSCALE:
            return unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE if not t.get_editor_property("srgb") else unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE
        return unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if t.get_editor_property("srgb") else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    path = MAT_DIR + "/" + name
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    bc = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -600, -200)
    bc.set_editor_property("sampler_type", sampler(texs["BaseColor"]))
    bc.set_editor_property("texture", texs["BaseColor"])
    mel.connect_material_property(bc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    arm = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -600, 50)
    arm.set_editor_property("texture", texs["ARM"])
    arm.set_editor_property("sampler_type", sampler(texs["ARM"]))
    mel.connect_material_property(arm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(arm, "G", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(arm, "B", unreal.MaterialProperty.MP_METALLIC)
    nm = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -600, 300)
    nm.set_editor_property("texture", texs["Normal"])
    nm.set_editor_property("sampler_type", sampler(texs["Normal"]))
    mel.connect_material_property(nm, "RGB", unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(m)
    eal.save_asset(path)
    log("matiere %s : %s" % (name, {k: str(v.get_editor_property("compression_settings")) for k, v in texs.items()}))
    return m


PH = "/Game/Props/PolyHaven/"
PROP_MATS = {k: v for k, v in (("bidon", prop_material("M_G1_Bidon", PH + "MetalJerrycan", "MetalJerrycan")),
                                ("trousse", prop_material("M_G1_Trousse", PH + "MedicalBox", "MedicalBox"))) if v}
log("matieres des contenants : %s" % list(PROP_MATS))


def croquis_texture():
    """Feuille du croquis du bunker 1 (objet BunkerSketch), affichee en plein ecran par le HUD."""
    src = os.path.join(SRC_DIR, "T_G1_Croquis.png")
    if not os.path.exists(src):
        log("croquis : %s absent" % src)
        return
    t = unreal.AssetImportTask()
    t.filename = src
    t.destination_path = MAT_DIR
    t.destination_name = "T_G1_Croquis"
    t.automated = True
    t.replace_existing = True
    t.save = False
    tools.import_asset_tasks([t])
    tex = eal.load_asset(MAT_DIR + "/T_G1_Croquis")
    if tex:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        tex.set_editor_property("never_stream", True)
        eal.save_asset(MAT_DIR + "/T_G1_Croquis")
    log("croquis : texture %s" % (tex is not None))


croquis_texture()
bloc = bloc_material()
if ROCK_MAT.endswith("M_G1_Roche"):
    roche_material()
rock_mat = eal.load_asset(ROCK_MAT) or bloc
water_mat = eal.load_asset(WATER_MAT)
data = json.load(open(DATA, encoding="utf-8"))
try:
    sme = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
except Exception:
    sme = None


def import_obj(name, mat, nanite, collide):
    path = MESH_DIR + "/" + name
    if not SKIP_IMPORT:
        t = unreal.AssetImportTask()
        t.filename = os.path.join(SRC_DIR, name + ".obj")
        t.destination_path = MESH_DIR
        t.destination_name = name
        t.automated = True
        t.replace_existing = True
        t.save = False
        tools.import_asset_tasks([t])
    sm = eal.load_asset(path)
    if sm is None:
        log("IMPORT RATE : " + name)
        return None
    sm.set_material(0, mat)
    if not SKIP_IMPORT:
        body = sm.get_editor_property("body_setup")
        body.set_editor_property("collision_trace_flag",
                                 unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE if collide else unreal.CollisionTraceFlag.CTF_USE_DEFAULT)
        if not collide:
            # l'import fabrique une enveloppe convexe de tout le ruban : elle ferait un mur invisible
            unreal.EditorStaticMeshLibrary.remove_collisions(sm)
            body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
        ns = sm.get_editor_property("nanite_settings")
        ns.set_editor_property("enabled", nanite)
        if sme:
            sme.set_nanite_settings(sm, ns, apply_changes=True)
        else:
            sm.set_editor_property("nanite_settings", ns)
    eal.save_asset(path, only_if_is_dirty=False)
    return sm


meshes = {}
for a in data["actors"]:
    if a["kind"] == "rock":
        meshes[a["name"]] = import_obj(a["name"], rock_mat, True, True)
    elif a["kind"] == "water":
        meshes[a["name"]] = import_obj(a["name"], water_mat, False, False)
# menage : matieres creees par l'import
for p in eal.list_assets(MESH_DIR, recursive=False):
    obj_name = p.split("/")[-1].split(".")[0]
    if not obj_name.startswith("G1_"):
        eal.delete_asset(p)
log("maillages : %d" % len([m for m in meshes.values() if m]))

# --- carte ---
# l'ancienne carte est effacee sur le disque (delete_asset ne suffit pas en commandlet : on repartirait d'elle)
umap = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), "Maps", "L_Grotte_G1.umap")
if os.path.exists(umap):
    os.remove(umap)
    log("ancienne carte effacee")
ok = eal.duplicate_asset(SRC_MAP, MAP)
log("copie de L_Sandbox : %s" % (ok is not None))
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
start = [a for a in data["actors"] if a["kind"] == "start"][0]
nav = [a for a in data["actors"] if a["kind"] == "nav"][0]
removed = 0
for a in ell.get_all_level_actors():
    n = a.get_name()
    cn = a.get_class().get_name()
    if n.startswith("SelvaTerrain") or n.startswith("SelvaScatter") or n.startswith("SelvaTree") or cn in ("StaticMeshActor", "Landscape", "TextRenderActor", "TargetPoint", "PointLight", "SpotLight", "LocalFogVolume", "DecalActor", "SelvaItemPickup", "SelvaCaveWater", "SelvaCaveAmbush", "SelvaCaveZone", "SelvaCaveCheckpoint", "SelvaCavePortal", "SelvaRope", "SelvaBarricadeSocket", "SelvaCaveThreshold", "SelvaGate") or "Parcours" in [str(t) for t in a.tags]:
        ell.destroy_actor(a)
        removed += 1
    elif cn == "PlayerStart":
        a.set_actor_location_and_rotation(unreal.Vector(*start["loc"]), unreal.Rotator(0.0, 0.0, start["yaw"]), False, False)
    elif cn == "NavMeshBoundsVolume":
        ell.destroy_actor(a)
    elif cn == "ExponentialHeightFog":
        a.get_component_by_class(unreal.ExponentialHeightFogComponent).set_editor_property("fog_density", 0.002)
log("retires : %d" % removed)
kept = {}
for a in ell.get_all_level_actors():
    kept[a.get_class().get_name()] = kept.get(a.get_class().get_name(), 0) + 1
log("gardes : %s" % kept)

zone_cls = unreal.load_class(None, "/Script/Selva.SelvaCaveZone")
cp_cls = unreal.load_class(None, "/Script/Selva.SelvaCaveCheckpoint")


def rot(yaw, pitch=0.0):
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = pitch, yaw, 0.0
    return r


prop_meshes = {k: eal.load_asset(v) for k, v in PROPS.items()}
log("decor : %s" % {k: (v is not None) for k, v in prop_meshes.items()})
count = {}
for a in data["actors"]:
    k = a["kind"]
    if k in ("start",):
        continue
    if k in ("rock", "water"):
        sm = meshes.get(a["name"])
        if not sm:
            continue
        act = ell.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), rot(0.0))
        c = act.static_mesh_component
        c.set_static_mesh(sm)
        c.set_editor_property("cast_shadow_as_two_sided", True)
        if k == "water":
            c.set_collision_profile_name("NoCollision")
            c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            c.set_editor_property("cast_shadow", False)
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Roche" if k == "rock" else "G1/Eau")
        count[k] = count.get(k, 0) + 1
        continue
    loc = unreal.Vector(*a["loc"])
    if k == "nav":
        act = ell.spawn_actor_from_class(unreal.NavMeshBoundsVolume, loc, rot(0.0))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_folder_path("G1/Regles")
    elif k == "label":
        act = ell.spawn_actor_from_class(unreal.TextRenderActor, loc, rot(a["yaw"]))
        c = act.text_render
        c.set_text(a["text"].replace("\n", "<br>"))
        c.set_world_size(a["size"])
        c.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        c.set_text_render_color(unreal.Color(90, 200, 230, 255))
        act.set_actor_label("Repere_" + a["text"].split("\n")[0][:28])
        act.set_folder_path("G1/Reperes")
    elif k == "light":
        act = ell.spawn_actor_from_class(unreal.PointLight, loc, rot(0.0))
        c = act.point_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
        c.set_intensity(a["k"] * LUMENS)
        c.set_attenuation_radius(a["radius"])
        c.set_cast_shadows(False)
        act.set_folder_path("G1/Eclairage_chantier")
    elif k == "prop":
        sm = prop_meshes.get(a["mesh"])
        scale = a["scale"]
        if not sm and a["mesh"] in PROP_FALLBACK:
            sm, scale = prop_meshes["caisse"], PROP_FALLBACK[a["mesh"]]
            loc = unreal.Vector(loc.x, loc.y, loc.z + 50.0 * scale[2])
        elif not sm:
            continue
        elif a["mesh"] in CENTER_PIVOT:
            loc = unreal.Vector(loc.x, loc.y, loc.z + 50.0 * scale[2])
        else:
            loc = unreal.Vector(loc.x, loc.y, loc.z + PROP_ZOFF.get(a["mesh"], 0.0) * scale[2])
        act = ell.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot(a["yaw"]))
        act.static_mesh_component.set_static_mesh(sm)
        act.set_actor_scale3d(unreal.Vector(*scale))
        if a["mesh"] in PROP_MATS and sm != prop_meshes["caisse"]:
            act.static_mesh_component.set_material(0, PROP_MATS[a["mesh"]])
        if a["mesh"] == "liane":
            act.static_mesh_component.set_collision_profile_name("NoCollision")
            act.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        act.set_folder_path(a["folder"])
    elif k == "cavewater":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCaveWater"), loc, rot(0.0))
        act.set_editor_property("half_size", unreal.Vector(*a["half"]))
        act.set_editor_property("breath_seconds", a["breath"])
        act.get_component_by_class(unreal.BoxComponent).set_box_extent(unreal.Vector(*a["half"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Jeu")
    elif k == "ambush":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCaveAmbush"), loc, rot(0.0))
        act.set_editor_property("half_size", unreal.Vector(*a["half"]))
        act.get_component_by_class(unreal.BoxComponent).set_box_extent(unreal.Vector(*a["half"]))
        act.set_editor_property("spawn_points", [unreal.Vector(*p) for p in a["points"]])
        act.set_editor_property("alert_on_spawn", a["alert"])
        act.set_editor_property("double_for_group", a["double"])
        act.set_editor_property("title", a["title"])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Jeu/Mutants")
    elif k == "code":
        # panneau plat (Plane 1 m, normale +Z) colle au mur : X du panneau = sens de lecture, Z = vers le joueur
        fwd = unreal.Vector(*a["face"])                       # du mur vers la salle
        right = unreal.Vector(fwd.y, -fwd.x, 0.0)             # a droite du lecteur qui regarde le mur
        r = unreal.MathLibrary.make_rot_from_xz(right, fwd)
        act = ell.spawn_actor_from_class(unreal.StaticMeshActor, loc, r)
        c = act.static_mesh_component
        c.set_static_mesh(eal.load_asset("/Engine/BasicShapes/Plane"))
        c.set_material(0, code_mat)
        c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        c.set_editor_property("cast_shadow", False)
        act.set_actor_scale3d(unreal.Vector(a["width"] / 100.0, a["width"] / 100.0 / 4.0, 1.0))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Jeu")
    elif k == "pickup":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaItemPickup"), loc, rot(a["yaw"]))
        act.set_editor_property("item_id", unreal.Name(a["item"]))
        act.set_editor_property("count", a["count"])
        act.set_folder_path("G1/Jeu/Butin")
    elif k == "spot":
        act = ell.spawn_actor_from_class(unreal.SpotLight, loc, rot(a["yaw"], a["pitch"]))
        c = act.spot_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
        c.set_intensity(a["lumens"])
        c.set_light_color(unreal.LinearColor(a["color"][0], a["color"][1], a["color"][2], 1.0))
        c.set_inner_cone_angle(a["inner"])
        c.set_outer_cone_angle(a["outer"])
        c.set_attenuation_radius(a["radius"])
        c.set_cast_shadows(a["shadows"])
        c.set_editor_property("volumetric_scattering_intensity", 2.0)
        act.set_editor_property("tags", [unreal.Name(a["tag"])])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Eclairage")
    elif k == "fog":
        cls = getattr(unreal, "LocalFogVolume", None)
        if cls is None:
            log("pas de LocalFogVolume")
            continue
        act = ell.spawn_actor_from_class(cls, loc, rot(0.0))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        fc = act.get_component_by_class(unreal.LocalFogVolumeComponent)
        for prop, val in (("radial_fog_extinction", a["density"]), ("height_fog_extinction", a["density"] * 0.5)):
            try:
                fc.set_editor_property(prop, val)
            except Exception as e:
                log("brume %s : %s" % (prop, e))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Eclairage")
    elif k == "checkpoint":
        act = ell.spawn_actor_from_class(cp_cls, loc, rot(a["yaw"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "zone":
        act = ell.spawn_actor_from_class(zone_cls, loc, rot(a["yaw"]))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles/Zones")
    elif k == "threshold":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCaveThreshold"), loc, rot(a["yaw"]))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "barricade":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaBarricadeSocket"), loc, rot(a["yaw"]))
        act.set_editor_property("width", a["width"])
        act.set_editor_property("height", a["height"])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "portal":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCavePortal"), loc, rot(a["yaw"]))
        act.set_editor_property("target_map", a["target"])
        act.set_editor_property("portal_name", unreal.Name(a["portal"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "wp":
        act = ell.spawn_actor_from_class(unreal.TargetPoint, loc, rot(0.0))
        tags = [unreal.Name(a.get("tag", "Parcours")), unreal.Name(a["order"])]
        if a["label"]:
            tags.append(unreal.Name(a["label"]))
        act.set_editor_property("tags", tags)
        act.set_actor_label(a.get("tag", "Parcours") + "_" + a["order"])
        act.set_folder_path("G1/Parcours/" + a.get("tag", "Parcours"))
    count[k] = count.get(k, 0) + 1
log("poses : %s" % count)
saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
