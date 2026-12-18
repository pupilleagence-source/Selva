# Selva - outil d'import automatique, partie Unreal (commandlet, sans fenetre) :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=<chemin>/Tools/ImportAuto/ue_import.py -unattended -nosplash -nullrhi
# Lit Saved/ImportAuto/travail.json (ecrit par importer.py), importe chaque fichier, ecrit Saved/ImportAuto/resultat.json.
#
# Regles (voir ImportModeles/LISEZMOI.txt) :
#   - un fichier qui porte le nom exact d'un element du jeu le REMPLACE sur place (meme chemin : le jeu l'utilise
#     tout de suite), l'ancien .uasset est copie dans le dossier de sauvegarde avant ;
#   - sinon c'est un NOUVEL element, range dans /Game/Importes/<Objets|Personnages|Animations|Textures>/ ;
#   - une animation dont le squelette n'est pas celui du personnage est reciblee (IK Retargeter) sur le personnage.
import json
import os
import re
import shutil
import traceback

import unreal

ROOT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
WORK = os.path.join(ROOT, "Saved", "ImportAuto")
JOB = json.load(open(os.path.join(WORK, "travail.json"), encoding="utf-8"))
OUT = os.path.join(WORK, "resultat.json")

BASE = "/Game/Importes"
CHAR_MESH = "/Game/Survival_Character/Meshes/SK_Survival_Character"
TARGET_RIG = BASE + "/_Reglages/IK_Selva_Personnage"
PARENT_MAPS = "/Game/Materials/M_SelvaPropMaps"

at = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
reg = unreal.AssetRegistryHelpers.get_asset_registry()

CLASS_OF = {"objet": "StaticMesh", "personnage": "SkeletalMesh", "animation": "AnimSequence", "texture": "Texture2D"}
# os du personnage qui doivent exister dans un fichier pour l'importer tel quel (sans reciblage)
CORE = ["pelvis", "spine_01", "spine_02", "spine_03", "spine_04", "spine_05", "neck_01", "neck_02", "head",
        "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l", "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
        "thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r"]
# description en clair des fichiers de code qui chargent des elements
CODE_DESC = {
    "SelvaCharacter.cpp": "le personnage du joueur",
    "SelvaBuildCatalog.cpp": "le catalogue de construction",
    "SelvaGpsComponent.cpp": "le GPS tenu en main",
    "SelvaItemDefinition.cpp": "les objets de l'inventaire",
    "SelvaRock.cpp": "les rochers ramassables",
    "SelvaPropVisuals.cpp": "les objets au sol et en main",
    "SelvaCombatComponent.cpp": "les armes en main",
    "SelvaGameState.cpp": "le lancement de la partie",
}


def log(m):
    unreal.log("[ImportAuto] " + str(m))


# ---------------------------------------------------------------- outils generaux
def pkg_file(pkg):
    """/Game/X/Y -> chemin disque du .uasset (les dossiers lies du Content sont suivis)."""
    rel = pkg[len("/Game/"):].replace("/", os.sep)
    return os.path.join(ROOT, "Content", rel + ".uasset")


def obj_path(pkg):
    return pkg + "." + pkg.rsplit("/", 1)[1]


def pkg_of(path):
    return str(path).split(".")[0]


def cls_name(ad):
    try:
        return str(ad.asset_class_path.asset_name)
    except Exception:
        return str(ad.asset_class)


def bone_names_of_skeleton(skel):
    pose = skel.get_reference_pose()
    return [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(pose)]


CHAR = unreal.load_asset(CHAR_MESH)
CHAR_SKEL = CHAR.skeleton
CHAR_BONES = set(b.lower() for b in bone_names_of_skeleton(CHAR_SKEL))


def compatible(bones):
    """Vrai si les os du fichier sont ceux du personnage (mannequin UE5) : import direct, sans reciblage."""
    src = set(b.lower().split(":")[-1] for b in bones)
    if not src:
        return False
    if not all(c in src for c in CORE):
        return False
    inside = sum(1 for b in src if b in CHAR_BONES)
    return inside >= 0.9 * len(src)


def index_by_name():
    idx = {}
    for ad in reg.get_assets_by_path("/Game", recursive=True):
        name = str(ad.asset_name).lower()
        idx.setdefault(name, []).append((str(ad.package_name), cls_name(ad)))
    return idx


def find_existing(idx, name, genre):
    """Elements du jeu de ce nom et de ce genre. S'il y en a plusieurs mais qu'un seul sert au jeu (carte ou code),
    c'est lui (les packs achetes contiennent souvent des copies de demonstration du meme nom)."""
    want = CLASS_OF[genre]
    hits = [p for (p, c) in idx.get(name.lower(), []) if c == want and not p.startswith(BASE + "/_")]
    if len(hits) > 1:
        used = [p for p in hits if where_used(p)]
        if len(used) == 1:
            AMBIG[used[0]] = [p for p in hits if p != used[0]]
            return used
    return hits


