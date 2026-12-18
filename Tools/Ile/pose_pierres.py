"""Pierres ramassables de la zone de depart, posees d'apres depart_instances.json (gen_depart.py) :
  - « pierre »  : ASelvaItemPickup Stone (20 cm, au sac)                  dossier Depart/Pierres
  - « caillou » : ASelvaItemPickup Pebble, 1 a 3 par tas (8 cm, au sac)   dossier Depart/Cailloux
  - « roche »   : ASelvaRock (25 a 60 cm, portee a deux mains, comme les buches)   dossier Depart/Roches
Importe par build_depart.py (construction complete de la zone) et par pose_pierres_run.py (pierres seules, quelques minutes).
Cailloux et roches demandent le code de feat/pierres (classe SelvaRock, objet Pebble, fusionne dans main le 8 dec.) : tant que
main n'est pas ramene dans la branche, seules les pierres sont posees, et le journal le dit.
Noms fixes par le chantier pierres : Pebble = caillou, Stone = pierre, SelvaRock = roche ; au-dela de 60 cm c'est un rocher de decor."""
import json
import math
import os

import unreal

FAMILLES = ("pierre", "caillou", "roche")
DOSSIERS = {"pierre": "Depart/Pierres", "caillou": "Depart/Cailloux", "roche": "Depart/Roches"}
# deux rochers moussus du pack pour les roches : le gros deux fois sur trois, la pierre une fois sur trois
ROCHES = ("/Game/RainforestPack/Meshes/Rocks/SM_Rock01_Moss", "/Game/RainforestPack/Meshes/Rocks/SM_Rock01_Moss",
          "/Game/RainforestPack/Meshes/Rocks/SM_Stone01_Moss")
SOL = 5.0  # cm au-dessus du sol pour un ramassable, comme ASelvaItemPickup::SpawnPickup
TAS = (1, 2, 1, 3, 1, 2)  # cailloux par tas, en boucle


def places(d):
    """Places degagees (x cm, y cm, rayon cm) de la zone : les memes que CLEAR dans build_depart.py."""
    eau = json.load(open(os.path.join(d, "depart_eau.json"), encoding="utf-8"))
    rep = json.load(open(os.path.join(d, "ile_meta.json"), encoding="utf-8"))["reperes"]
    return [(eau["porche"]["x_cm"], eau["porche"]["y_cm"], 1500.0), (rep["barque"][0] * 100, rep["barque"][1] * 100, 1000.0),
            (eau["cascade_pied_cm"][0], eau["cascade_pied_cm"][1], 1800.0), (rep["terrasse"][0] * 100, rep["terrasse"][1] * 100, 1000.0),
            (rep["pirogue"][0] * 100, rep["pirogue"][1] * 100, 600.0), (rep["bassin"][0] * 100, rep["bassin"][1] * 100, 3300.0)]


def _dans_une_place(row, clear, k):
    return any(math.hypot(row[0] - cx, row[1] - cy) < rr * k for cx, cy, rr in clear)


def retirer(world):
    """Retire les pierres, cailloux et roches deja poses (par dossier). Renvoie le nombre."""
    ell = unreal.EditorLevelLibrary
    n = 0
    for a in ell.get_all_level_actors():
        if str(a.get_folder_path()) in DOSSIERS.values():
            ell.destroy_actor(a)
            n += 1
    return n


def sol(world, x, y, z_guess):
    """Hauteur du terrain (cm) sous (x, y) : trace vers le bas, seuls le Landscape et ses morceaux comptent (le feuillage est traverse).
    9 dec. : Hugo voyait les pierres flotter ; la hauteur des points (grille de 2 m de gen_relief) peut s'ecarter du terrain."""
    hits = unreal.SystemLibrary.line_trace_multi_for_objects(
        world, unreal.Vector(x, y, z_guess + 3000.0), unreal.Vector(x, y, z_guess - 3000.0),
        [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1], False, [], unreal.DrawDebugTrace.NONE, True)
    for h in hits or []:
        t = h.to_tuple()
        actor = None
        for v in t:
            if isinstance(v, unreal.Actor):
                actor = v
                break
        if actor and isinstance(actor, (unreal.Landscape, unreal.LandscapeStreamingProxy, unreal.LandscapeProxy)):
            for v in t:
                if isinstance(v, unreal.Vector) and abs(v.x - x) < 1.0 and abs(v.y - y) < 1.0:
                    return v.z
    return None


ECARTS = []


