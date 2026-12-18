# Construit le sous-niveau d'une zone a partir de sa fiche (Tools/Zones/fiche_<zone>.json, ecrite par gen_<zone>.py).
# Le sous-niveau /Game/Maps/Zones/<carte> est refait de zero a chaque passage (rien a la main dedans).
# En commandlet :
#   UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<projet>/Tools/Zones/build_zone.py foret_inondee" -unattended -AllowCommandletRendering
# Le niveau principal L_Ile n'est pas touche ici : appliquer_zones_suivantes.py y ajoute les sous-niveaux et le relief.
import json
import os
import sys

import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
D = os.path.join(PROJ, "Tools", "Zones")
ZONE = (sys.argv[1] if len(sys.argv) > 1 else "foret_inondee").strip()
FICHE = json.load(open(os.path.join(D, "fiche_%s.json" % ZONE), encoding="utf-8"))
CARTE = "/Game/Maps/Zones/" + FICHE["carte"]
MESHDIR = "/Game/Ile/Zones/" + FICHE["carte"]
MATDIR = "/Game/Ile/Zones/Materiaux"

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary
ST = unreal.SelvaEditorTools
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(m):
    unreal.log("[Zones] " + str(m))


def V(x, y, z):
    return unreal.Vector(float(x), float(y), float(z))


def R(p, y, r):
    o = unreal.Rotator()
    o.pitch, o.yaw, o.roll = float(p), float(y), float(r)
    return o


# ------------------------------------------------------------------ materiaux d'ebauche (M_Bloc teinte)
COULEURS = {
    "beton": (0.32, 0.31, 0.28), "blanc_sale": (0.50, 0.48, 0.42), "verre": (0.22, 0.30, 0.30), "bois": (0.26, 0.17, 0.10),
    "metal_rouille": (0.28, 0.13, 0.06), "metal_vert": (0.10, 0.17, 0.10), "orange": (0.95, 0.30, 0.02), "tronc": (0.14, 0.10, 0.07),
    "feuillage": (0.05, 0.11, 0.03), "carrelage": (0.42, 0.42, 0.40), "ecran": (0.05, 0.05, 0.05), "tableau": (0.85, 0.85, 0.82),
    "liane": (0.10, 0.14, 0.05), "feu_rouge": (1.0, 0.02, 0.01), "solaire": (0.03, 0.05, 0.12), "fruit_vert": (0.22, 0.40, 0.06),
    "rouge": (0.45, 0.06, 0.03), "violet": (0.22, 0.08, 0.28), "noir": (0.01, 0.01, 0.01), "roche": (0.20, 0.19, 0.17),
    "caisse": (0.35, 0.24, 0.10), "sentier": (0.17, 0.12, 0.07), "sable": (0.45, 0.38, 0.25), "herbe": (0.10, 0.16, 0.04),
    "brique": (0.62, 0.58, 0.50), "tole": (0.30, 0.24, 0.20), "acier": (0.25, 0.26, 0.27), "clavier": (0.05, 0.55, 0.12),
}
_mats = {}
_base = []
_bati = []
sys.path.insert(0, D)
import materiaux_bati as BATI  # noqa: E402


