# Construit /Game/Maps/L_Ile : Landscape tire du relief genere (gen_relief.py), fleuve, lacs, reperes du plan de depart.
# Ne touche a aucune autre carte. Etapes :
#   python -I Tools/Ile/gen_relief.py            (relief, biomes, ile_meta.json dans Tools/Ile)
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=<chemin>/Tools/Ile/build_ile.py -unattended -AllowCommandletRendering
# -AllowCommandletRendering est obligatoire : les calques du Landscape se fusionnent sur la carte graphique.
import json
import math
import os
import unreal

D = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Tools", "Ile")
MAP = "/Game/Maps/L_Ile"
SRC = "/Game/Maps/L_Sandbox"
MAT = "/Game/Materials/M_IleBrouillon"

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
meta = json.load(open(D + r"\ile_meta.json", encoding="utf-8"))


def log(m):
    unreal.log("[Ile] " + str(m))


# ------------------------------------------------------------------ matiere d'ebauche du sol
def build_material():
    if eal.does_asset_exist(MAT):
        eal.delete_asset(MAT)
    m = tools.create_asset("M_IleBrouillon", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    X = [-1800]

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def link(a, b, inp, out=""):
        mel.connect_material_expressions(a, out, b, inp)

    def ramp(src, a, b, x, y):
        """saturate((src - a) / (b - a))"""
        s = node(unreal.MaterialExpressionSubtract, x, y, const_b=a)
        link(src, s, "A")
        d = node(unreal.MaterialExpressionDivide, x + 150, y, const_b=(b - a))
        link(s, d, "A")
        t = node(unreal.MaterialExpressionSaturate, x + 300, y)
        link(d, t, "")
        return t

    def col(r, g, b, x, y):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(r, g, b, 1.0))

    def lerp(a, b, alpha, x, y):
        l_ = node(unreal.MaterialExpressionLinearInterpolate, x, y)
        link(a, l_, "A")
        link(b, l_, "B")
        link(alpha, l_, "Alpha")
        return l_

    wp = node(unreal.MaterialExpressionWorldPosition, -1800, 0)
    z = node(unreal.MaterialExpressionComponentMask, -1600, 0, r=False, g=False, b=True, a=False)
    link(wp, z, "")
    zm = node(unreal.MaterialExpressionDivide, -1450, 0, const_b=100.0)    # altitude en metres
    link(z, zm, "A")
    nrm = node(unreal.MaterialExpressionVertexNormalWS, -1800, 400)
    nz = node(unreal.MaterialExpressionComponentMask, -1600, 400, r=False, g=False, b=True, a=False)
    link(nrm, nz, "")

    wet = col(0.20, 0.17, 0.12, -1000, -300)
    sand = col(0.55, 0.47, 0.32, -1000, -200)
    grass = col(0.09, 0.17, 0.05, -1000, -100)
    high = col(0.16, 0.20, 0.10, -1000, 0)
    rock = col(0.20, 0.19, 0.17, -1000, 100)

    w_wet = ramp(zm, -0.6, 0.35, -1300, -300)       # sous l'eau -> sable mouille
    w_grass = ramp(zm, 1.5, 2.6, -1300, -150)       # sable -> sous-bois
    w_high = ramp(zm, 120.0, 260.0, -1300, 0)       # plateau du tepui plus sec
    w_flat = ramp(nz, 0.62, 0.80, -1300, 400)       # pente forte -> roche

    # couleurs des biomes de la carte v4 (texture tiree du relief), plaquees en coordonnees du monde
    xy = node(unreal.MaterialExpressionComponentMask, -1600, -600, r=True, g=True, b=False, a=False)
    link(wp, xy, "")
    org = node(unreal.MaterialExpressionConstant2Vector, -1600, -500, r=-meta["position_cm"][0], g=-meta["position_cm"][1])
    add = node(unreal.MaterialExpressionAdd, -1450, -600)
    link(xy, add, "A")
    link(org, add, "B")
    ext = node(unreal.MaterialExpressionConstant2Vector, -1450, -500, r=meta["taille_m"][0] * 100.0, g=meta["taille_m"][1] * 100.0)
    uv = node(unreal.MaterialExpressionDivide, -1300, -600)
    link(add, uv, "A")
    link(ext, uv, "B")
    tex = node(unreal.MaterialExpressionTextureSample, -1100, -600, texture=BIOMES)
    link(uv, tex, "UVs")
    c4 = lerp(rock, tex, w_flat, -150, 100)
    mel.connect_material_expressions(tex, "RGB", c4, "B")

    # (pas de quadrillage : des traits fins font du moire a distance ; les poteaux de reperes donnent l'echelle)
    mel.connect_material_property(c4, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rg = node(unreal.MaterialExpressionConstant, 0, 400, r=0.92)
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(m)
    eal.save_asset(MAT)
    return eal.load_asset(MAT)


task = unreal.AssetImportTask()
task.set_editor_property("filename", D + r"\ile_biomes.png")
task.set_editor_property("destination_path", "/Game/Ile")
task.set_editor_property("destination_name", "T_IleBiomes")
task.set_editor_property("replace_existing", True)
task.set_editor_property("automated", True)
task.set_editor_property("save", True)
tools.import_asset_tasks([task])
BIOMES = eal.load_asset("/Game/Ile/T_IleBiomes")
log("texture des biomes : %s" % (BIOMES.get_path_name() if BIOMES else "ECHEC"))
mat = build_material()
log("matiere : %s" % mat.get_path_name())

# ------------------------------------------------------------------ carte
if eal.does_asset_exist(MAP):
    eal.delete_asset(MAP)
eal.duplicate_asset(SRC, MAP)
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
log("monde : %s" % world.get_path_name())

KEEP = {"DirectionalLight", "SkyLight", "SkyAtmosphere", "ExponentialHeightFog", "VolumetricCloud", "PostProcessVolume",
        "PlayerStart", "NavMeshBoundsVolume", "WorldSettings", "SelvaDayNightCycle", "SphereReflectionCapture",
        "WorldDataLayers", "LevelBounds", "AbstractNavData", "RecastNavMesh", "GameplayDebuggerPlayerManager"}
removed = {}
kept = []
for a in ell.get_all_level_actors():
    cn = a.get_class().get_name()
    if cn in KEEP or cn.startswith("SelvaDayNight") or "Sky" in cn:
        kept.append(cn)
        continue
    removed[cn] = removed.get(cn, 0) + 1
    ell.destroy_actor(a)
log("gardes : %s" % sorted(set(kept)))
log("retires : %s" % removed)

# ------------------------------------------------------------------ terrain
pos = meta["position_cm"]
sc = meta["echelle_cm"]
land = unreal.SelvaEditorTools.create_landscape_from_raw16(
    world, D + r"\ile_heightmap.r16", meta["nx"], meta["ny"], meta["quads_par_section"], meta["sections_par_composant"],
    unreal.Vector(pos[0], pos[1], pos[2]), unreal.Vector(sc[0], sc[1], sc[2]), mat, "Ile_Terrain")   # echelle d'acteur en cm par quad (200 = 2 m)
log("landscape : %s" % (land.get_name() if land else "ECHEC"))
if land:
    land.set_folder_path("Ile")


def rot(yaw):
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = 0.0, yaw, 0.0
    return r


# ------------------------------------------------------------------ eau : fleuve a 0 m, lacs a leur niveau
plane = eal.load_asset("/Engine/BasicShapes/Plane")
# eau d'ebauche opaque et sombre : l'eau M_SelvaWater vue de haut renvoie le ciel et parait blanche
WMI = "/Game/Blockout/MI_Ile_Eau"
if not eal.does_asset_exist(WMI):
    wmi = tools.create_asset("MI_Ile_Eau", "/Game/Blockout", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(wmi, eal.load_asset("/Game/Blockout/M_Bloc"))
    mel.set_material_instance_vector_parameter_value(wmi, "Couleur", unreal.LinearColor(0.012, 0.05, 0.065, 1.0))
    eal.save_asset(WMI)
water_mat = eal.load_asset(WMI)


def water(name, x_m, y_m, z_m, sx_m, sy_m):
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x_m * 100.0, y_m * 100.0, z_m * 100.0), rot(0.0))
    c = a.static_mesh_component
    c.set_static_mesh(plane)
    c.set_material(0, water_mat)
    c.set_collision_profile_name("NoCollision")
    c.set_cast_shadow(False)
    a.set_actor_scale3d(unreal.Vector(sx_m, sy_m, 1.0))   # le plan de base fait 1 m
    a.set_actor_label(name)
    a.set_folder_path("Ile/Eau")
    return a