AMBIG = {}
LAST = {}


def backup(pkg, res):
    src = pkg_file(pkg)
    if not os.path.exists(src):
        return
    rel = pkg[len("/Game/"):].replace("/", os.sep)
    for ext in (".uasset", ".uexp", ".ubulk"):
        f = os.path.splitext(src)[0] + ext
        if os.path.exists(f):
            dst = os.path.join(JOB["sauvegardes"], "Content", os.path.splitext(rel)[0] + ext)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.exists(dst):  # garder la toute premiere version si deux fichiers visent le meme element
                shutil.copy2(f, dst)
    res["sauvegardes"].append(pkg)


def make_stack(genre, skeleton=None, scale=1.0, gltf=False, materials=True, name=""):
    p = unreal.InterchangeGenericAssetsPipeline()
    p.set_editor_property("asset_type_sub_folders", False)
    p.set_editor_property("import_offset_uniform_scale", float(scale))
    if name:
        p.set_editor_property("asset_name", name)
    mp = p.get_editor_property("mesh_pipeline")
    cm = p.get_editor_property("common_meshes_properties")
    cs = p.get_editor_property("common_skeletal_meshes_and_animations_properties")
    ap = p.get_editor_property("animation_pipeline")
    matp = p.get_editor_property("material_pipeline")
    matp.set_editor_property("import_materials", materials)
    matp.get_editor_property("texture_pipeline").set_editor_property("import_textures", materials)
    if genre == "objet":
        cm.set_editor_property("force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_STATIC_MESH)
        mp.set_editor_property("import_static_meshes", True)
        mp.set_editor_property("import_skeletal_meshes", False)
        mp.set_editor_property("combine_static_meshes_behavior", unreal.InterchangeCombineStaticMeshesBehavior.VISIBLE_ONLY)
        ap.set_editor_property("import_animations", False)
    elif genre == "personnage":
        cm.set_editor_property("force_all_mesh_as_type", unreal.InterchangeForceMeshType.IFMT_SKELETAL_MESH)
        mp.set_editor_property("import_static_meshes", False)
        mp.set_editor_property("import_skeletal_meshes", True)
        mp.set_editor_property("create_physics_asset", True)
        ap.set_editor_property("import_animations", True)
        cs.set_editor_property("skeleton", skeleton)
    elif genre == "animation":
        mp.set_editor_property("import_static_meshes", False)
        cs.set_editor_property("import_only_animations", True)
        cs.set_editor_property("skeleton", skeleton)
        ap.set_editor_property("import_animations", True)
        # chaque prise garde sa propre duree (sinon toutes prennent la duree du fichier entier)
        ap.set_editor_property("animation_range", unreal.InterchangeAnimationRange.ANIMATED)
        # prises dont la longueur tombe entre deux images : calees sur l'image la plus proche (sinon refusees)
        ap.set_editor_property("frame_alignment", unreal.InterchangeFrameAlignment.SNAP_TO_CLOSEST)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(p)
    if gltf and materials:
        g = unreal.load_asset("/Interchange/Pipelines/DefaultGLTFPipeline")
        if g:
            stack.add_pipeline(g)
    return stack


def run_import(filename, dest, stack, name=""):
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", filename)
    t.set_editor_property("destination_path", dest)
    if name:
        t.set_editor_property("destination_name", name)
    t.set_editor_property("automated", True)
    t.set_editor_property("replace_existing", True)
    t.set_editor_property("save", False)
    t.set_editor_property("options", stack)
    at.import_asset_tasks([t])
    objs = []
    for p in t.get_editor_property("imported_object_paths"):
        a = unreal.load_asset(str(p))
        if a is not None:
            objs.append(a)
    return objs


def first(objs, cls):
    for o in objs:
        if isinstance(o, cls):
            return o
    return None


def size_cm(asset):
    try:
        if isinstance(asset, unreal.StaticMesh):
            b = asset.get_bounding_box()
            mn, mx = b.min, b.max
        else:
            b = asset.get_bounds()
            e = b.box_extent
            return [2 * e.x, 2 * e.y, 2 * e.z]
        return [mx.x - mn.x, mx.y - mn.y, mx.z - mn.z]
    except Exception:
        return None


def rename_to(asset, folder, name):
    cur = pkg_of(asset.get_path_name())
    target = folder + "/" + name
    if cur == target:
        return asset
    if eal.does_asset_exist(target):
        eal.delete_asset(target)
    if eal.rename_asset(cur, target):
        return unreal.load_asset(target)
    return asset


def fix_material_parents(objs, res):
    """Les materiaux glTF importes ont pour parent un materiau du moteur (/InterchangeAssets/gltf) sans les usages
    voulus en jeu (vegetation dispersee, Nanite) : ils deviennent gris en jeu autonome. On les rattache aux copies
    du projet (M_SelvaGltf, MI_SelvaGltf_<variante>), comme pour les bananiers."""
    for o in objs:
        if not isinstance(o, unreal.MaterialInstanceConstant):
            continue
        par = o.get_editor_property("parent")
        if par is None or not par.get_path_name().startswith("/InterchangeAssets/gltf/"):
            continue
        pname = par.get_name()
        if pname.startswith("MI_Default_"):
            variant = pname[len("MI_Default_"):]
            mine = "/Game/Materials/MI_SelvaGltf_" + variant
            if not eal.does_asset_exist(mine):
                dup = eal.duplicate_asset(pkg_of(par.get_path_name()), mine)
                if dup is None:
                    continue
                dup.set_editor_property("parent", unreal.load_asset("/Game/Materials/M_SelvaGltf"))
                unreal.MaterialEditingLibrary.update_material_instance(dup)
                eal.save_loaded_asset(dup)
                res["crees"].append(mine)
            new_parent = unreal.load_asset(mine)
        elif pname == "M_Default":
            new_parent = unreal.load_asset("/Game/Materials/M_SelvaGltf")
        else:
            continue
        if new_parent:
            o.set_editor_property("parent", new_parent)
            unreal.MaterialEditingLibrary.update_material_instance(o)


# ---------------------------------------------------------------- textures et materiaux
SUFFIX_KIND = [
    ("basecolor", "BaseColor"), ("base_color", "BaseColor"), ("albedo", "BaseColor"), ("diffuse", "BaseColor"),
    ("couleur", "BaseColor"), ("color", "BaseColor"), ("col", "BaseColor"), ("bc", "BaseColor"), ("d", "BaseColor"),
    ("normal", "Normal"), ("normalgl", "Normal"), ("normaldx", "Normal"), ("nrm", "Normal"), ("nor", "Normal"), ("n", "Normal"),
    ("roughness", "Roughness"), ("rugosite", "Roughness"), ("rough", "Roughness"), ("r", "Roughness"),
    ("metallic", "Metallic"), ("metalness", "Metallic"), ("metal", "Metallic"), ("m", "Metallic"),
    ("ambientocclusion", "AO"), ("occlusion", "AO"), ("ao", "AO"),
]


def import_texture(path, folder, name, kind, res):
    stack = unreal.InterchangePipelineStackOverride()
    p = unreal.InterchangeGenericAssetsPipeline()
    p.set_editor_property("asset_type_sub_folders", False)
    stack.add_pipeline(p)
    objs = run_import(path, folder, stack, name)
    tex = first(objs, unreal.Texture2D)
    if tex is None:
        return None
    tex = rename_to(tex, folder, name)
    if kind == "Normal":
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("srgb", False)
    elif kind in ("Roughness", "Metallic", "AO"):
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
        tex.set_editor_property("srgb", False)
    return tex


def make_material(folder, name, textures, res):
    """textures : {genre: Texture2D}. Instance de M_SelvaPropMaps (couleur, relief, rugosite, metal, occlusion)."""
    parent = unreal.load_asset(PARENT_MAPS)
    path = folder + "/" + name
    if eal.does_asset_exist(path):
        mi = unreal.load_asset(path)
    else:
        mi = at.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        res["crees"].append(path)
    mi.set_editor_property("parent", parent)
    mel = unreal.MaterialEditingLibrary
    white = unreal.load_asset("/Game/Materials/T_LinearWhite")
    for kind in ("BaseColor", "Normal", "Roughness", "Metallic", "AO"):
        tex = textures.get(kind)
        if tex is not None:
            mel.set_material_instance_texture_parameter_value(mi, kind, tex)
    # sans carte de metal : non metallique ; sans rugosite : valeur moyenne
    if "Metallic" not in textures:
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.0)
    if "Roughness" not in textures:
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", 0.75)
        if white:
            mel.set_material_instance_texture_parameter_value(mi, "Roughness", white)
    if "AO" not in textures and white:
        mel.set_material_instance_texture_parameter_value(mi, "AO", white)
    mel.update_material_instance(mi)
    return mi


