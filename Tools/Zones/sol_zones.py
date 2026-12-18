"""Sol de l'ile pour les zones suivantes : M_IleSol_Zones = le sol de la zone de depart (M_IleSol) sans le sable de plage
dans les zones suivantes.

Le materiau est construit par la fonction de la zone de depart elle-meme, build_ground_material de
Tools/Ile/build_depart.py (identique a feat/zone-depart) : memes textures du Rain Forest Pack, memes teintes, meme roche
des pentes, meme herbe du terrain (GrassTool). Deux retouches seulement, faites sur l'arbre de syntaxe et non par copie :
  - le nom de l'asset (M_IleSol_Zones, pour ne pas ecraser celui de la zone de depart) ;
  - l'altitude lue par le materiau est remontee de 20 m la ou le masque des zones vaut 1 (zones_sol_masque.png, ecrit
    par masque_sol_zones.py), seulement au-dessus de 0,15 m : la varzea (0 m) et le bas de la mission (4 m) gardent la
    terre et la litiere au lieu du sable ; sous l'eau, le fond reste mouille et sans herbe. Hors des zones et dans
    l'emprise de la zone de depart, le masque vaut 0 : le sol y est exactement M_IleSol.
  ue_script.ps1 sol_zones.py   (apres python -I Tools/Zones/masque_sol_zones.py)
"""
import ast
import json
import math
import os
import random

import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
D = os.path.join(PROJ, "Tools", "Zones")
SRC = os.path.join(PROJ, "Tools", "Ile", "build_depart.py")
MAT_Z = "/Game/Ile/M_IleSol_Zones"
TEX_Z = "/Game/Ile/T_ZonesSolMasque"
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
META = json.load(open(os.path.join(PROJ, "Tools", "Ile", "ile_meta.json"), encoding="utf-8"))
# emprise des masques de la zone de depart (depart_points.json, genere et non suivi par git) : celle de T_DepartMasques
EMPRISE_DEPART_CM = [133600.0, 11800.0, 300800.0, 174400.0]


def log(m):
    unreal.log("[Zones] " + str(m))


def importer_masque():
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(D, "zones_sol_masque.png"))
    task.set_editor_property("destination_path", "/Game/Ile")
    task.set_editor_property("destination_name", "T_ZonesSolMasque")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    tools.import_asset_tasks([task])
    t = eal.load_asset(TEX_Z)
    t.set_editor_property("srgb", False)
    t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    eal.save_asset(TEX_Z)
    return t


MASQUE = importer_masque()


def _zones_zm(m, zm, xy):
    """zm' = zm + 20 * masque * saturate((zm - 0,15) * 20) : nœuds ajoutes au materiau en cours de construction."""
    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e
    x0, y0 = META["position_cm"][0], META["position_cm"][1]
    org = node(unreal.MaterialExpressionConstant2Vector, -3300, 2600, r=-x0, g=-y0)
    ext = node(unreal.MaterialExpressionConstant2Vector, -3300, 2700, r=META["taille_m"][0] * 100.0, g=META["taille_m"][1] * 100.0)
    add = node(unreal.MaterialExpressionAdd, -3150, 2600)
    mel.connect_material_expressions(xy, "", add, "A")
    mel.connect_material_expressions(org, "", add, "B")
    uv = node(unreal.MaterialExpressionDivide, -3000, 2600)
    mel.connect_material_expressions(add, "", uv, "A")
    mel.connect_material_expressions(ext, "", uv, "B")
    t = node(unreal.MaterialExpressionTextureSample, -2850, 2600, texture=MASQUE, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_expressions(uv, "", t, "UVs")
    sub = node(unreal.MaterialExpressionSubtract, -3000, 2800, const_b=0.15)
    mel.connect_material_expressions(zm, "", sub, "A")
    mul = node(unreal.MaterialExpressionMultiply, -2850, 2800, const_b=20.0)
    mel.connect_material_expressions(sub, "", mul, "A")
    sat = node(unreal.MaterialExpressionSaturate, -2700, 2800)
    mel.connect_material_expressions(mul, "", sat, "")
    w = node(unreal.MaterialExpressionMultiply, -2600, 2700)
    mel.connect_material_expressions(t, "R", w, "A")
    mel.connect_material_expressions(sat, "", w, "B")
    off = node(unreal.MaterialExpressionMultiply, -2500, 2700, const_b=20.0)
    mel.connect_material_expressions(w, "", off, "A")
    out = node(unreal.MaterialExpressionAdd, -2400, 2650)
    mel.connect_material_expressions(zm, "", out, "A")
    mel.connect_material_expressions(off, "", out, "B")
    return out


class _Patch(ast.NodeTransformer):
    def visit_Constant(self, n):
        if n.value == "M_IleSol":
            return ast.copy_location(ast.Constant("M_IleSol_Zones"), n)
        return n

    def visit_FunctionDef(self, n):
        self.generic_visit(n)
        if n.name != "build_ground_material":
            return n
        body = []
        for st in n.body:
            body.append(st)
            if isinstance(st, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "zm" for t in st.targets):
                body.append(ast.parse("zm = _zones_zm(m, zm, xy)").body[0])
        n.body = body
        return n


arbre = ast.parse(open(SRC, encoding="utf-8").read(), SRC)
garde = [n for n in arbre.body if isinstance(n, ast.FunctionDef) and n.name in ("log", "tex", "build_ground_material")]
CONST = {"MS", "SURF", "SAND_DIR", "GRES_RED", "GRES_PALE", "GRES_BRIGHT", "GW_X", "GW_Y", "GW_A"}


def _noms(t):
    return [t.id] if isinstance(t, ast.Name) else [e.id for e in t.elts if isinstance(e, ast.Name)] if isinstance(t, ast.Tuple) else ["?"]


garde += [n for n in arbre.body if isinstance(n, ast.Assign) and all(set(_noms(t)) <= CONST for t in n.targets)]
garde.sort(key=lambda n: n.lineno)
mod = ast.fix_missing_locations(_Patch().visit(ast.Module(body=garde, type_ignores=[])))
ns = {"unreal": unreal, "eal": eal, "mel": mel, "tools": tools, "math": math, "rng": random.Random(7), "os": os,
      "MAT": MAT_Z, "PTS": {"emprise_cm": EMPRISE_DEPART_CM}, "_zones_zm": _zones_zm, "__name__": "sol_zones"}
exec(compile(mod, SRC, "exec"), ns)
masks = eal.load_asset("/Game/Ile/T_DepartMasques")
masks2 = eal.load_asset("/Game/Ile/T_DepartMasques2")
m = ns["build_ground_material"](masks, masks2)
log("materiau du sol des zones : %s (fonction build_ground_material de %s)" % (m.get_path_name() if m else "ECHEC", SRC))
