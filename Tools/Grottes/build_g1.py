# Construit /Game/Maps/L_Grotte_G1 a partir de g1_data.json (lance en commandlet pythonscript).
import json
import unreal

DATA = r"C:\Users\huglg\AppData\Local\Temp\claude\s\578261766872\scratchpad\g1_data.json"
MAP = "/Game/Maps/L_Grotte_G1"
SRC = "/Game/Maps/L_Sandbox"
LUMENS = 120.0

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log("[G1] " + str(m))


# --- matieres ---
if not eal.does_asset_exist("/Game/Blockout/M_Bloc"):
    m = tools.create_asset("M_Bloc", "/Game/Blockout", unreal.Material, unreal.MaterialFactoryNew())
    col = mel.create_material_expression(m, unreal.MaterialExpressionVectorParameter, -400, 0)
    col.set_editor_property("parameter_name", "Couleur")
    col.set_editor_property("default_value", unreal.LinearColor(0.5, 0.5, 0.5, 1.0))
    mel.connect_material_property(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rg = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 250)
    rg.set_editor_property("r", 0.9)
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(m)
    eal.save_asset("/Game/Blockout/M_Bloc")
parent = eal.load_asset("/Game/Blockout/M_Bloc")
mats = {"gris": eal.load_asset("/Engine/EngineMaterials/WorldGridMaterial")}
for key, name, c in (("verrou", "MI_Bloc_Verrou", (1.0, 0.35, 0.02)), ("eau", "MI_Bloc_Eau", (0.05, 0.25, 0.6)), ("calcite", "MI_Bloc_Calcite", (0.85, 0.82, 0.7))):
    path = "/Game/Blockout/" + name
    if not eal.does_asset_exist(path):
        mi = tools.create_asset(name, "/Game/Blockout", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, parent)
        mel.set_material_instance_vector_parameter_value(mi, "Couleur", unreal.LinearColor(c[0], c[1], c[2], 1.0))
        eal.save_asset(path)
    mats[key] = eal.load_asset(path)
log("matieres ok")

# --- carte ---
if eal.does_asset_exist(MAP):
    eal.delete_asset(MAP)
ok = eal.duplicate_asset(SRC, MAP)
log("duplication : %s" % (ok is not None))
unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
log("monde : %s" % world.get_path_name())

data = json.load(open(DATA, encoding="utf-8"))
start = [a for a in data["actors"] if a["kind"] == "start"][0]
nav = [a for a in data["actors"] if a["kind"] == "nav"][0]
removed = 0
for a in ell.get_all_level_actors():
    n = a.get_name()
    cn = a.get_class().get_name()
    if n.startswith("SelvaTerrain") or n.startswith("SelvaScatter") or n.startswith("SelvaTree"):
        ell.destroy_actor(a)
        removed += 1
    elif cn == "PlayerStart":
        a.set_actor_location_and_rotation(unreal.Vector(*start["loc"]), unreal.Rotator(0.0, 0.0, start["yaw"]), False, False)
    elif cn == "NavMeshBoundsVolume":
        a.set_actor_location(unreal.Vector(*nav["loc"]), False, False)
        a.set_actor_scale3d(unreal.Vector(*nav["scale"]))
    elif cn == "ExponentialHeightFog":
        a.get_component_by_class(unreal.ExponentialHeightFogComponent).set_editor_property("fog_density", 0.002)
log("retires : %d" % removed)

cube = eal.load_asset("/Engine/BasicShapes/Cube")
zone_cls = unreal.load_class(None, "/Script/Selva.SelvaCaveZone")
cp_cls = unreal.load_class(None, "/Script/Selva.SelvaCaveCheckpoint")


def rot(pitch, yaw):
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = pitch, yaw, 0.0
    return r


count = {}
for a in data["actors"]:
    k = a["kind"]
    if k in ("start", "nav"):
        continue
    loc = unreal.Vector(*a["loc"])
    if k == "box":
        act = ell.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot(a["rot"][0], a["rot"][1]))
        c = act.static_mesh_component
        c.set_static_mesh(cube)
        c.set_material(0, mats[a["mat"]])
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_actor_label(a["name"])
        act.set_folder_path(a["folder"])
    elif k == "label":
        act = ell.spawn_actor_from_class(unreal.TextRenderActor, loc, rot(0.0, a["yaw"]))
        c = act.text_render
        c.set_text(a["text"].replace("\n", "<br>"))
        c.set_world_size(a["size"])
        c.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        c.set_text_render_color(unreal.Color(a["color"][2], a["color"][1], a["color"][0], 255))
        act.set_actor_label("Repere_" + a["text"].split("\n")[0][:28])
        act.set_folder_path("G1/Reperes")
    elif k == "light":
        act = ell.spawn_actor_from_class(unreal.PointLight, loc, rot(0.0, 0.0))
        c = act.point_light_component
        c.set_mobility(unreal.ComponentMobility.MOVABLE)
        c.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
        c.set_intensity(a["k"] * LUMENS)
        c.set_attenuation_radius(a["radius"])
        c.set_cast_shadows(False)
        act.set_folder_path("G1/Eclairage_chantier")
    elif k == "checkpoint":
        act = ell.spawn_actor_from_class(cp_cls, loc, rot(0.0, a["yaw"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "zone":
        act = ell.spawn_actor_from_class(zone_cls, loc, rot(0.0, a["yaw"]))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "gate":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaGate"), loc, rot(0.0, a["yaw"]))
        act.set_editor_property("gate_type", getattr(unreal.SelvaGateType, a["type"]))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.get_component_by_class(unreal.StaticMeshComponent).set_material(0, mats["verrou"])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "threshold":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCaveThreshold"), loc, rot(0.0, a["yaw"]))
        act.set_actor_scale3d(unreal.Vector(*a["scale"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "barricade":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaBarricadeSocket"), loc, rot(0.0, a["yaw"]))
        act.set_editor_property("width", a["width"])
        act.set_editor_property("height", a["height"])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "rope":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaRope"), loc, rot(0.0, a["yaw"]))
        act.set_editor_property("length", a["length"])
        act.set_editor_property("half_width", a["half_width"])
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "portal":
        act = ell.spawn_actor_from_class(unreal.load_class(None, "/Script/Selva.SelvaCavePortal"), loc, rot(0.0, a["yaw"]))
        act.set_editor_property("target_map", a["target"])
        act.set_editor_property("portal_name", unreal.Name(a["portal"]))
        act.set_actor_label(a["name"])
        act.set_folder_path("G1/Regles")
    elif k == "wp":
        act = ell.spawn_actor_from_class(unreal.TargetPoint, loc, rot(0.0, 0.0))
        tags = [unreal.Name(a.get("tag", "Parcours")), unreal.Name(a["order"])]
        if a["label"]:
            tags.append(unreal.Name(a["label"]))
        act.set_editor_property("tags", tags)
        act.set_actor_label(a.get("tag", "Parcours") + "_" + a["order"])
        act.set_folder_path("G1/Parcours")
    count[k] = count.get(k, 0) + 1
log("poses : %s" % count)
try:
    unreal.SystemLibrary.execute_console_command(world, "RebuildNavigation")
    log("navigation reconstruite")
except Exception as e:
    log("navigation : %s" % e)
saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
