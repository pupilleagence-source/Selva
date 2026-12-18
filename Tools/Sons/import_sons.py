# Selva - importe les sons dans le projet SANS ouvrir l'editeur (commandlet pythonscript) :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin>/Tools/Sons/import_sons.py" -unattended -nosplash -nullrhi
# Lit Tools/Sons/manifest.json (ecrit par gen_sons.py) et SourceAudio/Sons/*.wav, puis cree ou met a jour :
#   /Game/Audio/Classes   SC_Master (+ SC_SFX, SC_Ambiance, SC_Musique, SC_Voix, SC_UI), SM_SelvaVolumes
#   /Game/Audio/Attenuations  ATT_*   (distances par type de son, filtre passe-bas avec la distance, occlusion legere)
#   /Game/Audio/Concurrency   SCON_*  (limite de voix : pas, impacts, animaux, mutants, tirs, voix)
#   /Game/Audio/Sons/<Groupe>/S_*     (SoundWave, avec classe, attenuation, limite de voix, boucle)
#   /Game/Audio/DT_SelvaSons          (registre cle -> sons, lignes FSelvaSoundRow)
#   /Game/Audio/Surfaces/PM_*         (Physical Materials des pas : SurfaceType1..7 de DefaultEngine.ini)
import json
import os

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
MAN = os.path.join(ROOT, "Tools", "Sons", "manifest.json")
SRC = os.path.join(ROOT, "SourceAudio", "Sons")
BASE = "/Game/Audio"

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log("[Sons] " + str(m))


def setp(obj, name, value):
    try:
        obj.set_editor_property(name, value)
        return True
    except Exception as ex:  # propriete absente dans cette version : on continue
        log("propriete %s ignoree sur %s : %s" % (name, obj.get_name() if hasattr(obj, "get_name") else type(obj).__name__, ex))
        return False


def get_or_create(name, folder, cls, factory_name):
    path = folder + "/" + name
    if eal.does_asset_exist(path):
        return eal.load_asset(path)
    factory = getattr(unreal, factory_name)()
    asset = tools.create_asset(name, folder, cls, factory)
    if asset is None:
        raise RuntimeError("creation impossible : " + path)
    return asset


# --- classes de son et mix de volumes
CLS = BASE + "/Classes"
master = get_or_create("SC_Master", CLS, unreal.SoundClass, "SoundClassFactory")
classes = {}
for n in ["SFX", "Ambiance", "Musique", "Voix", "UI"]:
    c = get_or_create("SC_" + n, CLS, unreal.SoundClass, "SoundClassFactory")
    setp(c, "parent_class", master)
    classes[n] = c
setp(master, "child_classes", list(classes.values()))
mix = get_or_create("SM_SelvaVolumes", CLS, unreal.SoundMix, "SoundMixFactory")
log("classes et mix prets")

# --- attenuations : (rayon interieur cm, distance de chute cm, occlusion)
ATT = {
    "Pas": (150, 2200, False),
    "Petit": (200, 1500, False),
    "Moyen": (300, 3500, True),
    "Loin": (600, 9000, True),
    "TresLoin": (1500, 30000, False),
    "Tir": (500, 6000, False),
    "TirLoin": (3000, 45000, False),
    "Riviere": (500, 4500, False),
    "Cascade": (2500, 16000, False),
}
atts = {}
for name, (inner, falloff, occl) in ATT.items():
    a = get_or_create("ATT_" + name, BASE + "/Attenuations", unreal.SoundAttenuation, "SoundAttenuationFactory")
    s = a.get_editor_property("attenuation")
    setp(s, "attenuate", True)
    setp(s, "spatialize", True)
    setp(s, "attenuation_shape", unreal.AttenuationShape.SPHERE)
    setp(s, "attenuation_shape_extents", unreal.Vector(inner, 0, 0))
    setp(s, "falloff_distance", float(falloff))
    setp(s, "distance_algorithm", unreal.AttenuationDistanceModel.NATURAL_SOUND if name in ("Tir", "TirLoin", "Loin", "TresLoin", "Cascade") else unreal.AttenuationDistanceModel.LINEAR)
    # Passe-bas avec la distance : le lointain s'assourdit (la jungle filtre les aigus).
    setp(s, "attenuate_with_lpf", True)
    setp(s, "lpf_radius_min", float(inner))
    setp(s, "lpf_radius_max", float(inner + falloff))
    setp(s, "lpf_frequency_at_min", 20000.0)
    setp(s, "lpf_frequency_at_max", 2500.0)
    # Occlusion simple (un trace par son, peu couteux) : derriere un mur ou un rocher, plus sourd.
    setp(s, "enable_occlusion", bool(occl))
    if occl:
        setp(s, "occlusion_trace_channel", unreal.CollisionChannel.ECC_VISIBILITY)
        setp(s, "occlusion_low_pass_filter_frequency", 1800.0)
        setp(s, "occlusion_volume_attenuation", 0.6)
        setp(s, "occlusion_interpolation_time", 0.3)
    a.set_editor_property("attenuation", s)
    atts[name] = a
log("%d attenuations" % len(atts))

