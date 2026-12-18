# Selva - importe les sons de nage decoupes (decoupe_nage.py) dans /Game/Audio/Nage.
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="Tools/Nage/import_nage.py"
# Le jeu les charge par leur nom (USelvaSwimComponent : S_Nage_<Sorte>_<NN>) ; un son absent reste muet.
import glob
import os

import unreal

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "SourceAudio", "Nage", "Decoupe")
BASE = "/Game/Audio/Nage"


def log(msg):
    unreal.log("[Nage] " + msg)


files = sorted(glob.glob(os.path.join(SRC, "S_Nage_*.wav")))
tasks = []
for path in files:
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", path)
    t.set_editor_property("destination_path", BASE)
    t.set_editor_property("destination_name", os.path.splitext(os.path.basename(path))[0])
    t.set_editor_property("replace_existing", True)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", False)
    tasks.append(t)
log("import de %d sons" % len(tasks))
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

eal = unreal.EditorAssetLibrary
count = 0
for path in files:
    name = os.path.splitext(os.path.basename(path))[0]
    asset = eal.load_asset(BASE + "/" + name)
    if asset is None:
        log("absent apres import : " + name)
        continue
    asset.set_editor_property("looping", name.startswith("S_Nage_SousEau"))
    count += 1
eal.save_directory(BASE, only_if_is_dirty=False, recursive=True)
log("%d son(s) importe(s) et enregistre(s)" % count)