def import_texture_set(tset, folder, res):
    """tset : {"nom": ..., "cartes": [{"chemin", "genre", "nom"}]} -> textures + instance de materiau."""
    texs = {}
    for c in tset["cartes"]:
        t = import_texture(c["chemin"], folder, c["nom"], c["genre"], res)
        if t is None:
            res["remarques"].append("la texture %s n'a pas pu être lue" % os.path.basename(c["chemin"]))
            continue
        res["crees"].append(pkg_of(t.get_path_name()))
        texs[c["genre"]] = t
    if not texs:
        return None, texs
    mi = make_material(folder, "MI_" + tset["nom"], texs, res)
    return mi, texs


# ---------------------------------------------------------------- ou l'element se voit dans le jeu
SOURCES = []
for dirpath, _, files in os.walk(os.path.join(ROOT, "Source")):
    for f in files:
        if f.endswith((".cpp", ".h")):
            try:
                SOURCES.append((f, open(os.path.join(dirpath, f), encoding="utf-8", errors="replace").read()))
            except Exception:
                pass


GAME_MAP_DIRS = ("Maps", "Grottes", "Ile", "Zones")


def where_used(pkg):
    """Cartes (avec nombre d'exemplaires poses) et code qui chargent cet element, en remontant 3 niveaux."""
    maps = {}
    code = set()
    seen = set()
    frontier = [pkg]
    opts = unreal.AssetRegistryDependencyOptions(include_soft_package_references=True, include_hard_package_references=True,
                                                 include_searchable_names=False, include_soft_management_references=False,
                                                 include_hard_management_references=False)
    for depth in range(3):
        nxt = []
        for p in frontier:
            if p in seen:
                continue
            seen.add(p)
            for f, txt in SOURCES:
                if p + "." in txt or p + '"' in txt:
                    code.add(f)
            refs = reg.get_referencers(p, opts) or []
            for r in refs:
                r = str(r)
                m = re.match(r"^/Game/__External(?:Actors|Objects)__/(.+?)/[0-9A-Z]/[0-9A-Z]{2}/", r)
                if m:
                    if m.group(1).split("/")[0] in GAME_MAP_DIRS:  # les cartes de demonstration des packs ne comptent pas
                        mp = m.group(1).split("/")[-1]
                        maps[mp] = maps.get(mp, 0) + 1
                    continue
                if r.split("/")[-1].startswith("L_") or "/Maps/" in r:
                    if r.split("/")[2] in GAME_MAP_DIRS:
                        mp = r.split("/")[-1]
                        maps[mp] = maps.get(mp, 0) + 1
                    continue
                if r.startswith("/Game/") and r not in seen:
                    nxt.append(r)
        frontier = nxt
    out = []
    for mp, n in sorted(maps.items()):
        out.append("carte %s (%d exemplaire%s posé%s)" % (mp, n, "s" if n > 1 else "", "s" if n > 1 else "") if n else "carte %s" % mp)
    for f in sorted(code):
        if "Test" in f:
            continue
        out.append(CODE_DESC.get(f, "le code (%s)" % f))
    return out


