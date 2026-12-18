"""Pose (ou repose) les pierres, cailloux et roches de la zone de depart sans refaire toute la carte (quelques minutes) :
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script=Tools/Ile/pose_pierres_run.py -unattended -AllowCommandletRendering
Lit depart_instances.json (python -I Tools/Ile/gen_depart.py avant, si les points ont change), retire les anciens
(dossiers Depart/Pierres, Depart/Cailloux, Depart/Roches), pose les nouveaux, enregistre la carte."""
import json
import os
import sys

import unreal

D = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, D)
import pose_pierres  # noqa: E402

MAP = "/Game/Maps/L_Ile"
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[Pierres] " + m)


ell.load_level(MAP)
world = ell.get_editor_world()
inst = json.load(open(os.path.join(D, "depart_instances.json"), encoding="utf-8"))
log("anciens retires : %d" % pose_pierres.retirer(world))
n = pose_pierres.poser(world, inst, pose_pierres.places(D), log)
log("poses : pierres %d, cailloux %d, roches %d" % (n["pierre"], n["caillou"], n["roche"]))
ok = ell.save_current_level()
log("carte enregistree : %s" % ok)