water("Eau_Fleuve", 0.0, 0.0, 0.0, meta["taille_m"][0] + 4000.0, meta["taille_m"][1] + 4000.0)
for lk in meta["lacs"]:
    cx, cy = lk["centre_m"]
    water("Eau_" + lk["nom"], cx, cy, lk["niveau_m"], lk["taille_m"][0], lk["taille_m"][1])
r = meta["reperes"]
SD = meta.get("echelle_depart", 1.0)        # zone de depart agrandie ou non
water("Eau_bassin_cascade", r["bassin"][0], r["bassin"][1], meta["bassin_cascade_niveau_m"], 34.0 * SD, 34.0 * SD)

# ------------------------------------------------------------------ depart : joueur sur la plage, face a la foret
b = r["barque"]
dj = meta["depart_joueur"]                  # x, y, sol, cap (calcules par gen_relief.py)
ps = (dj[0], dj[1], max(dj[2], 0.0) + 1.1)
yaw = dj[3]
for a in ell.get_all_level_actors():
    cn = a.get_class().get_name()
    if cn == "PlayerStart":
        a.set_actor_location_and_rotation(unreal.Vector(ps[0] * 100.0, ps[1] * 100.0, ps[2] * 100.0), rot(yaw), False, False)
    elif cn == "NavMeshBoundsVolume":
        cl = r["clairiere"]
        a.set_actor_location(unreal.Vector(cl[0] * 100.0, cl[1] * 100.0, 2000.0), False, False)
        a.set_actor_scale3d(unreal.Vector(450.0 * SD, 380.0 * SD, 60.0))