# ---------------------------------------------------------------- reciblage des animations
def ensure_target_rig(res):
    rig = unreal.load_asset(TARGET_RIG)
    if rig is None:
        folder, name = TARGET_RIG.rsplit("/", 1)
        rig = at.create_asset(name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        c = unreal.IKRigController.get_controller(rig)
        c.set_skeletal_mesh(CHAR)
        ok = c.apply_auto_generated_retarget_definition()
        log("IK Rig du personnage cree, definition auto : %s, chaines %d" % (ok, len(c.get_retarget_chains())))
        eal.save_loaded_asset(rig)
    return rig


def make_source_rig(mesh, folder, name):
    path = folder + "/" + name
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    rig = at.create_asset(name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    c = unreal.IKRigController.get_controller(rig)
    c.set_skeletal_mesh(mesh)
    ok = c.apply_auto_generated_retarget_definition()
    chains = [str(ch.get_editor_property("chain_name")) if hasattr(ch, "get_editor_property") else str(ch) for ch in c.get_retarget_chains()]
    log("IK Rig source %s : definition auto %s, chaines %s" % (name, ok, chains))
    return rig, ok, chains


def retarget(anims, src_mesh, folder, base, res):
    """Recible les animations (sur le squelette src_mesh) vers le personnage. Rend la liste des AnimSequence crees."""
    tgt_rig = ensure_target_rig(res)
    src_rig, ok, chains = make_source_rig(src_mesh, folder, "IK_" + base)
    res["crees"].append(pkg_of(src_rig.get_path_name()))
    if not ok or len(chains) < 5:
        raise RuntimeError("squelette non reconnu (%d chaînes de membres trouvées) : reciblage automatique impossible" % len(chains))
    rtg_path = folder + "/RTG_" + base
    if eal.does_asset_exist(rtg_path):
        eal.delete_asset(rtg_path)
    rtg = at.create_asset("RTG_" + base, folder, unreal.IKRetargeter, unreal.IKRetargetFactory())
    res["crees"].append(rtg_path)
    rc = unreal.IKRetargeterController.get_controller(rtg)
    S, T = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
    rc.set_ik_rig(S, src_rig)
    rc.set_ik_rig(T, tgt_rig)
    try:
        if rc.get_num_retarget_ops() == 0:
            rc.add_default_ops()
        rc.assign_ik_rig_to_all_ops(S, src_rig)
        rc.assign_ik_rig_to_all_ops(T, tgt_rig)
    except Exception as ex:
        log("pile d'operations : %s" % ex)
    rc.set_preview_mesh(S, src_mesh)
    rc.set_preview_mesh(T, CHAR)
    rc.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    # poses de depart differentes (T-pose / A-pose) : on aligne la pose du personnage sur celle de la source
    try:
        rc.auto_align_all_bones(T)
    except Exception as ex:
        log("alignement : %s" % ex)
    eal.save_loaded_asset(rtg)
    ads = [reg.get_asset_by_object_path(a.get_path_name()) for a in anims]
    tmp = BASE + "/_Temp"
    out = unreal.IKRetargetBatchOperation.duplicate_and_retarget(ads, src_mesh, CHAR, rtg, "", "", "", "_Selva", tmp,
                                                                False, False, True)
    new = []
    for ad in out:
        a = unreal.load_asset(str(ad.package_name))
        if isinstance(a, unreal.AnimSequence):
            new.append(a)
    if not new:
        raise RuntimeError("le reciblage n'a produit aucune animation")
    return new


def export_fbx(asset, path):
    t = unreal.AssetExportTask()
    t.set_editor_property("object", asset)
    t.set_editor_property("filename", path)
    t.set_editor_property("automated", True)
    t.set_editor_property("prompt", False)
    t.set_editor_property("replace_identical", True)
    t.set_editor_property("exporter", unreal.AnimSequenceExporterFBX())
    return unreal.Exporter.run_asset_export_task(t)


def anim_info(a):
    try:
        return ("%.1f s" % a.get_play_length()).replace(".", ",")
    except Exception:
        return ""


# ---------------------------------------------------------------- un fichier
def handle(item, idx):
    res = {"id": item["id"], "statut": "", "genre": item["genre"], "asset": "", "remarques": [], "crees": [],
           "sauvegardes": [], "ou": [], "taille_cm": None, "anims": [], "textures": [], "remplace": False}
    LAST["res"] = res
    genre = item["genre"]
    name = item["nom_asset"]
    path = item.get("fbx_prepare") or item.get("chemin", "")
    gltf = path.lower().endswith((".glb", ".gltf"))
    info = item.get("info") or {}

    # ----- jeu de textures seul
    if genre == "texture":
        hits = find_existing(idx, name, "texture") if len(item["textures"]["cartes"]) == 1 else []
        if len(hits) > 1:
            res["statut"] = "a_verifier"
            res["remarques"].append("plusieurs textures du jeu portent ce nom : " + ", ".join(hits))
            return res
        if hits:  # remplacement d'une texture precise, sur place
            pkg = hits[0]
            backup(pkg, res)
            c = item["textures"]["cartes"][0]
            t = import_texture(c["chemin"], pkg.rsplit("/", 1)[0], pkg.rsplit("/", 1)[1], c["genre"], res)
            if t is None:
                raise RuntimeError("texture illisible")
            eal.save_loaded_asset(t)
            res.update(statut="remplace", asset=pkg, remplace=True, ou=where_used(pkg))
            return res
        folder = BASE + "/Textures/" + item["textures"]["nom"]
        mi, texs = import_texture_set(item["textures"], folder, res)
        if mi is None:
            raise RuntimeError("aucune texture lisible")
        res["textures"] = sorted(texs.keys())
        res.update(statut="importe", asset=pkg_of(mi.get_path_name()))
        return res

    # ----- modeles et animations
    hits = []
    for cand in (item.get("nom_brut"), name):
        if cand:
            hits = find_existing(idx, cand, genre)
            if hits:
                break
    if len(hits) > 1:
        res["statut"] = "a_verifier"
        res["remarques"].append("plusieurs éléments du jeu portent ce nom : " + ", ".join(hits))
        return res
    replace = bool(hits)
    bones = info.get("os") or []

    if genre == "objet":
        old_size = None
        if replace:
            pkg = hits[0]
            folder, aname = pkg.rsplit("/", 1)
            backup(pkg, res)
            # 1) le modele complet (avec ses materiaux) a part, 2) la forme seule sur place, 3) on recopie les materiaux
            side = BASE + "/Remplacements/" + aname
            objs_side = run_import(path, side, make_stack("objet", gltf=gltf, name=aname + "_Mat"), aname + "_Mat")
            fix_material_parents(objs_side, res)
            side_mesh = first(objs_side, unreal.StaticMesh)
            old_mesh = unreal.load_asset(pkg)
            old_size = size_cm(old_mesh)
            old_mats = [m.get_editor_property("material_interface") for m in old_mesh.get_editor_property("static_materials")]
            objs = run_import(path, folder, make_stack("objet", gltf=gltf, materials=False, name=aname), aname)
            mesh = first(objs, unreal.StaticMesh)
            if mesh is None or pkg_of(mesh.get_path_name()) != pkg:
                raise RuntimeError("le remplacement sur place n'a pas abouti (%s)" % (mesh.get_path_name() if mesh else "rien"))
            brings_tex = any(isinstance(o, unreal.Texture) for o in objs_side) or bool(item.get("textures"))
            n_new = len(mesh.get_editor_property("static_materials"))
            if not brings_tex and len(old_mats) == n_new:
                # le fichier n'apporte aucune texture : on garde l'habillage de l'ancienne version
                for i, m in enumerate(old_mats):
                    if m is not None:
                        mesh.set_material(i, m)
                res["remarques"].append("le fichier n'apporte pas de texture : l'habillage (matériaux) de l'ancienne version est gardé")
                for o in objs_side:
                    if isinstance(o, unreal.StaticMesh):
                        continue
                    eal.delete_asset(pkg_of(o.get_path_name()))
                eal.delete_asset(pkg_of(side_mesh.get_path_name())) if side_mesh else None
                if eal.does_directory_exist(side) and not eal.list_assets(side):
                    eal.delete_directory(side)
                side_mesh = None
            elif not brings_tex:
                res["remarques"].append("le fichier n'apporte pas de texture et n'a pas le même nombre de matériaux que l'ancienne version (%d au lieu de %d) : "
                                        "il garde les matériaux unis du fichier" % (n_new, len(old_mats)))
            if side_mesh is not None:
                mats = side_mesh.get_editor_property("static_materials")
                mesh.set_editor_property("static_materials", mats)
                for o in objs_side:
                    if not isinstance(o, unreal.StaticMesh):
                        res["crees"].append(pkg_of(o.get_path_name()))
                eal.delete_asset(pkg_of(side_mesh.get_path_name()))
            res.update(remplace=True, ou=where_used(pkg))
        else:
            folder = BASE + "/Objets/" + name
            objs = run_import(path, folder, make_stack("objet", gltf=gltf, name=name), name)
            fix_material_parents(objs, res)
            mesh = first(objs, unreal.StaticMesh)
            if mesh is None:
                raise RuntimeError("aucun maillage trouvé dans le fichier")
            mesh = rename_to(mesh, folder, name)
            for o in objs:
                res["crees"].append(pkg_of(o.get_path_name()))
            res["crees"].append(pkg_of(mesh.get_path_name()))
        # textures posees a cote du modele
        if item.get("textures"):
            tfolder = (BASE + "/Remplacements/" + name) if replace else (BASE + "/Objets/" + name)
            mi, texs = import_texture_set(item["textures"], tfolder, res)
            if mi is not None:
                n = len(mesh.get_editor_property("static_materials"))
                for i in range(n):
                    mesh.set_material(i, mi)
                res["textures"] = sorted(texs.keys())
        # echelle : comparaison avec la lecture de Blender
        sz = size_cm(mesh)
        exp = info.get("taille_m") or [0, 0, 0]
        if sz and max(exp) > 0:
            ratio = max(sz) / (max(exp) * 100.0)
            if ratio > 20 or ratio < 0.05:
                fix = 10 ** round(-__import__("math").log10(ratio))
                res["remarques"].append("échelle corrigée (×%g) : le fichier était lu %g fois trop %s" % (fix, ratio if ratio > 1 else 1 / ratio, "grand" if ratio > 1 else "petit"))
                folder, aname = pkg_of(mesh.get_path_name()).rsplit("/", 1)
                objs = run_import(path, folder, make_stack("objet", gltf=gltf, scale=fix, materials=False, name=aname), aname)
                mesh = first(objs, unreal.StaticMesh) or mesh
                sz = size_cm(mesh)
        res["taille_cm"] = sz
        if replace and old_size and sz:
            k = max(sz) / max(max(old_size), 0.01)
            if k > 1.5 or k < 0.67:
                res["remarques"].append("l'ancienne version mesurait %.0f cm et la nouvelle %.0f cm : si le jeu place cet objet "
                                        "à un endroit précis (en main, sur le corps), vérifie qu'il tombe bien ; le mieux est de "
                                        "garder la même taille, le même point d'origine et la même orientation que l'ancien" % (max(old_size), max(sz)))
        if sz and (max(sz) > 5000 or max(sz) < 1):
            res["remarques"].append("taille surprenante (%.0f cm) : vérifie l'unité du fichier (mètres ou centimètres)" % max(sz))
        eal.save_loaded_asset(mesh)
        res.update(statut="remplace" if replace else "importe", asset=pkg_of(mesh.get_path_name()))
        return res

    if genre == "personnage":
        comp = compatible(bones)
        if replace:
            pkg = hits[0]
            if pkg == CHAR_MESH and not comp:
                res["statut"] = "a_verifier"
                res["remarques"].append("ce modèle n'a pas le squelette du personnage (os du mannequin Unreal 5) : "
                                        "le remplacer casserait toutes ses animations")
                return res
            folder, aname = pkg.rsplit("/", 1)
            old = unreal.load_asset(pkg)
            skel = old.skeleton
            backup(pkg, res)
            objs = run_import(path, folder, make_stack("personnage", skeleton=skel, name=aname), aname)
            mesh = first(objs, unreal.SkeletalMesh)
            if mesh is None or pkg_of(mesh.get_path_name()) != pkg:
                raise RuntimeError("le remplacement sur place n'a pas abouti")
            for o in objs:
                if o is not mesh:
                    res["crees"].append(pkg_of(o.get_path_name()))
            res.update(remplace=True, ou=where_used(pkg))
        else:
            folder = BASE + "/Personnages/" + name
            objs = run_import(path, folder, make_stack("personnage", skeleton=CHAR_SKEL if comp else None, name=name), name)
            fix_material_parents(objs, res)
            mesh = first(objs, unreal.SkeletalMesh)
            if mesh is None:
                raise RuntimeError("aucun personnage (maillage avec squelette) trouvé dans le fichier")
            for o in objs:
                res["crees"].append(pkg_of(o.get_path_name()))
            if comp:
                res["remarques"].append("même squelette que le personnage : toutes ses animations marchent dessus")
            else:
                rig, ok, chains = make_source_rig(mesh, folder, "IK_" + name)
                res["crees"].append(pkg_of(rig.get_path_name()))
                res["remarques"].append("squelette différent du personnage (%d os) ; réglage de reciblage créé (%d chaînes de membres reconnues)"
                                        % (len(bones), len(chains)))
            for o in objs:
                if isinstance(o, unreal.AnimSequence):
                    res["anims"].append("%s (%s)" % (o.get_name(), anim_info(o)))
        res["taille_cm"] = size_cm(mesh)
        if item.get("textures"):
            mi, texs = import_texture_set(item["textures"], BASE + "/Personnages/" + name, res)
            if mi is not None:
                mats = mesh.get_editor_property("materials")
                for m in mats:
                    m.set_editor_property("material_interface", mi)
                mesh.set_editor_property("materials", mats)
                res["textures"] = sorted(texs.keys())
        eal.save_loaded_asset(mesh)
        res.update(statut="remplace" if replace else "importe", asset=pkg_of(mesh.get_path_name()))
        return res

    if genre == "animation":
        comp = compatible(bones)
        if replace:
            pkg = hits[0]
            old = unreal.load_asset(pkg)
            if old.get_editor_property("skeleton") != CHAR_SKEL:
                res["statut"] = "a_verifier"
                res["remarques"].append("l'animation du jeu qui porte ce nom n'est pas sur le squelette du personnage (%s)"
                                        % old.get_editor_property("skeleton").get_path_name())
                return res
            folder, aname = pkg.rsplit("/", 1)
        else:
            folder, aname = BASE + "/Animations", name
        if comp:
            if replace:
                backup(pkg, res)
            objs = run_import(path, folder, make_stack("animation", skeleton=CHAR_SKEL, name=aname), aname)
            anims = [o for o in objs if isinstance(o, unreal.AnimSequence)]
            if not anims:
                raise RuntimeError("aucune animation trouvée dans le fichier")
            if len(anims) > 1 and replace:
                res["remarques"].append("le fichier contient %d animations : seule la première remplace %s" % (len(anims), aname))
            final = []
            for i, a in enumerate(anims):
                want = aname if i == 0 else "%s_%d" % (aname, i + 1)
                a = rename_to(a, folder, want)
                final.append(a)
                if not replace or i > 0:
                    res["crees"].append(pkg_of(a.get_path_name()))
            res["remarques"].append("même squelette que le personnage : importée telle quelle")
        else:
            # source a part (avec son propre squelette), puis reciblage vers le personnage
            src_folder = BASE + "/_Sources/" + name
            if eal.does_directory_exist(src_folder):  # source d'un import precedent du meme nom : on repart de zero
                eal.delete_directory(src_folder)
            src_path = item.get("fbx_prepare_anim") or path
            objs = run_import(src_path, src_folder, make_stack("personnage", skeleton=None, name="SK_" + name), "SK_" + name)
            src_mesh = first(objs, unreal.SkeletalMesh)
            src_anims = [o for o in objs if isinstance(o, unreal.AnimSequence)]
            for o in objs:
                res["crees"].append(pkg_of(o.get_path_name()))
            if src_mesh is None or not src_anims:
                raise RuntimeError("le fichier n'a pas pu être lu comme squelette animé")
            new = retarget(src_anims, src_mesh, src_folder, name, res)
            final = []
            for i, a in enumerate(new):
                want = aname if i == 0 else "%s_%d" % (aname, i + 1)
                if replace and i == 0:
                    # sur place : export FBX de l'animation reciblee puis import par-dessus l'ancienne (memes references)
                    backup(pkg, res)
                    fbx = os.path.join(WORK, "reciblee_%s.fbx" % want)
                    if not export_fbx(a, fbx):
                        raise RuntimeError("export de l'animation reciblee impossible")
                    objs2 = run_import(fbx, folder, make_stack("animation", skeleton=CHAR_SKEL, name=aname), aname)
                    a2 = first(objs2, unreal.AnimSequence)
                    if a2 is None or pkg_of(a2.get_path_name()) != pkg:
                        raise RuntimeError("le remplacement sur place n'a pas abouti")
                    eal.delete_asset(pkg_of(a.get_path_name()))
                    final.append(a2)
                else:
                    a = rename_to(a, folder, want)
                    final.append(a)
                    res["crees"].append(pkg_of(a.get_path_name()))
            res["remarques"].append("squelette différent (%d os) : animation reciblée sur le personnage (bras, jambes, dos et tête mis en correspondance)" % len(bones))
        for a in final:
            eal.save_loaded_asset(a)
            res["anims"].append("%s (%s)" % (a.get_name(), anim_info(a)))
        res.update(statut="remplace" if replace else "importe", asset=pkg_of(final[0].get_path_name()), remplace=replace)
        if replace:
            res["ou"] = where_used(pkg)
        return res

    res["statut"] = "a_verifier"
    res["remarques"].append("type inconnu")
    return res


def main():
    out = {"resultats": [], "erreur": ""}
    try:
        idx = index_by_name()
        log("%d noms d'elements dans le projet" % len(idx))
        for item in JOB["fichiers"]:
            log("--- %s (%s, %s)" % (item["fichier"], item["genre"], item["nom_asset"]))
            if JOB.get("essai"):
                hits = []
                for cand in (item.get("nom_brut"), item["nom_asset"]):
                    if cand and not hits:
                        hits = find_existing(idx, cand, item["genre"])
                if len(hits) == 1 and hits[0] in AMBIG:
                    item.setdefault("_notes", []).append("d'autres éléments portent ce nom mais ne servent pas au jeu : " + ", ".join(AMBIG[hits[0]]))
                out["resultats"].append({"id": item["id"], "statut": "essai", "genre": item["genre"], "remplace": len(hits) == 1,
                                         "remarques": item.get("_notes", []),
                                         "cibles": hits, "ou": where_used(hits[0]) if len(hits) == 1 else [],
                                         "compatible": compatible((item.get("info") or {}).get("os") or [])})
                continue
            try:
                r = handle(item, idx)
            except Exception as ex:
                log(traceback.format_exc())
                part = LAST.get("res") or {}
                # ce qui a deja ete cree ou sauvegarde avant l'erreur reste annulable
                r = {"id": item["id"], "statut": "erreur", "genre": item["genre"], "remarques": [str(ex)],
                     "crees": part.get("crees", []), "sauvegardes": part.get("sauvegardes", []), "ou": []}
            tgt = r.get("asset") or ""
            if tgt in AMBIG:
                r.setdefault("remarques", []).append("d'autres éléments portent ce nom mais ne servent pas au jeu (laissés tels quels) : " + ", ".join(AMBIG[tgt]))
            # enregistre tout ce qui a ete cree ou modifie pour ce fichier
            unreal.EditorLoadingAndSavingUtils.save_dirty_packages(False, True)
            out["resultats"].append(r)
            json.dump(out, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
        # dossier temporaire du reciblage
        if eal.does_directory_exist(BASE + "/_Temp"):
            eal.delete_directory(BASE + "/_Temp")
    except Exception:
        out["erreur"] = traceback.format_exc()
        log(out["erreur"])
    json.dump(out, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    log("termine")


main()