def bloc_base():
    """Copie de /Game/Blockout/M_Bloc propre aux zones, marquee pour les instances (HISM) : sans ce drapeau, le jeu
    remplace la matiere par la matiere par defaut (gris). M_Bloc lui-meme n'est pas modifie (partage avec d'autres fils)."""
    if _base:
        return _base[0]
    path = MATDIR + "/M_Z_Bloc"
    if not eal.does_asset_exist(path):
        tools.duplicate_asset("M_Z_Bloc", MATDIR, eal.load_asset("/Game/Blockout/M_Bloc"))
    m = eal.load_asset(path)
    m.set_editor_property("used_with_instanced_static_meshes", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    _base.append(m)
    return m



def mat(nom):
    if nom in _mats:
        return _mats[nom]
    if nom.startswith("/Game/"):
        _mats[nom] = eal.load_asset(nom)
        return _mats[nom]
    if nom in ("eau_brune", "eau_noire"):
        _mats[nom] = eau(nom)
        return _mats[nom]
    if nom in BATI.BATI:                       # batiments : matiere texturee (grain, crasse, mousse)
        if not _bati:
            _bati.append(BATI.master(MATDIR))
        _mats[nom] = BATI.instance(MATDIR, nom, _bati[0])
        return _mats[nom]
    if nom == "verre":
        _mats[nom] = BATI.verre(MATDIR)
        return _mats[nom]
    path = "%s/MI_Z_%s" % (MATDIR, nom)
    if not eal.does_asset_exist(path):
        mi = tools.create_asset("MI_Z_" + nom, MATDIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        eal.save_asset(path)
    mi = eal.load_asset(path)
    mel.set_material_instance_parent(mi, bloc_base())
    c = COULEURS.get(nom, (0.5, 0.0, 0.5))
    mel.set_material_instance_vector_parameter_value(mi, "Couleur", unreal.LinearColor(c[0], c[1], c[2], 1.0))
    eal.save_asset(path)
    _mats[nom] = mi
    return mi


# eau de la varzea : surface OPAQUE brune et lisse (reflets), car le plan du fleuve du niveau principal (opaque, a 0 m)
# passe juste dessous : une eau transparente (single layer water) montrait sa couleur. Chenal noir : plus sombre, vert.
# Alpha des sommets (couleur de sommet) : eau brune = eau peu profonde pres du bord (fond de vase visible, plus mat) ;
# chenal noir = 0 au bord (meme brun que la varzea, raccord sans couture), 1 au milieu (noir).
# 8 dec. soir : eau brune plus sombre et plus lisse au large (sinon on dirait du sable), boue claire et mate pres du bord.
EAUX = {"eau_brune": {"base": (0.07, 0.038, 0.015), "base_a": (0.15, 0.09, 0.045), "rug": 0.12, "rug_a": 0.45, "spec": 0.35},
        "eau_noire": {"base": (0.07, 0.038, 0.015), "base_a": (0.014, 0.017, 0.010), "rug": 0.12, "rug_a": 0.18, "spec": 0.3}}


def eau(nom):
    path = "%s/M_Z_%s" % (MATDIR, nom)
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    WN = "%s/T_Z_EauNormale" % MATDIR
    if not eal.does_asset_exist(WN):
        src = unreal.load_asset("/DatasmithContent/Materials/Water/Textures/T_WaterNormal01_N.T_WaterNormal01_N")
        if src:
            tools.duplicate_asset("T_Z_EauNormale", MATDIR, src)
            eal.save_asset(WN)
    p = EAUX[nom]
    m = tools.create_asset("M_Z_" + nom, MATDIR, unreal.Material, unreal.MaterialFactoryNew())

    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def col(c, x, y):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(c[0], c[1], c[2], 1.0))

    wp = node(unreal.MaterialExpressionWorldPosition, -1400, 0)
    nt = eal.load_asset(WN)
    samples = []
    # eau immobile : ondulation tres lente
    for i, (size_m, sx, sy) in enumerate(((7.0, 0.004, 0.003), (17.0, -0.002, 0.003))):
        div = node(unreal.MaterialExpressionDivide, -1250, i * 220, const_b=size_m * 100.0)
        mel.connect_material_expressions(wp, "", div, "A")
        msk = node(unreal.MaterialExpressionComponentMask, -1120, i * 220, r=True, g=True, b=False, a=False)
        mel.connect_material_expressions(div, "", msk, "")
        pan = node(unreal.MaterialExpressionPanner, -980, i * 220, speed_x=sx, speed_y=sy)
        mel.connect_material_expressions(msk, "", pan, "Coordinate")
        t = node(unreal.MaterialExpressionTextureSample, -820, i * 220, texture=nt, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pan, "", t, "UVs")
        samples.append(t)
    add = node(unreal.MaterialExpressionAdd, -600, 100)
    mel.connect_material_expressions(samples[0], "RGB", add, "A")
    mel.connect_material_expressions(samples[1], "RGB", add, "B")
    nrm = node(unreal.MaterialExpressionLinearInterpolate, -450, 100, const_alpha=0.35)
    mel.connect_material_expressions(col((0, 0, 1), -600, 250), "", nrm, "A")
    mel.connect_material_expressions(add, "", nrm, "B")
    mel.connect_material_property(nrm, "", unreal.MaterialProperty.MP_NORMAL)
    vc = node(unreal.MaterialExpressionVertexColor, -700, -300)
    bc = node(unreal.MaterialExpressionLinearInterpolate, -300, -250)
    mel.connect_material_expressions(col(p["base"], -500, -320), "", bc, "A")
    mel.connect_material_expressions(col(p["base_a"], -500, -250), "", bc, "B")
    mel.connect_material_expressions(vc, "A", bc, "Alpha")
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rg = node(unreal.MaterialExpressionLinearInterpolate, -300, -120, const_a=p["rug"], const_b=p["rug_a"])
    mel.connect_material_expressions(vc, "A", rg, "Alpha")
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(node(unreal.MaterialExpressionConstant, -450, -20, r=p["spec"]), "", unreal.MaterialProperty.MP_SPECULAR)
    m.set_editor_property("two_sided", True)          # les nappes generees n'ont pas toutes le meme sens de faces
    mel.recompile_material(m)
    eal.save_asset(path)
    return eal.load_asset(path)


FORMES = {"cube": "/Engine/BasicShapes/Cube", "cylindre": "/Engine/BasicShapes/Cylinder", "sphere": "/Engine/BasicShapes/Sphere",
          "cone": "/Engine/BasicShapes/Cone"}


def mesh(nom):
    return eal.load_asset(FORMES.get(nom, nom))


def retint(actor, m):
    if actor and m:
        for c in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
            c.set_material(0, m)


# ------------------------------------------------------------------ niveau
if eal.does_asset_exist(CARTE):
    # deja la (et reference par L_Ile) : on le vide au lieu de le supprimer
    ok = unreal.EditorLoadingAndSavingUtils.load_map(CARTE) is not None
    vides = 0
    for a in ell.get_all_level_actors():
        if a.get_class().get_name() in ("WorldSettings", "Brush", "WorldDataLayers"):
            continue
        ell.destroy_actor(a)
        vides += 1
    log("niveau existant vide : %d acteurs retires" % vides)
else:
    ok = ell.new_level(CARTE)
world = ell.get_editor_world()
log("niveau %s : %s (%s)" % (CARTE, ok, world.get_path_name()))
if not eal.does_directory_exist(MESHDIR):
    eal.make_directory(MESHDIR)

# blocs : regroupes en instances (une forme, un materiau, un dossier)
groupes = {}
REMPL = tuple(FICHE.get("remplaces", []))
nb_caches = 0
for b in FICHE["blocs"]:
    if REMPL and b["dossier"].startswith(REMPL):
        # remplace par un modele de Blender : la collision reste (invisible), le reste n'est plus pose
        if not b["collision"]:
            continue
        b = dict(b, dossier="Collisions/" + b["dossier"], mat="beton", ombre=False)
        nb_caches += 1
    k = (b["dossier"], b["forme"], b["mat"], b["collision"], b["ombre"])
    p, s, r = b["pos"], b["taille"], b["rot"]
    groupes.setdefault(k, []).append(unreal.Transform(V(p[0] * 100, p[1] * 100, p[2] * 100), R(r[0], r[1], r[2]), V(s[0], s[1], s[2])))
for (dossier, forme, m, coll, omb), ts in groupes.items():
    a = ST.spawn_instanced_mesh_actor(world, mesh(forme), ts, "%s_%s_%s" % (dossier.replace("/", "_"), forme, m), dossier, 0.0,
                                      0.0, omb, coll)
    retint(a, mat(m))
    if dossier.startswith("Collisions/") and a:
        for c in a.get_components_by_class(unreal.PrimitiveComponent):
            c.set_visibility(False, True)
            c.set_editor_property("hidden_in_game", True)
            c.set_cast_shadow(False)
log("blocs : %d en %d groupes (%d collisions invisibles sous les modeles)" % (len(FICHE["blocs"]), len(groupes), nb_caches))

# modeles de Blender (Tools/Zones/Batiments, importes par import_batiments.py) : decor sans collision
nb_mod = 0
for md in FICHE.get("modeles", []):
    sm = eal.load_asset(md["asset"]) if eal.does_asset_exist(md["asset"]) else None
    if not sm:
        log("modele absent : %s" % md["asset"])
        continue
    p = md["pos"]
    # spawn_actor_from_object ne pose rien en commandlet : acteur de maillage puis maillage
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(p[0] * 100, p[1] * 100, p[2] * 100), R(md.get("pitch", 0.0), md["yaw"], md.get("roll", 0.0)))
    if not a:
        log("modele non pose : %s" % md["asset"])
        continue
    a.static_mesh_component.set_static_mesh(sm)
    e = md.get("echelle", 1.0)
    a.set_actor_scale3d(V(e, e, e) if not isinstance(e, list) else V(*e))
    c = a.static_mesh_component
    c.set_collision_profile_name("NoCollision")
    c.set_cast_shadow(md.get("ombre", True))
    if md.get("cull"):
        c.set_editor_property("ld_max_draw_distance", md["cull"] * 100.0)
    a.set_actor_label(md["asset"].split("/")[-1])
    a.set_folder_path(md["dossier"])
    nb_mod += 1
