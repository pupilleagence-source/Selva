"""Enfonce les arbres a racines dans la terre selon la pente du sol (Hugo, 8 dec. : « certains arbres ne sont pas completement
au sol, les racines doivent etre dans la terre »). Sur un sol en pente, les contreforts et racines du cote aval flottent :
on descend chaque arbre de rayon_racines x tan(pente) + marge (au plus MAX_SINK). Pente lue dans depart_slope.bin (gen_pfs_grid.py).
A lancer en commandlet APRES pfs_depart.py (les instances du pack) ; traite aussi les geants (Depart_Geants) et les arbres a abattre.
  UnrealEditor-Cmd Selva.uproject -run=pythonscript -script=Tools/Ile/enfonce_arbres.py -unattended -AllowCommandletRendering"""
import json
import math
import os

import unreal

D = os.path.dirname(os.path.abspath(__file__))
G = json.load(open(os.path.join(D, "depart_pfs_grid.json"), encoding="utf-8"))
NX, NY, X0, Y0, CELL = G["nx"], G["ny"], G["ox_cm"], G["oy_cm"], G["cell_cm"]
SLOPE = open(os.path.join(D, "depart_slope.bin"), "rb").read()
assert len(SLOPE) == NX * NY
ell = unreal.EditorLevelLibrary
ST = unreal.SelvaEditorTools
MAP = "/Game/Maps/L_Ile"
MARGIN, MAX_SINK = 20.0, 220.0
# rayon des racines (cm) par mot du nom du maillage : contreforts larges des fromagers et grands arbres de foret, rien pour le reste
RADIUS = [("ceiba", 450.0), ("rainforesttree", 260.0), ("foresttreecanopy", 220.0), ("mahogany", 220.0), ("rosewood", 220.0),
          ("ebony", 180.0), ("mangifera", 200.0), ("nephelium", 180.0), ("foresttree_m", 150.0), ("forestsmalltree", 90.0),
          ("coconut", 60.0), ("palm", 60.0)]


def log(m):
    unreal.log("[Racines] " + m)


def slope_at(x, y):
    i, j = int((x - X0) / CELL), int((y - Y0) / CELL)
    return SLOPE[j * NX + i] if 0 <= i < NX and 0 <= j < NY else 0


def radius_for(name):
    n = name.lower()
    for k, r in RADIUS:
        if k in n:
            return r
    return 0.0


def sink_for(x, y, r):
    return min(MAX_SINK, r * math.tan(math.radians(slope_at(x, y))) + MARGIN)


ell.load_level(MAP)
world = ell.get_editor_world()

# --- instances du pack (feuillage) : en C++, par les donnees de feuillage (PreMove / PostMove), pour rester coherent a l'enregistrement
rad = unreal.Map(str, float)
for k, r in RADIUS:
    rad[k] = r
n_fol = ST.sink_foliage_by_slope(world, os.path.join(D, "depart_slope.bin"), NX, NY, X0, Y0, CELL, rad, MARGIN, MAX_SINK)
log("feuillage du pack : %d arbres enfonces" % n_fol)

# --- geants (HISM Depart_Geants) et arbres a abattre (ASelvaTree)
views = []
n_g = n_t = 0
for a in ell.get_all_level_actors():
    label = a.get_actor_label()
    if label == "Depart_Geants":
        for comp in a.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
            r = radius_for(comp.static_mesh.get_name()) if comp.static_mesh else 0.0
            if r <= 0:
                continue
            for i in range(comp.get_instance_count()):
                t = comp.get_instance_transform(i, True)
                loc = t.translation
                dz = sink_for(loc.x, loc.y, r)
                t.translation = unreal.Vector(loc.x, loc.y, loc.z - dz)
                comp.update_instance_transform(i, t, True, False, True)
                n_g += 1
                views.append(("geant", loc.x, loc.y, loc.z - dz, slope_at(loc.x, loc.y), dz))
            # (update_instance_transform avec mark_render_state_dirty=True suffit : mark_render_state_dirty n'est pas expose en Python)
    elif isinstance(a, unreal.SelvaTree):
        m = a.get_editor_property("model_mesh")
        r = radius_for(m.get_name()) if m else 120.0
        loc = a.get_actor_location()
        dz = sink_for(loc.x, loc.y, r)
        a.set_actor_location(unreal.Vector(loc.x, loc.y, loc.z - dz), False, False)
        n_t += 1
log("geants : %d, arbres a abattre : %d (marge %.0f cm, au plus %.0f cm)" % (n_g, n_t, MARGIN, MAX_SINK))

# --- quelques pieds d'arbres du pack en pente pour les captures (les plus penches)
samples = ST.sample_sloped_foliage(world, os.path.join(D, "depart_slope.bin"), NX, NY, X0, Y0, CELL, rad, 6)
for s in samples:
    views.append(("pack", s.x, s.y, s.z, slope_at(s.x, s.y), 0.0))
json.dump([{"kind": k, "x": x, "y": y, "z": z, "slope": sl, "sink": dz} for k, x, y, z, sl, dz in views],
          open(os.path.join(D, "depart_racines_vues.json"), "w"), indent=1)
ok = ell.save_current_level()
log("carte enregistree : %s" % ok)
