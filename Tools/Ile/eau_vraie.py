"""Eau de Selva (9 dec., retour de Hugo : « on dirait que c'est pas de l'eau »). Une seule matiere d'eau du moteur
(Single Layer Water) pour le bassin, le ruisseau, le fleuve et la mer, a la place du plan laiteux du pack et de l'aplat
turquoise de la mer : trois couches de vaguelettes qui se croisent, reflets du ciel et des arbres, fond visible pres du
bord puis eau qui fonce avec la profondeur (absorption), ecume fine au contact des berges et des rochers.
Rien d'emissif : la nuit, l'eau est noire.  Utilise par cirque_depart.poser (dans l'editeur)."""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
OUT = "/Game/Ile/Eau"
MAITRE = OUT + "/M_Selva_Eau"
NORMALES = ("/Game/RainforestPack/Textures/Water/T_Water_N", "/Engine/Functions/Engine_MaterialFunctions02/ExampleContent/Textures/water_n")

# nom : (absorption par cm (R, V, B), diffusion par cm, echelle des vagues, force des vagues, largeur de l'ecume (cm), force de l'ecume, vitesse)
EAUX = {
    # (essai 2 : diffusion 3 fois plus forte = bassin vert fluo au soleil ; ecume large et pleine = taches blanches partout)
    # (essai 3 : vaguelettes de 0,75 m = quadrillage repete et paillettes blanches ; un bassin de foret est calme et sombre)
    "Bassin": ((0.0140, 0.0045, 0.0070), (0.00006, 0.00018, 0.00013), 1.5, 0.17, 22.0, 0.3, 1.0),
    "Fleuve": ((0.0130, 0.0050, 0.0085), (0.00020, 0.00028, 0.00016), 1.8, 0.28, 35.0, 0.3, 1.1),
    "Mer": ((0.0060, 0.0013, 0.0010), (0.00012, 0.0004, 0.00055), 3.0, 0.80, 130.0, 0.8, 1.6),
}