log("modeles : %d" % nb_mod)

for it in FICHE["instances"]:
    ts = [unreal.Transform(V(t[0] * 100, t[1] * 100, t[2] * 100), R(t[3], t[4], t[5]), V(t[6], t[7], t[8])) for t in it["t"]]
    a = ST.spawn_instanced_mesh_actor(world, mesh(it["mesh"]), ts, it["nom"], it["dossier"], it["cull_m"][0] * 100.0,
                                      it["cull_m"][1] * 100.0, it["ombre"], it["collision"])
    if it.get("mat"):
        retint(a, mat(it["mat"]))
log("instances : %d" % sum(len(i["t"]) for i in FICHE["instances"]))

for d in FICHE["maillages"]:
    verts = [V(*p) for p in d["vertices"]]
    uvs = [unreal.Vector2D(u, v) for u, v in d["uvs"]]
    cols = [unreal.LinearColor(*c) for c in d["colors"]]
    nrms = [V(*n) for n in d["normals"]]
    t = d["triangles"]
    tris = [t[k + o] for k in range(0, len(t), 3) for o in (0, 2, 1)]       # sens d'Unreal : face visible vers le haut
    m = ST.create_static_mesh_asset(MESHDIR, d["nom"], verts, tris, uvs, cols, nrms, mat(d["mat"]), d["collision"])
    eal.save_asset(MESHDIR + "/" + d["nom"])
    a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), R(0, 0, 0))
    a.static_mesh_component.set_static_mesh(m)
    if not d["collision"]:
        a.static_mesh_component.set_collision_profile_name("NoCollision")
    a.static_mesh_component.set_cast_shadow(d["ombre"])
    a.set_actor_label(d["nom"])
    a.set_folder_path(d["dossier"])
