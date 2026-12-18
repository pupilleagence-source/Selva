# Ambiance de jour de /Game/Maps/L_Ile d'apres la carte de demonstration « Showcase » du Rain Forest Pack (Kaizen
# Digital Interactive) : soleil un peu froid, ciel teinte vert, rebond de lumiere plus fort sous les arbres, brume
# volumique verdatre qui donne les rayons, brume au loin seulement, etalonnage moins rouge et plus contraste.
# Le cycle jour-nuit (ASelvaDayNightCycle) lit ces valeurs comme reference de midi au lancement et pilote seul la nuit
# (lune, ciel x0,06, brume de nuit, exposition -4..2 EV) : rien de la nuit n'est touche ici.
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=<chemin>/Tools/Ile/ambiance_ile.py -unattended -AllowCommandletRendering
import unreal

MAP = "/Game/Maps/L_Ile"
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[Ambiance] " + str(m))


def setp(o, p, v):
    try:
        o.set_editor_property(p, v)
        return True
    except Exception as e:
        log("propriete %s ignoree (%s)" % (p, e))
        return False


unreal.EditorLoadingAndSavingUtils.load_map(MAP)
for a in ell.get_all_level_actors():
    c = a.get_class().get_name()
    if c == "DirectionalLight":
        lc = a.get_component_by_class(unreal.DirectionalLightComponent)
        # valeurs des cartes de demo (Showcase 6,28 lux, Procedural 3,14) : rebond x3 comme elles, pas de temperature de couleur
        setp(lc, "intensity", 6.3)
        setp(lc, "use_temperature", False)
        setp(lc, "temperature", 6500.0)  # le cycle jour-nuit rallume la temperature au lancement : blanc comme les demos
        setp(lc, "light_color", unreal.Color(r=240, g=254, b=255, a=255))
        setp(lc, "indirect_lighting_intensity", 3.0)
        setp(lc, "volumetric_scattering_intensity", 4.0)
        log("soleil : 6,3 lux, (240, 254, 255), rebond x3, diffusion volumique 4")
    elif c == "SkyLight":
        sc = a.get_component_by_class(unreal.SkyLightComponent)
        setp(sc, "light_color", unreal.Color(r=241, g=255, b=224, a=255))
        setp(sc, "intensity", 1.0)
        setp(sc, "indirect_lighting_intensity", 3.0)   # x3 comme la demo : c est ce rebond qui eclaire le sous-bois (la nuit : ciel x0,06, donc peu d effet)
        setp(sc, "volumetric_scattering_intensity", 1.0)
        setp(sc, "lower_hemisphere_is_black", True)
        log("ciel : 1, teinte (241, 255, 224), rebond x3, hemisphere bas noir")
    elif c == "ExponentialHeightFog":
        fc = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
        # demo : densite 0,008 a 0,015, chute 0,07 a 0,2, pas de teinte propre (la couleur vient du ciel), extinction volumique x1
        setp(fc, "fog_density", 0.010)
        setp(fc, "fog_height_falloff", 0.12)
        setp(fc, "start_distance", 4000.0)
        setp(fc, "fog_inscattering_luminance", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
        setp(fc, "fog_max_opacity", 1.0)
        setp(fc, "volumetric_fog_extinction_scale", 1.0)
        setp(fc, "directional_inscattering_luminance", unreal.LinearColor(0.0435, 0.0404, 0.0358, 1.0))
        setp(fc, "directional_inscattering_exponent", 4.0)
        setp(fc, "directional_inscattering_start_distance", 10000.0)
        if not setp(fc, "volumetric_fog", True):
            setp(fc, "enable_volumetric_fog", True)
        setp(fc, "volumetric_fog_albedo", unreal.Color(r=210, g=240, b=233, a=255))
        setp(fc, "volumetric_fog_scattering_distribution", 0.7)
        setp(fc, "volumetric_fog_distance", 6000.0)
        log("brume : 0,010, chute 0,12, depart a 40 m, couleur du ciel, lueur du soleil, brume volumique sur 60 m")
    elif c == "PostProcessVolume":
        s = a.get_editor_property("settings")
        # etalonnage de la demo procedurale : -0,5 EV, contraste 1,2, saturation (0,8 ; 0,85 ; 1), gamma 0,985, film 0,8 / 0,5, AO 0,5
        for k, v in (("auto_exposure_bias", -0.5), ("auto_exposure_min_brightness", -10.0), ("auto_exposure_max_brightness", 20.0),
                     ("bloom_intensity", 0.0),
                     ("color_contrast", unreal.Vector4(1.2, 1.2, 1.2, 1.0)),
                     ("color_gain", unreal.Vector4(0.9, 0.9, 0.9, 1.0)),  # demos : 0,87 (Showcase) et 0,95 (Procedural) ; a 1,0 le sol au soleil blanchissait (butte derriere le pont, 8 dec.)
                     ("color_gamma", unreal.Vector4(0.985, 0.985, 0.985, 1.0)),
                     ("color_saturation", unreal.Vector4(0.8, 0.85, 1.0, 1.0)),
                     ("film_slope", 0.8), ("film_toe", 0.5), ("ambient_occlusion_intensity", 0.5)):
            setp(s, "override_" + k, True)
            setp(s, k, v)
        a.set_editor_property("settings", s)
        log("etalonnage : exposition -0,5 (-10..20 EV, libre comme la demo ; la nuit garde ses bornes par le cycle), bloom 0, contraste 1,2, saturation (0,8 ; 0,85 ; 1), gain 0,9, gamma 0,985, film 0,8/0,5, AO 0,5")
unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
log("carte enregistree")