def _maitre(log):
    if eal.does_asset_exist(MAITRE):
        eal.delete_asset(MAITRE)
    m = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Selva_Eau", OUT, unreal.Material, unreal.MaterialFactoryNew())
    MP = unreal.MaterialProperty

    def nd(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k_, v_ in props.items():
            e.set_editor_property(k_, v_)
        return e

    def op(cls, a, b, x, y, oa="", ob=""):
        n = nd(cls, x, y)
        for src, pin, cst, o_ in ((a, "A", "const_a", oa), (b, "B", "const_b", ob)):
            if isinstance(src, (int, float)):
                n.set_editor_property(cst, float(src))
            else:
                mel.connect_material_expressions(src, o_, n, pin)
        return n

    def par(name, v, x, y):
        return nd(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=v)

    def vpar(name, v, x, y):
        return nd(unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=unreal.LinearColor(v[0], v[1], v[2], 1.0))

    def sat(a, x, y):
        n = nd(unreal.MaterialExpressionSaturate, x, y)
        mel.connect_material_expressions(a, "", n, "")
        return n

    def masque(a, x, y, oa="", r=True, g=True, b=False):
        n = nd(unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=False)
        mel.connect_material_expressions(a, oa, n, "")
        return n

    def lerp(a, b, al, x, y):
        n = nd(unreal.MaterialExpressionLinearInterpolate, x, y)
        for src, pin, cst in ((a, "A", "const_a"), (b, "B", "const_b"), (al, "Alpha", "const_alpha")):
            if isinstance(src, (int, float)):
                n.set_editor_property(cst, float(src))
            else:
                mel.connect_material_expressions(src, "", n, pin)
        return n
    Mul, Add, Sub, Div = unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd, unreal.MaterialExpressionSubtract, unreal.MaterialExpressionDivide
    tex = [eal.load_asset(p) for p in NORMALES]
    tex = [t for t in tex if t] or [None]
    wp = masque(nd(unreal.MaterialExpressionWorldPosition, -2600, 0), -2450, 0)
    ech = par("Echelle", 1.0, -2600, 200)
    vit = par("Vitesse", 1.0, -2600, 300)
    tps = op(Mul, nd(unreal.MaterialExpressionTime, -2600, 400), vit, -2450, 400)
    # trois couches : clapot fin, vaguelettes, houle douce ; directions croisees (jamais deux couches qui glissent ensemble)
    couches = []
    for i, (taille_m, vx, vy, poids, k_t) in enumerate(((1.7, 0.16, 0.07, 0.55, 0), (4.6, -0.10, 0.13, 1.0, 1), (13.0, 0.07, -0.11, 0.8, 0))):
        y = i * 260
        uv = op(Div, wp, op(Mul, ech, taille_m * 100.0, -2300, y + 60), -2150, y)
        dep = op(Mul, tps, nd(unreal.MaterialExpressionConstant2Vector, -2300, y + 140, r=vx / taille_m, g=vy / taille_m), -2150, y + 140)
        uv = op(Add, uv, dep, -2000, y)
        t = nd(unreal.MaterialExpressionTextureSample, -1850, y, texture=tex[k_t % len(tex)], sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv, "", t, "UVs")
        couches.append(op(Mul, masque(t, -1650, y, "RGB"), poids, -1500, y))
    xy = op(Add, op(Add, couches[0], couches[1], -1350, 100), couches[2], -1200, 200)
    prof_px = nd(unreal.MaterialExpressionPixelDepth, -1700, 900)
    loin = sat(op(Div, prof_px, 25000.0, -1550, 900), -1400, 900)
    force = op(Mul, par("Force", 0.6, -1400, 700), lerp(1.0, 0.4, loin, -1250, 900), -1100, 750)       # au loin, les vagues s'aplatissent (pas de scintillement)
    # rafales (retour de Hugo du 9 dec. : « manque des variations de vagues et du mouvement ») : de grandes plages calmes et
    # de grandes plages agitees qui derivent lentement sur l'eau, au lieu du meme clapot partout
    uvr = op(Add, op(Div, wp, op(Mul, ech, 5200.0, -2300, 860), -2150, 860), op(Mul, tps, nd(unreal.MaterialExpressionConstant2Vector, -2300, 960, r=0.011, g=0.006), -2150, 960), -2000, 880)
    tr = nd(unreal.MaterialExpressionTextureSample, -1850, 880, texture=tex[-1], sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_expressions(uvr, "", tr, "UVs")
    raf = sat(op(Add, op(Mul, masque(tr, -1650, 880, "RGB", r=True, g=False), 2.2, -1500, 880), 0.5, -1380, 880), -1260, 880)
    force = op(Mul, force, lerp(par("RafaleMin", 0.45, -1260, 980), par("RafaleMax", 1.55, -1260, 1060), raf, -1100, 960), -980, 800)
    # remous au pied d'une chute : zone ovale (grand axe le long de la paroi) ou l'eau est brassee, avec des rides qui
    # partent du point de chute vers le large et de l'ecume qui s'etale puis se defait
    rc = masque(vpar("RemousCentre", (0.0, 0.0, 0.0), -2600, 1500), -2450, 1500)
    rax = masque(vpar("RemousAxe", (1.0, 0.0, 0.0), -2600, 1650), -2450, 1650)
    rno = masque(vpar("RemousNormale", (0.0, 1.0, 0.0), -2600, 1800), -2450, 1800)
    vv = op(Sub, wp, rc, -2300, 1500)
    dt = nd(unreal.MaterialExpressionDotProduct, -2150, 1560)
    mel.connect_material_expressions(vv, "", dt, "A")
    mel.connect_material_expressions(rax, "", dt, "B")
    dn = nd(unreal.MaterialExpressionDotProduct, -2150, 1700)
    mel.connect_material_expressions(vv, "", dn, "A")
    mel.connect_material_expressions(rno, "", dn, "B")
    ov = nd(unreal.MaterialExpressionAppendVector, -1950, 1620)
    mel.connect_material_expressions(op(Mul, dt, 0.55, -2050, 1560), "", ov, "A")
    mel.connect_material_expressions(dn, "", ov, "B")
    dist = nd(unreal.MaterialExpressionLength, -1800, 1620)
    mel.connect_material_expressions(ov, "", dist, "")
    rray = par("RemousRayon", 0.0, -1800, 1750)
    remous = op(Mul, sat(op(Sub, 1.0, op(Div, dist, op(Add, rray, 1.0, -1650, 1750), -1500, 1650), -1380, 1650), -1260, 1650),
                sat(rray, -1500, 1800), -1120, 1700)                                  # 0 partout si le rayon vaut 0
    sinus = nd(unreal.MaterialExpressionSine, -1380, 1900, period=1.0)
    mel.connect_material_expressions(op(Sub, op(Div, dist, 130.0, -1650, 1900), op(Mul, tps, 0.9, -1650, 1990), -1500, 1900), "", sinus, "")
    dirr = nd(unreal.MaterialExpressionNormalize, -1800, 2100)
    mel.connect_material_expressions(vv, "", dirr, "VectorInput")
    rides = op(Mul, dirr, op(Mul, sinus, op(Mul, remous, 0.55, -1260, 1990), -1120, 1930), -980, 2000)
    force = op(Mul, force, op(Add, 1.0, op(Mul, remous, 3.5, -1120, 1780), -980, 1780), -850, 900)
    xy = op(Add, op(Mul, xy, force, -1000, 300), rides, -900, 400)
    app = nd(unreal.MaterialExpressionAppendVector, -850, 300)
    mel.connect_material_expressions(xy, "", app, "A")
    mel.connect_material_expressions(nd(unreal.MaterialExpressionConstant, -1000, 420, r=1.0), "", app, "B")
    nrm = nd(unreal.MaterialExpressionNormalize, -700, 300)
    mel.connect_material_expressions(app, "", nrm, "VectorInput")
    mel.connect_material_property(nrm, "", MP.MP_NORMAL)
    # ecume : la ou l'eau touche la berge, un rocher ou un tronc (profondeur de scene derriere la surface), rongee par les vagues
    ok_ecume = True
    try:
        # (la profondeur de scene est interdite aux matieres d'eau du moteur : « Only transparent or postprocess materials ».)
        # Distance au plus proche solide (champ de distance global : terrain, rochers, troncs) ; l'eau elle-meme en est retiree
        epais = nd(unreal.MaterialExpressionDistanceToNearestSurface, -1500, 1100)
        bord = op(Sub, 1.0, sat(op(Div, epais, par("EcumeLargeur", 30.0, -1500, 1250), -1350, 1100), -1200, 1100), -1050, 1100)
        bruit = masque(couches[1], -1350, 1350, r=True, g=False)
        bruit2 = masque(couches[0], -1350, 1450, r=False, g=True)
        e0 = op(Add, op(Mul, bord, 1.5, -900, 1100), op(Add, bruit, bruit2, -1150, 1400), -750, 1150)
        ecume = op(Mul, sat(op(Mul, op(Sub, e0, 0.75, -600, 1150), 3.0, -450, 1150), -300, 1150), op(Mul, par("EcumeForce", 0.8, -450, 1300), op(Sub, 1.0, sat(op(Div, prof_px, 4500.0, -700, 1400), -600, 1400), -500, 1400), -300, 1300), -150, 1150)       # au loin le champ de distance est grossier : pas d'ecume au-dela de 45 m
        # ressac : des lignes d'ecume qui avancent vers le rivage, sur les derniers metres avant le bord
        res_l = par("RessacLongueur", 320.0, -1500, 2300)
        sr = nd(unreal.MaterialExpressionSine, -1200, 2300, period=1.0)
        mel.connect_material_expressions(op(Add, op(Div, epais, res_l, -1350, 2300), op(Mul, tps, 0.16, -1350, 2400), -1280, 2330), "", sr, "")
        crete = nd(unreal.MaterialExpressionPower, -1050, 2300, const_exponent=6.0)
        mel.connect_material_expressions(sat(op(Add, op(Mul, sr, 0.5, -1150, 2300), 0.5, -1100, 2300), -1080, 2380), "", crete, "Base")
        pres = op(Mul, op(Sub, 1.0, sat(op(Div, epais, op(Mul, res_l, 3.0, -1350, 2500), -1200, 2500), -1050, 2500), -900, 2500),
                  sat(op(Div, epais, 25.0, -1200, 2600), -1050, 2600), -800, 2550)
        ressac = sat(op(Mul, op(Sub, op(Add, op(Mul, op(Mul, crete, pres, -700, 2400), 1.3, -600, 2400), op(Add, bruit, bruit2, -700, 2500), -500, 2450), 0.55, -400, 2450), 2.5, -300, 2450), -200, 2450)
        ecume = op(Add, ecume, op(Mul, op(Mul, ressac, par("Ressac", 0.0, -300, 2600), -100, 2500), op(Sub, 1.0, sat(op(Div, prof_px, 9000.0, -300, 2700), -200, 2700), -100, 2700), 0, 2550), 100, 1300)
        # ecume des remous : pleine au point de chute, en paquets qui se defont vers le large
        er = sat(op(Mul, op(Sub, op(Add, op(Mul, remous, 2.1, -700, 2900), op(Add, bruit, bruit2, -700, 3000), -550, 2950), 0.95, -420, 2950), 0.9, -300, 2950), -180, 2950)
        # (essai eau8 : des taches blanches nettes, « camouflage ».) Un coeur blanc fondu au point de chute, et autour des
        # paquets plus doux qui se defont
        coeur = op(Mul, op(Mul, remous, remous, -60, 3100), 0.85, 60, 3100)
        ecume = sat(op(Add, ecume, op(Add, op(Mul, er, 0.45, -60, 2950), coeur, 100, 3000), 150, 1500), 280, 1500)
        mel.connect_material_property(ecume, "", MP.MP_OPACITY)
    except Exception as e:
        ok_ecume = False
        log("eau : ecume de bord non reliee (%s)" % e)
    mel.connect_material_property(nd(unreal.MaterialExpressionConstant3Vector, -450, -300, constant=unreal.LinearColor(0.62, 0.67, 0.66, 1.0)), "", MP.MP_BASE_COLOR)
    mel.connect_material_property(lerp(par("Rugosite", 0.045, -900, -150), 0.16, loin, -600, -120), "", MP.MP_ROUGHNESS)
    mel.connect_material_property(par("Reflet", 0.255, -450, -40), "", MP.MP_SPECULAR)
    mel.connect_material_property(nd(unreal.MaterialExpressionConstant, -450, 20, r=0.0), "", MP.MP_METALLIC)
    out = nd(unreal.MaterialExpressionSingleLayerWaterMaterialOutput, -200, 500)
    for pin, v in (("ScatteringCoefficients", vpar("Diffusion", EAUX["Bassin"][1], -600, 500)), ("AbsorptionCoefficients", vpar("Absorption", EAUX["Bassin"][0], -600, 650)),
                   ("PhaseG", nd(unreal.MaterialExpressionConstant, -450, 800, r=0.1))):
        log("eau : entree %s reliee : %s" % (pin, mel.connect_material_expressions(v, "", out, pin)))
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    mel.recompile_material(m)
    eal.save_asset(MAITRE)
    log("eau : matiere %s (ecume de bord %s, %d textures de vagues)" % (MAITRE, "oui" if ok_ecume else "non", len([t for t in tex if t])))
    return eal.load_asset(MAITRE)


def remous(mi, centre_cm, axe, normale, rayon_cm):
    """Zone brassee au pied d'une chute (instance du bassin) : centre, direction de la paroi, direction du large, rayon."""
    mel.set_material_instance_vector_parameter_value(mi, "RemousCentre", unreal.LinearColor(centre_cm[0], centre_cm[1], 0.0, 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "RemousAxe", unreal.LinearColor(axe[0], axe[1], 0.0, 1.0))
    mel.set_material_instance_vector_parameter_value(mi, "RemousNormale", unreal.LinearColor(normale[0], normale[1], 0.0, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "RemousRayon", rayon_cm)
    mel.update_material_instance(mi)
    eal.save_asset(mi.get_path_name().split(".")[0])


def construire(log):
    """Cree la matiere maitre et ses instances ; renvoie {nom: instance}."""
    m = _maitre(log)
    res = {}
    for nom, (ab, di, ech, force, larg, ef, vit) in EAUX.items():
        p = OUT + "/MI_Selva_Eau_" + nom
        if eal.does_asset_exist(p):
            eal.delete_asset(p)
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset("MI_Selva_Eau_" + nom, OUT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, m)
        # reflet : 0,255 = eau physique (mer, grand ciel) ; en foret le ciel reflete blanchissait tout le bassin vu de loin
        for k_, v_ in (("Echelle", ech), ("Force", force), ("EcumeLargeur", larg), ("EcumeForce", ef), ("Vitesse", vit), ("Reflet", 0.255 if nom == "Mer" else 0.09),
                       ("Ressac", 0.9 if nom == "Mer" else 0.0), ("RessacLongueur", 150.0), ("RafaleMin", 0.25 if nom == "Mer" else 0.45), ("RafaleMax", 2.0)):
            mel.set_material_instance_scalar_parameter_value(mi, k_, v_)
        mel.set_material_instance_vector_parameter_value(mi, "Absorption", unreal.LinearColor(ab[0], ab[1], ab[2], 1.0))
        mel.set_material_instance_vector_parameter_value(mi, "Diffusion", unreal.LinearColor(di[0], di[1], di[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(p)
        res[nom] = eal.load_asset(p)
    return res


def hors_champ(c):
    """L'eau ne compte pas dans le champ de distance (sinon l'ecume, qui cherche le solide le plus proche, se voit partout)."""
    for k_ in ("affect_distance_field_lighting", "affect_dynamic_indirect_lighting"):
        try:
            c.set_editor_property(k_, False)
        except Exception:
            pass


def appliquer(acteurs, eaux, log):
    """Mer, fleuve et lacs de la carte (acteurs « Eau_* ») et rubans du ruisseau : la meme eau partout."""
    n = {}
    for a in acteurs:
        if not isinstance(a, unreal.StaticMeshActor):
            continue
        lab = a.get_actor_label()
        if lab.startswith("Eau_"):
            bas = lab.lower()
            quoi = "Fleuve" if ("fleuve" in bas or "riviere" in bas or "claire" in bas) else ("Bassin" if ("lac" in bas or "bassin" in bas or "mare" in bas) else "Mer")
        elif lab in ("Depart_SM_Depart_Ruisseau", "Depart_SM_Depart_Cascade"):
            quoi = "Bassin"
        else:
            continue
        a.static_mesh_component.set_material(0, eaux[quoi])
        hors_champ(a.static_mesh_component)
        n.setdefault(quoi, []).append(lab)
    for k_, v_ in n.items():
        log("eau : %s -> %s" % (k_, ", ".join(sorted(v_))[:300]))