# --- limites de voix (PC leger : peu de voix simultanees)
CON = {"Pas": 8, "Impact": 10, "Animal": 6, "Mutant": 6, "Tir": 8, "Voix": 4}
cons = {}
for name, maxc in CON.items():
    c = get_or_create("SCON_" + name, BASE + "/Concurrency", unreal.SoundConcurrency, "SoundConcurrencyFactory")
    s = c.get_editor_property("concurrency")
    setp(s, "max_count", maxc)
    setp(s, "limit_to_owner", False)
    setp(s, "resolution_rule", unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST)
    c.set_editor_property("concurrency", s)
    cons[name] = c
log("%d limites de voix" % len(cons))

# --- reverberation des grottes (activee par le jeu sous terre)
rev = get_or_create("RE_Grotte", BASE, unreal.ReverbEffect, "ReverbEffectFactory")
for prop, val in [("density", 0.9), ("diffusion", 0.7), ("gain", 0.5), ("gain_hf", 0.4), ("decay_time", 2.8),
                  ("decay_hf_ratio", 0.6), ("reflections_gain", 0.5), ("reflections_delay", 0.02),
                  ("late_gain", 1.4), ("late_delay", 0.03), ("air_absorption_gain_hf", 0.99)]:
    setp(rev, prop, val)
log("reverberation RE_Grotte")

# --- import des .wav
manifest = json.load(open(MAN, encoding="utf-8"))
tasks = []
for entry in manifest:
    for rel in entry["files"]:
        group, fname = rel.split("/")
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", os.path.join(SRC, group, fname))
        t.set_editor_property("destination_path", BASE + "/Sons/" + group)
        t.set_editor_property("destination_name", os.path.splitext(fname)[0])
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("automated", True)
        t.set_editor_property("save", False)
        tasks.append(t)
log("import de %d fichiers..." % len(tasks))
tools.import_asset_tasks(tasks)

# --- sons qui ne sont plus au manifeste (remplaces par un enregistrement avec moins de variantes) : supprimes
wanted = set()
for entry in manifest:
    for rel in entry["files"]:
        group, fname = rel.split("/")
        wanted.add(BASE + "/Sons/" + group + "/" + os.path.splitext(fname)[0])
removed = 0
for path in eal.list_assets(BASE + "/Sons", recursive=True, include_folder=False):
    pkg = path.split(".")[0]
    if pkg not in wanted:
        eal.delete_asset(pkg)
        removed += 1
log("%d son(s) orphelin(s) supprime(s)" % removed)

# --- reglages de chaque son et registre
rows = []
missing = 0
for entry in manifest:
    paths = []
    for rel in entry["files"]:
        group, fname = rel.split("/")
        name = os.path.splitext(fname)[0]
        path = BASE + "/Sons/" + group + "/" + name
        w = eal.load_asset(path)
        if w is None:
            missing += 1
            log("absent apres import : " + path)
            continue
        setp(w, "sound_class_object", classes.get(entry["soundClass"], classes["SFX"]))
        setp(w, "looping", bool(entry["loop"]))
        att = atts.get(entry["attenuation"]) if entry["attenuation"] else None
        setp(w, "attenuation_settings", att)
        con = cons.get(entry["concurrency"]) if entry["concurrency"] else None
        setp(w, "concurrency_set", [con] if con else [])
        paths.append(path + "." + name)
    rows.append({
        "Name": entry["key"],
        "Sounds": paths,
        "Volume": entry["volume"],
        "PitchMin": entry["pitchMin"],
        "PitchMax": entry["pitchMax"],
        "bLoop": bool(entry["loop"]),
        "Category": entry["soundClass"],
        "bProvisoire": bool(entry.get("provisoire", False)),
    })

dt_path = BASE + "/DT_SelvaSons"
if eal.does_asset_exist(dt_path):
    dt = eal.load_asset(dt_path)
else:
    f = unreal.DataTableFactory()
    f.set_editor_property("struct", unreal.SelvaSoundRow.static_struct())
    dt = tools.create_asset("DT_SelvaSons", BASE, unreal.DataTable, f)
ok = unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(dt, json.dumps(rows))
log("registre : %d lignes, remplissage %s, %d son(s) absent(s)" % (len(rows), "OK" if ok else "ECHEC", missing))

# --- matieres physiques des pas (a poser sur les materiaux du sol : SurfaceType1..7)
SURF = [("Terre", 1), ("Herbe", 2), ("Boue", 3), ("Eau", 4), ("Roche", 5), ("Bois", 6), ("Sable", 7)]
for name, idx in SURF:
    pm = get_or_create("PM_" + name, BASE + "/Surfaces", unreal.PhysicalMaterial, "PhysicalMaterialFactoryNew")
    # l'enum EPhysicalSurface n'expose que Default a Python : reglage par la fonction C++ USelvaAudioLibrary
    ok = unreal.SelvaAudioLibrary.set_physical_material_surface(pm, idx)
    log("PM_%s -> SurfaceType%d : %s" % (name, idx, "OK" if ok else "ECHEC"))

eal.save_directory(BASE, only_if_is_dirty=False, recursive=True)
log("termine")