log("maillages : %d" % len(FICHE["maillages"]))

for l in FICHE["lumieres"]:
    p = l["pos"]
    a = ell.spawn_actor_from_class(unreal.PointLight, V(p[0] * 100, p[1] * 100, p[2] * 100), R(0, 0, 0))
    c = a.point_light_component
    c.set_light_color(unreal.LinearColor(l["couleur"][0], l["couleur"][1], l["couleur"][2], 1.0))
    c.set_intensity(l["intensite"])
    c.set_attenuation_radius(l["rayon"])
    c.set_cast_shadows(l["ombre"])
    c.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    a.set_folder_path(l["dossier"])

for n in FICHE["nage"]:
    top, dep = n["surface"] * 100.0, n["profondeur"] * 100.0
    v = ell.spawn_actor_from_class(unreal.SelvaWaterVolume, V(n["centre"][0] * 100, n["centre"][1] * 100, top - dep * 0.5), R(0, n["yaw"], 0))
    v.set_actor_scale3d(V(n["demi"][0] * 100.0 / 1000.0, n["demi"][1] * 100.0 / 1000.0, dep * 0.5 / 300.0))
    v.set_actor_label(n["nom"])
    v.set_folder_path("Nage")
log("volumes de nage : %d" % len(FICHE["nage"]))



def texte_mat():
    """Matiere de texte a une seule face : les deux faces (a, b) d'un repere ne se voient plus en miroir l'une a travers l'autre."""
    path = MATDIR + "/M_Z_Texte"
    if not eal.does_asset_exist(path):
        src = unreal.load_asset("/Engine/EngineMaterials/DefaultTextMaterialOpaque")
        tools.duplicate_asset("M_Z_Texte", MATDIR, src)
    m = eal.load_asset(path)
    if m.get_editor_property("two_sided"):
        m.set_editor_property("two_sided", False)
        mel.recompile_material(m)
    eal.save_asset(path)
    return m


TEXTE_MAT = texte_mat()
for t in FICHE["textes"]:
    p = t["pos"]
    for side, dy in (("a", 0.0), ("b", 180.0)):
        a = ell.spawn_actor_from_class(unreal.TextRenderActor, V(p[0] * 100, p[1] * 100, p[2] * 100), R(0, t["yaw"] + dy, 0))
        tr = a.text_render
        tr.set_text(t["texte"])
        tr.set_world_size(t["taille"] * 100.0)
        tr.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
        tr.set_text_render_color(unreal.Color(t["couleur"][2], t["couleur"][1], t["couleur"][0], 255))
        tr.set_text_material(TEXTE_MAT)
        a.set_folder_path(t["dossier"])

