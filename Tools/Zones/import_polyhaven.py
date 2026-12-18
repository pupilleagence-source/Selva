"""Importe les modeles Poly Haven (CC0) telecharges dans Documents/PolyHaven-CC0/<id>/ (FBX 2k + textures/).
Pour chaque modele : /Game/PolyHaven/<id>/SM_<id> (Nanite), ses textures, et une instance de matiere par partie
(ecorce opaque, feuilles masquees a deux faces). Pas de vent (WPO) : moins cher en ombres virtuelles.
Usage : Tools/Zones/ue_script.ps1 import_polyhaven.py   (journal : %TEMP%/selva_zones_import_polyhaven.log)"""
import os
import sys

import unreal

SRC = os.path.join(os.path.expanduser("~"), "Documents", "PolyHaven-CC0")
IDS = sys.argv[1:] or ["jacaranda_tree", "island_tree_01", "island_tree_02", "dead_tree_trunk_02", "fern_02"]
# petites plantes : sans Nanite, comme les autres fougeres (Nanite + feuilles masquees = rasteriseur programmable)
SANS_NANITE = {"fern_02"}
DST = "/Game/PolyHaven"

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log("[Zones] " + str(m))


def master(nom, masque):
    """M_PH_Ecorce (opaque) ou M_PH_Feuilles (masquee, deux faces, feuillage) : textures en parametres."""
    path = "%s/%s" % (DST, nom)
    if eal.does_asset_exist(path):
        return eal.load_asset(path)
    m = tools.create_asset(nom, DST, unreal.Material, unreal.MaterialFactoryNew())

    def tex(param, x, y, st):
        e = mel.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
        e.set_editor_property("parameter_name", param)
        e.set_editor_property("sampler_type", st)
        return e

    d = tex("Diff", -500, -200, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    n = tex("Nor", -500, 100, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    r = tex("Rough", -500, 400, unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    mel.connect_material_property(d, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(n, "RGB", unreal.MaterialProperty.MP_NORMAL)
    mel.connect_material_property(r, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    if masque:
        a = tex("Alpha", -500, 700, unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
        mel.connect_material_property(a, "R", unreal.MaterialProperty.MP_OPACITY_MASK)
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        m.set_editor_property("two_sided", True)
        m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        sss = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -250, 0)
        sss.set_editor_property("const_b", 0.35)
        mel.connect_material_expressions(d, "RGB", sss, "A")
        mel.connect_material_property(sss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    m.set_editor_property("used_with_instanced_static_meshes", True)
    m.set_editor_property("used_with_nanite", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    return eal.load_asset(path)


def import_tex(fichier, dest, normal):
    nom = "T_" + os.path.splitext(os.path.basename(fichier))[0]
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", fichier)
    t.set_editor_property("destination_path", dest)
    t.set_editor_property("destination_name", nom)
    t.set_editor_property("replace_existing", True)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", False)
    tools.import_asset_tasks([t])
    tx = eal.load_asset("%s/%s" % (dest, nom))
    if tx is None:
        log("ECHEC texture %s" % fichier)
        return None
    if normal:
        tx.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tx.set_editor_property("srgb", False)
    elif "_diff_" not in fichier:
        tx.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
        tx.set_editor_property("srgb", False)
    eal.save_asset(tx.get_path_name())
    return tx


ECORCE = master("M_PH_Ecorce", False)
FEUILLES = master("M_PH_Feuilles", True)

for ident in IDS:
    src = os.path.join(SRC, ident)
    fbx = os.path.join(src, ident + "_2k.fbx")
    if not os.path.exists(fbx):
        log("absent : %s" % fbx)
        continue
    dest = "%s/%s" % (DST, ident)
    # textures, groupees par partie : <id>[_partie]_<carte>_2k.<ext>
    parts = {}
    texdir = os.path.join(src, "textures")
    for f in sorted(os.listdir(texdir)):
        base = os.path.splitext(f)[0]
        if not base.endswith("_2k"):
            continue
        stem = base[:-3]
        for carte in ("diff", "nor_gl", "rough", "alpha"):
            if stem.endswith("_" + carte):
                partie = stem[len(ident):-len(carte) - 1].strip("_") or "corps"
                parts.setdefault(partie, {})[carte] = import_tex(os.path.join(texdir, f), dest + "/Textures", carte == "nor_gl")
    # maillage, sans les matieres du FBX
    opt = unreal.FbxImportUI()
    opt.set_editor_property("import_mesh", True)
    opt.set_editor_property("import_materials", False)
    opt.set_editor_property("import_textures", False)
    opt.set_editor_property("import_as_skeletal", False)
    opt.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    sm = opt.get_editor_property("static_mesh_import_data")
    sm.set_editor_property("combine_meshes", True)
    sm.set_editor_property("generate_lightmap_u_vs", False)
    sm.set_editor_property("auto_generate_collision", False)
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", fbx)
    t.set_editor_property("destination_path", dest)
    t.set_editor_property("destination_name", "SM_" + ident)
    t.set_editor_property("replace_existing", True)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", False)
    t.set_editor_property("options", opt)
    tools.import_asset_tasks([t])
    m = eal.load_asset("%s/SM_%s" % (dest, ident))
    if m is None:
        log("ECHEC maillage %s" % ident)
        continue
    # une instance de matiere par emplacement, d'apres le nom de l'emplacement
    mats = m.get_editor_property("static_materials")
    for i, slot in enumerate(mats):
        nom = str(slot.material_slot_name).lower()
        partie = next((p for p in parts if p != "corps" and p in nom), None) or ("corps" if "corps" in parts else (sorted(parts)[0] if parts else None))
        cartes = parts.get(partie, {})
        masque = "alpha" in cartes
        mi_nom = "MI_%s_%s" % (ident, partie)
        mi_path = "%s/%s" % (dest, mi_nom)
        if not eal.does_asset_exist(mi_path):
            tools.create_asset(mi_nom, dest, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mi = eal.load_asset(mi_path)
        mel.set_material_instance_parent(mi, FEUILLES if masque else ECORCE)
        for carte, param in (("diff", "Diff"), ("nor_gl", "Nor"), ("rough", "Rough"), ("alpha", "Alpha")):
            if cartes.get(carte):
                mel.set_material_instance_texture_parameter_value(mi, param, cartes[carte])
        eal.save_asset(mi_path)
        m.set_material(i, mi)
        log("  %s : emplacement %s -> %s (%s)" % (ident, nom, mi_nom, "feuilles" if masque else "opaque"))
    ns = m.get_editor_property("nanite_settings")
    ns.enabled = ident not in SANS_NANITE
    m.set_editor_property("nanite_settings", ns)
    eal.save_asset(m.get_path_name())
    bb = m.get_bounding_box()
    log("%s : %d triangles, %d emplacements, hauteur %.1f m, largeur %.1f m" % (
        ident, m.get_num_triangles(0), len(mats), (bb.max.z - bb.min.z) / 100.0, (bb.max.x - bb.min.x) / 100.0))
log("fin")
