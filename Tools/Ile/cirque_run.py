"""Repose le cirque de la cascade (eau, chute et embruns du Rain Forest Pack, ilot) sans refaire toute la carte :
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script=Tools/Ile/cirque_run.py -unattended -AllowCommandletRendering"""
import importlib
import os
import sys

import unreal

D = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, D)
import cirque_depart  # noqa: E402

importlib.reload(cirque_depart)
MAP = "/Game/Maps/L_Ile"
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[Cirque] " + m)


ell.load_level(MAP)
world = ell.get_editor_world()
log("anciens retires : %d" % cirque_depart.retirer())
cirque_depart.poser(D, world, log)
log("carte enregistree : %s" % ell.save_current_level())
