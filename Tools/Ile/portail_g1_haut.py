# L_Ile : sortie haute de G1 (passage G1_Haut) sur le plateau au-dessus du porche.
# Dans la grotte, la terrasse de la sortie haute est 52 m sur le cote du porche (x = -52 dans g1v2_gen.py, soit +l
# dans le repere du porche de build_depart.py : a gauche quand on regarde la paroi). Sur l'ile, la falaise
# monte d'un coup du porche (31 m) au plateau (85 m) : pas de corniche, donc la sortie haute debouche sur le plateau,
# juste en retrait du bord. On y pose une bouche sombre entouree de blocs et le portail G1_Haut vers L_Grotte_G1.
# Idempotent : retire ce qu'il a deja pose (dossier Depart/Sortie_G1_Haut) avant de reposer.
# Il faut le portail du porche (Depart_G1_Portail, pose par build_depart.py, branche feat/zone-depart).
# Lancer en commandlet :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin>/portail_g1_haut.py" -unattended -nullrhi
# ou depuis l'editeur ouvert sur L_Ile (Fichier > Executer un script Python), sans recharger la carte.
import math
import random

import unreal

MAP = "/Game/Maps/L_Ile"
FOLDER = "Depart/Sortie_G1_Haut"
LATERAL_M = 52.0       # decalage lateral de la terrasse de G1 par rapport au porche (g1v2_gen.py : x = -52)
RETRAIT_M = 7.0        # la bouche est a 7 m en retrait du bord du plateau
ROCK = "/Game/Fab/Megascans/3D/Forest_European_Broadleaf_Rock_L_06_xlnkecr/Medium/SM_xlnkecr_tier_2/StaticMeshes/SM_xlnkecr_tier_2"

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary


def log(m):
    unreal.log("[G1_Haut] " + str(m))


def V(x, y, z):
    return unreal.Vector(x, y, z)


def rot(pitch, yaw, roll):
    r = unreal.Rotator()
    r.pitch, r.yaw, r.roll = pitch, yaw, roll
    return r


world = ell.get_editor_world()
if not world or "L_Ile" not in world.get_path_name():
    unreal.EditorLoadingAndSavingUtils.load_map(MAP)
    world = ell.get_editor_world()

porch = None
for a in ell.get_all_level_actors():
    if a.get_class().get_name() == "SelvaCavePortal":
        if str(a.get_editor_property("portal_name")) == "G1" and porch is None:
            porch = a
    if str(a.get_folder_path()) == FOLDER:
        ell.destroy_actor(a)
if porch is None:
    raise RuntimeError("pas de portail G1 dans L_Ile : lancer d'abord build_depart.py (feat/zone-depart)")

# repere du porche : le portail est tourne vers l'interieur de la falaise (cap = face + 180)
face = porch.get_actor_rotation().yaw - 180.0
fx, fy = math.cos(math.radians(face)), math.sin(math.radians(face))
lx, ly = -fy, fx
p0 = porch.get_actor_location()
pz = p0.z - 150.0
px, py = p0.x + fx * 150.0, p0.y + fy * 150.0


def ground(x, y):
    h = unreal.SystemLibrary.line_trace_single(world, V(x, y, 30000.0), V(x, y, -5000.0), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
                                               False, [], unreal.DrawDebugTrace.NONE, True)
    return h.to_tuple()[4].z if h else None


cx, cy = px + lx * LATERAL_M * 100.0, py + ly * LATERAL_M * 100.0
edge = None
for d in range(0, 4000, 50):   # de dehors vers l'interieur de la falaise, jusqu'au plateau
    z = ground(cx - fx * d, cy - fy * d)
    if z is not None and z > pz + 4000.0:
        edge = d
        break
if edge is None:
    raise RuntimeError("bord du plateau introuvable a %.0f m du porche" % LATERAL_M)
best = None
for extra in range(0, 1600, 100):   # en retrait du bord, le premier endroit assez plat (1 m d'ecart sur 3 m)
    d = edge + RETRAIT_M * 100.0 + extra
    hx, hy = cx - fx * d, cy - fy * d
    zs = [ground(hx + ox, hy + oy) for ox, oy in ((0, 0), (300, 0), (-300, 0), (0, 300), (0, -300))]
    if None in zs:
        continue
    if max(zs) - min(zs) < 100.0:
        best = (hx, hy, min(zs), max(zs))
        break
if best is None:
    d = edge + RETRAIT_M * 100.0
    hx, hy = cx - fx * d, cy - fy * d
    z = ground(hx, hy)
    best = (hx, hy, z, z)
    log("pas d'endroit plat : bouche posee quand meme a %.0f m du bord" % RETRAIT_M)
hx, hy, zlo, zhi = best
log("plateau : bord a %.1f m de la falaise, bouche en (%.0f, %.0f, %.0f), %.0f cm de pente" % (edge / 100.0, hx / 100, hy / 100, zlo / 100, zhi - zlo))

# bouche : bloc noir enfonce (le dessus 3 cm sous le sol le plus bas), tourne comme la falaise
dark = eal.load_asset("/Game/Blockout/MI_Bloc_Noir")
cube = eal.load_asset("/Engine/BasicShapes/Cube")
W, L = 3.2, 2.4
mouth = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(hx, hy, zlo - 3.0 - 150.0), rot(0, face, 0))
mouth.static_mesh_component.set_static_mesh(cube)
if dark:
    mouth.static_mesh_component.set_material(0, dark)
mouth.static_mesh_component.set_collision_profile_name("NoCollision")
mouth.set_actor_scale3d(V(L, W, 3.0))
mouth.set_actor_label("Depart_G1_Haut_Bouche")
mouth.set_folder_path(FOLDER)

# blocs autour, a moitie enterres, sauf du cote ou l'on arrive (vers l'interieur du plateau)
rock = eal.load_asset(ROCK)
rng = random.Random(42)
n_rocks = 0
if rock:
    bb = rock.get_bounding_box()
    ext = bb.max - bb.min
    for ang in (0, 50, 100, 150, 210, 260, 310):
        if 160 < ang < 200:
            continue
        a = math.radians(face + ang)
        r = 230.0 + rng.uniform(-20, 40)
        bx, by = hx + math.cos(a) * r, hy + math.sin(a) * r
        size = rng.uniform(1.4, 2.4)
        s = size * 100.0 / max(ext.x, ext.y, ext.z)
        z = ground(bx, by) or zlo
        t = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(bx, by, z - bb.min.z * s - size * 35.0), rot(rng.uniform(-10, 10), rng.uniform(0, 360), rng.uniform(-10, 10)))
        t.static_mesh_component.set_static_mesh(rock)
        t.set_actor_scale3d(V(s, s, s))
        t.set_actor_label("Depart_G1_Haut_Bloc_%d" % n_rocks)
        t.set_folder_path(FOLDER)
        n_rocks += 1
log("blocs : %d" % n_rocks)

# portail : tourne vers le bord (cap = face) ; on arrive de la grotte cote plateau, dos a la bouche
portal = ell.spawn_actor_from_class(unreal.SelvaCavePortal, V(hx, hy, zlo + 130.0), rot(0, face, 0))
portal.set_editor_property("target_map", "/Game/Maps/L_Grotte_G1")
portal.set_editor_property("portal_name", unreal.Name("G1_Haut"))
portal.set_actor_label("Depart_G1_Haut_Portail")
portal.set_folder_path(FOLDER)
log("portail G1_Haut pose")
saved = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
log("carte enregistree : %s" % saved)