def _ramassable(ell, row, item_id, count, label, dossier, world=None, mesh=None, fit=0.0):
    """Ramassable pose sur le terrain : le bas du maillage (pivot quelconque) enfonce de 25 % de sa hauteur (9 dec. : plus de pierre qui flotte)."""
    z = row[2] + SOL
    if world is not None and mesh is not None and fit > 0:
        g = sol(world, row[0], row[1], row[2])
        if g is not None:
            ECARTS.append(g - row[2])
            b = mesh.get_bounding_box()
            size = max(b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z, 1.0)
            k = fit / size
            z = g - b.min.z * k - 0.25 * (b.max.z - b.min.z) * k
    a = ell.spawn_actor_from_class(unreal.SelvaItemPickup, unreal.Vector(row[0], row[1], z), unreal.Rotator(0.0, 0.0, row[3]))
    if not a:
        return False
    a.set_editor_property("item_id", item_id)
    a.set_editor_property("count", count)
    a.set_actor_label(label)
    a.set_folder_path(dossier)
    return True


def poser(world, inst, clear, log):
    """Pose les trois familles de inst (lignes x cm, y cm, z sol cm, lacet, taille). Renvoie {famille: nombre}."""
    ell = unreal.EditorLevelLibrary
    eal = unreal.EditorAssetLibrary
    n = {"pierre": 0, "caillou": 0, "roche": 0}
    pierre_m = eal.load_asset("/Game/RainforestPack/Meshes/Rocks/SM_Stone01_Moss")   # maillage de Stone et Pebble (SelvaItemDefinition)
    if pierre_m:
        b = pierre_m.get_bounding_box()
        log("maillage des pierres : bas a %.1f cm, haut a %.1f cm du pivot" % (b.min.z, b.max.z))
    for row in inst.get("pierre", []):
        if _dans_une_place(row, clear, 0.6):
            continue
        if _ramassable(ell, row, "Stone", 2 if n["pierre"] % 4 == 0 else 1, "Depart_Pierre_%03d" % n["pierre"], DOSSIERS["pierre"], world, pierre_m, 20.0):
            n["pierre"] += 1
    if not hasattr(unreal, "SelvaRock"):
        log("cailloux et roches : classe SelvaRock absente (main / feat/pierres pas encore fusionne dans la branche) : pierres seules")
        return n
    for row in inst.get("caillou", []):
        if _dans_une_place(row, clear, 0.6):
            continue
        if _ramassable(ell, row, "Pebble", TAS[n["caillou"] % len(TAS)], "Depart_Caillou_%04d" % n["caillou"], DOSSIERS["caillou"], world, pierre_m, 8.0):
            n["caillou"] += 1
    meshes = []
    for p in ROCHES:
        m = eal.load_asset(p)
        if m:
            meshes.append((m, m.get_bounds().box_extent))
    if not meshes:
        log("roches : rochers du pack introuvables, forme provisoire (sphere grise) et taille par defaut")
    for k, row in enumerate(inst.get("roche", [])):
        if _dans_une_place(row, clear, 0.45):   # au camp, quelques roches a portee pour le foyer et le muret
            continue
        if meshes:
            m, ext = meshes[k % len(meshes)]
            s = row[4] / max(2.0 * max(ext.x, ext.y, ext.z), 1.0)   # row[4] : plus grande dimension visee, en cm
            g = sol(world, row[0], row[1], row[2])
            z = (g if g is not None else row[2]) + ext.z * s * 0.6   # origine = centre de la roche ; 9 dec. : 20 % de la hauteur dans la terre
        else:
            s, z = 1.0, row[2] + 14.0 * 0.85
        a = ell.spawn_actor_from_class(unreal.SelvaRock, unreal.Vector(row[0], row[1], z), unreal.Rotator(0.0, 0.0, row[3]))
        if not a:
            continue
        a.set_actor_scale3d(unreal.Vector(s, s, s))
        if meshes:
            a.set_editor_property("rock_mesh", m)   # PostEditChangeProperty rejoue OnConstruction : maillage centre, boite ajustee
        a.set_actor_label("Depart_Roche_%03d" % n["roche"])
        a.set_folder_path(DOSSIERS["roche"])
        n["roche"] += 1
    if ECARTS:
        e = sorted(ECARTS)
        log("terrain - hauteur des points : min %.1f, mediane %.1f, max %.1f cm (%d traces)" % (e[0], e[len(e) // 2], e[-1], len(e)))
    else:
        log("traces du terrain : AUCUNE reussie (hauteur des points gardee)")
    return n
