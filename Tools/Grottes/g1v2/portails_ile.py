# Raccorde L_Grotte_G1 a l'ile sans refaire toute la grotte : le passage du porche (G1) mene a L_Ile
# au lieu de L_Jungle, et un second passage (G1_Haut) part du bord de la terrasse de la sortie haute.
# Memes valeurs que g1v2_gen.py (qui les pose aussi quand on refait la grotte avec build_g1v2.py).
# Lancer en commandlet :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin>/portails_ile.py" -unattended -nullrhi
import unreal

MAP = "/Game/Maps/L_Grotte_G1"
TARGET = "/Game/Maps/L_Ile"
# nom du passage -> (etiquette, position en cm, cap) ; cap 90 = tourne vers le dehors (sud de la grotte)
PORTAILS = {
    "G1": ("G1_Passage_ile", (0.0, 2000.0, 135.0), 90.0),
    "G1_Haut": ("G1_Passage_ile_haut", (-5200.0, 860.0, 2755.0), 90.0),
}

ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[G1 ile] " + str(m))


unreal.EditorLoadingAndSavingUtils.load_map(MAP)
world = ell.get_editor_world()
cls = unreal.load_class(None, "/Script/Selva.SelvaCavePortal")
for a in ell.get_all_level_actors():
    if a.get_class().get_name() == "SelvaCavePortal":
        log("retire : %s (%s -> %s)" % (a.get_actor_label(), a.get_editor_property("portal_name"), a.get_editor_property("target_map")))
        ell.destroy_actor(a)
for name, (label, loc, yaw) in PORTAILS.items():
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = 0.0, yaw, 0.0
    act = ell.spawn_actor_from_class(cls, unreal.Vector(*loc), r)
    act.set_editor_property("target_map", TARGET)
    act.set_editor_property("portal_name", unreal.Name(name))
    act.set_actor_label(label)
    act.set_folder_path("G1/Regles")
    log("pose : %s (%s -> %s) en %s" % (label, name, TARGET, loc))
saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