nb_brume = 0
for b in FICHE["brumes"]:
    p = b["pos"]
    try:
        a = ell.spawn_actor_from_class(unreal.LocalFogVolume, V(p[0] * 100, p[1] * 100, p[2] * 100), R(0, 0, 0))
        a.set_actor_scale3d(V(b["rayon"], b["rayon"], b["haut"]))
        c = a.get_component_by_class(unreal.LocalFogVolumeComponent)
        c.set_editor_property("radial_fog_extinction", 0.0)
        c.set_editor_property("height_fog_extinction", b["densite"])
        c.set_editor_property("height_fog_falloff", 300.0)
        c.set_editor_property("height_fog_offset", -0.6)
        a.set_folder_path(b["dossier"])
        nb_brume += 1
    except Exception as e:
        log("brume : %s" % e)
        break
log("brumes : %d" % nb_brume)

for ac in FICHE.get("acteurs", []):
    cls = getattr(unreal, ac["classe"], None)
    if cls is None:
        log("classe inconnue : %s" % ac["classe"])
        continue
    p = ac["pos"]
    a = ell.spawn_actor_from_class(cls, V(p[0] * 100, p[1] * 100, p[2] * 100), R(0, ac["yaw"], 0))
    for k, v in ac["proprietes"].items():
        if isinstance(v, dict) and set(v) == {"x", "y", "z"}:
            v = unreal.Vector(v["x"], v["y"], v["z"])          # point du monde en cm (ex. fixed_end_b de la tyrolienne)
        elif k == "tags":
            v = [unreal.Name(x) for x in v]                    # points de parcours (commande walkpath)
        try:
            a.set_editor_property(k, v)
        except Exception as e:
            log("propriete %s : %s" % (k, e))
    a.set_actor_label(ac["nom"])
    a.set_folder_path(ac["dossier"])

# vegetation des packs installes (zones_vegetation.py)
if FICHE.get("vegetation"):
    sys.path.insert(0, D)
    import zones_vegetation as zv
    log("vegetation : %d instances" % zv.poser(world, FICHE["vegetation"], FICHE["carte"].replace("L_Ile_", ""), "Vegetation", log))

# post-traitement propre a la zone : boite (min, max en m), priorite au-dessus de la nuit commune (50)
for pp in FICHE.get("post", []):
    lo, hi = pp["min"], pp["max"]
    c = [(lo[i] + hi[i]) * 50.0 for i in range(3)]
    # par la fabrique d'acteurs (comme un depot dans l'editeur) : elle construit une brosse cubique de 200 uu,
    # que l'echelle met a la taille voulue (spawn_actor_from_class laisse le volume sans brosse)
    # "classe" : SelvaNightLocalVolume pour un volume qui ne vaut que la nuit (son poids suit la nuit du cycle jour-nuit)
    cls_pp = getattr(unreal, pp.get("classe", "PostProcessVolume"), None) or unreal.PostProcessVolume
    a = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_object(
        cls_pp.static_class(), V(c[0], c[1], c[2]), R(0, 0, 0))
    a.set_actor_scale3d(V((hi[0] - lo[0]) * 0.5, (hi[1] - lo[1]) * 0.5, (hi[2] - lo[2]) * 0.5))
    a.set_editor_property("unbound", False)
    a.set_editor_property("priority", pp["priorite"])
    a.set_editor_property("blend_radius", pp.get("fondu", 0.0) * 100.0)
    s = a.get_editor_property("settings")
    for k, v in pp["reglages"].items():
        if isinstance(v, list) and len(v) == 4:
            v = unreal.Vector4(*v)                             # saturation, contraste... (r, g, b, global)
        s.set_editor_property("override_" + k, True)
        s.set_editor_property(k, v)
    a.set_editor_property("settings", s)
    a.set_actor_label(pp["nom"])
    a.set_folder_path(pp.get("dossier", "Ambiance"))
    o, e = a.get_actor_bounds(False)
    log("post-traitement %s : %s, demi-taille %s m" % (pp["nom"], sorted(pp["reglages"]), [round(x / 100.0) for x in (e.x, e.y, e.z)]))

log("enregistre : %s" % ell.save_current_level())
