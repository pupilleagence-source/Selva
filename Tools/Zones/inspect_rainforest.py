"""Inventaire du Rain Forest Pack (Content/RainforestPack) : maillages (Nanite, triangles, taille, matieres) et
composition de la carte de demonstration (instances de feuillage par maillage, brouillard, lumieres, post-traitement).
Lecture seule : rien n'est enregistre. Usage : Tools/Zones/ue_script.ps1 inspect_rainforest.py [Showcase]"""
import sys

import unreal

eal = unreal.EditorAssetLibrary
ROOT = "/Game/RainforestPack"
CARTE = (sys.argv[1] if len(sys.argv) > 1 else "Showcase").strip()


def log(m):
    unreal.log("[RF] " + str(m))


# ---------------------------------------------------------------- maillages
for path in sorted(eal.list_assets(ROOT + "/Meshes", recursive=True, include_folder=False)):
    a = eal.find_asset_data(path)
    if str(a.asset_class_path.asset_name) != "StaticMesh":
        continue
    m = eal.load_asset(path)
    ns = m.get_editor_property("nanite_settings")
    bb = m.get_bounding_box()
    ex = bb.max - bb.min
    mats = []
    for sm in m.get_editor_property("static_materials"):
        mi = sm.material_interface
        if mi is None:
            continue
        base = mi.get_base_material()
        blend = str(base.get_editor_property("blend_mode")).split(".")[-1].replace("BLEND_", "") if base else "?"
        mats.append("%s:%s" % (mi.get_name(), blend))
    log("mesh %-34s nanite=%d lods=%d tris=%7d  %5.1f x %5.1f x %5.1f m  %s" % (
        m.get_name(), ns.enabled, m.get_num_lods(), m.get_num_triangles(0), ex.x / 100, ex.y / 100, ex.z / 100, " ".join(mats)))

# ---------------------------------------------------------------- carte de demonstration
w = unreal.EditorLoadingAndSavingUtils.load_map("%s/Maps/%s" % (ROOT, CARTE))
log("carte %s : %s" % (CARTE, w.get_path_name() if w else "ECHEC"))
counts = {}
bounds = None
for act in unreal.EditorLevelLibrary.get_all_level_actors():
    cls = act.get_class().get_name()
    for c in act.get_components_by_class(unreal.InstancedStaticMeshComponent):
        sm = c.get_editor_property("static_mesh")
        if sm is None:
            continue
        n = c.get_instance_count()
        k = sm.get_name()
        e = counts.setdefault(k, [0, 0.0, 0.0, set()])
        e[0] += n
        e[1] = c.get_editor_property("instance_end_cull_distance") / 100.0
        e[2] = 1.0 if c.get_editor_property("cast_shadow") else 0.0
        e[3].add(cls)
    if cls in ("ExponentialHeightFog", "DirectionalLight", "SkyLight", "PostProcessVolume", "SkyAtmosphere", "VolumetricCloud"):
        comp = act.get_component_by_class(unreal.SceneComponent)
        props = []
        if cls == "ExponentialHeightFog":
            f = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            for p in ("fog_density", "fog_height_falloff", "start_distance", "volumetric_fog", "volumetric_fog_extinction_scale",
                      "volumetric_fog_distance", "volumetric_fog_albedo", "fog_inscattering_luminance"):
                try:
                    props.append("%s=%s" % (p, f.get_editor_property(p)))
                except Exception:
                    pass
        elif cls == "DirectionalLight":
            l = act.get_component_by_class(unreal.DirectionalLightComponent)
            props = ["intensity=%s" % l.get_editor_property("intensity"), "rot=%s" % act.get_actor_rotation(),
                     "color=%s" % l.get_editor_property("light_color"), "temp=%s" % l.get_editor_property("temperature")]
        elif cls == "SkyLight":
            l = act.get_component_by_class(unreal.SkyLightComponent)
            props = ["intensity=%s" % l.get_editor_property("intensity"), "real_time=%s" % l.get_editor_property("real_time_capture")]
        elif cls == "PostProcessVolume":
            s = act.get_editor_property("settings")
            for p in ("auto_exposure_bias", "auto_exposure_min_brightness", "auto_exposure_max_brightness", "bloom_intensity",
                      "color_saturation", "color_contrast", "white_temp", "vignette_intensity"):
                try:
                    props.append("%s=%s" % (p, s.get_editor_property(p)))
                except Exception:
                    pass
            props.append("unbound=%s" % act.get_editor_property("unbound"))
        log("acteur %s %s : %s" % (cls, act.get_actor_label(), " ; ".join(props)))
for k, (n, cull, sh, cl) in sorted(counts.items(), key=lambda kv: -kv[1][0]):
    log("feuillage %-34s %7d inst  cull %5.0f m  ombre %d  (%s)" % (k, n, cull, sh, ",".join(sorted(cl))))
lands = unreal.EditorLevelLibrary.get_all_level_actors()
for act in lands:
    if act.get_class().get_name() in ("Landscape", "LandscapeStreamingProxy"):
        o, e = act.get_actor_bounds(False)
        log("terrain %s : %.0f x %.0f m, materiau %s" % (act.get_actor_label(), e.x / 50, e.y / 50, act.get_editor_property("landscape_material")))
        break
log("fin")