log("depart : %s, cap %.1f" % (ps, yaw))

# ------------------------------------------------------------------ reperes du plan de depart (poteaux + noms)
cyl = eal.load_asset("/Engine/BasicShapes/Cylinder")
cube = eal.load_asset("/Engine/BasicShapes/Cube")
bloc = eal.load_asset("/Game/Blockout/MI_Bloc_Verrou")
NOMS = {"barque": "Barque cassée", "clairiere": "Clairière du camp", "cascade_haut": "Haut de la cascade", "bassin": "Bassin",
        "porche_g1": "Porche de G1", "terrasse": "Terrasse", "embouchure": "Embouchure du ruisseau", "pirogue": "Pirogue",
        "pont_tronc": "Pont tronc"}
for k, (x, y, z) in r.items():
    zz = max(z, 0.0)
    p = ell.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x * 100.0, y * 100.0, zz * 100.0 + 150.0), rot(0.0))
    p.static_mesh_component.set_static_mesh(cyl)
    p.static_mesh_component.set_material(0, bloc)
    p.set_actor_scale3d(unreal.Vector(0.25, 0.25, 3.0))
    p.set_actor_label("Repere_" + k)
    p.set_folder_path("Ile/Reperes")
    for side, dy in (("a", 0.0), ("b", 180.0)):          # lisible des deux cotes
        t = ell.spawn_actor_from_class(unreal.TextRenderActor, unreal.Vector(x * 100.0, y * 100.0, zz * 100.0 + 380.0), rot(yaw + 180.0 + dy))
        tr = t.text_render
        tr.set_text(NOMS.get(k, k))
        tr.set_world_size(90.0)
        tr.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        tr.set_text_render_color(unreal.Color(255, 255, 255, 255))
        t.set_actor_label("Nom_%s_%s" % (k, side))
        t.set_folder_path("Ile/Reperes")
# barque provisoire : bloc de 5 m couche sur le flanc, a moitie dans l'eau
bq = ell.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(b[0] * 100.0, b[1] * 100.0, 10.0), rot(yaw + 75.0))
bq.static_mesh_component.set_static_mesh(cube)
bq.static_mesh_component.set_material(0, bloc)
bq.set_actor_scale3d(unreal.Vector(5.0, 1.6, 0.7))
rb = unreal.Rotator()
rb.pitch, rb.yaw, rb.roll = 0.0, yaw + 75.0, 18.0
bq.set_actor_rotation(rb, False)
bq.set_actor_label("Barque_provisoire")
bq.set_folder_path("Ile/Reperes")

saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
