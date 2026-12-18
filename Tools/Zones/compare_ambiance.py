"""Releve de l'ambiance de deux cartes (lumieres, brume, post-traitement, terrain, cycle jour-nuit) pour comparer les
zones suivantes a la zone de depart. Lecture seule : aucune carte n'est enregistree.
  ue_script.ps1 compare_ambiance.py "/Game/Maps/L_Ile /Game/Scratch/L_IleDepart"
(/Game/Scratch/L_IleDepart = L_Ile de feat/zone-depart extrait par git show | git lfs smudge, jamais commite.)
"""
import sys

import unreal

ell = unreal.EditorLevelLibrary
CARTES = sys.argv[1:] or ["/Game/Maps/L_Ile"]

PROPS = {
    unreal.DirectionalLightComponent: ["intensity", "light_color", "use_temperature", "temperature", "indirect_lighting_intensity",
                                       "volumetric_scattering_intensity", "cast_shadows", "atmosphere_sun_light", "mobility"],
    unreal.SkyLightComponent: ["intensity", "light_color", "indirect_lighting_intensity", "volumetric_scattering_intensity",
                               "lower_hemisphere_is_black", "real_time_capture", "source_type", "cubemap"],
    unreal.ExponentialHeightFogComponent: ["fog_density", "fog_height_falloff", "start_distance", "fog_inscattering_luminance",
                                           "fog_max_opacity", "volumetric_fog", "volumetric_fog_albedo", "volumetric_fog_extinction_scale",
                                           "volumetric_fog_scattering_distribution", "volumetric_fog_distance",
                                           "directional_inscattering_luminance", "directional_inscattering_exponent",
                                           "directional_inscattering_start_distance"],
    unreal.SkyAtmosphereComponent: ["rayleigh_scattering_scale", "mie_scattering_scale", "multi_scattering_factor"],
    unreal.VolumetricCloudComponent: ["layer_bottom_altitude", "layer_height"],
}
PP_KEYS = ["auto_exposure_method", "auto_exposure_bias", "auto_exposure_min_brightness", "auto_exposure_max_brightness", "bloom_intensity",
           "color_contrast", "color_gain", "color_gamma", "color_saturation", "film_slope", "film_toe", "ambient_occlusion_intensity",
           "dynamic_global_illumination_method", "reflection_method", "vignette_intensity"]


def log(m):
    unreal.log("[Zones] " + str(m))


def val(o, p):
    try:
        v = o.get_editor_property(p)
    except Exception:
        return "?"
    if isinstance(v, unreal.LinearColor):
        return "(%.3f %.3f %.3f)" % (v.r, v.g, v.b)
    if isinstance(v, unreal.Color):
        return "(%d %d %d)" % (v.r, v.g, v.b)
    if isinstance(v, unreal.Vector4):
        return "(%.3f %.3f %.3f %.3f)" % (v.x, v.y, v.z, v.w)
    if isinstance(v, unreal.Object):
        return v.get_path_name()
    return str(v)


for carte in CARTES:
    unreal.EditorLoadingAndSavingUtils.load_map(carte)
    log("===== %s" % carte)
    for a in ell.get_all_level_actors():
        c = a.get_class().get_name()
        lab = a.get_actor_label()
        for cls, props in PROPS.items():
            comp = a.get_component_by_class(cls)
            if comp and (c != "Landscape"):
                log("%s | %s %s | %s" % (carte.split("/")[-1], c, lab, ", ".join("%s=%s" % (p, val(comp, p)) for p in props)))
                if cls == unreal.DirectionalLightComponent:
                    r = a.get_actor_rotation()
                    log("   rotation %.1f %.1f %.1f" % (r.pitch, r.yaw, r.roll))
        if c == "PostProcessVolume":
            s = a.get_editor_property("settings")
            on = []
            for k in PP_KEYS:
                try:
                    if s.get_editor_property("override_" + k):
                        on.append("%s=%s" % (k, val(s, k)))
                except Exception:
                    pass
            log("%s | PPV %s unbound=%s prio=%s | %s" % (carte.split("/")[-1], lab, a.get_editor_property("unbound"),
                                                        a.get_editor_property("priority"), ", ".join(on)))
        if c in ("Landscape", "LandscapeStreamingProxy"):
            log("%s | Landscape %s materiau=%s" % (carte.split("/")[-1], lab, val(a, "landscape_material")))
        if "DayNight" in c:
            props = ["sun_noon_pitch", "moon_full_intensity", "moonless_fraction", "night_sky_real_time_boost",
                     "night_exposure_min_ev", "night_exposure_max_ev", "night_sky_indirect_intensity", "night_fog_density_scale"]
            log("%s | %s %s | %s" % (carte.split("/")[-1], c, lab, ", ".join("%s=%s" % (p, val(a, p)) for p in props)))
        if "Water" in c or "Mer" in lab or "Ocean" in lab:
            log("%s | eau %s %s" % (carte.split("/")[-1], c, lab))
log("releve termine")
