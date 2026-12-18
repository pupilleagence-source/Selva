"""Matieres des batiments des zones (station, bunker, mission) : beton, enduit, briques chaulees, carrelage, rouille, tole,
bois, verre. Plus de couleur unie : grain projete dans le monde (texture « Weathered Sandstone » Megascans, en trois plans),
coulures de crasse (bruit etire en hauteur), mousse sur les faces tournees vers le ciel et par taches (texture
« Mossy Forest Floor »). Verre : translucide, sale par endroits.
Rien d'importe : seulement des textures deja dans le projet. Appele par build_zone.py (mat())."""
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

MS = "/Game/Fab/Megascans/Surfaces/"
T_GRAIN_B = MS + "Weathered_Sandstone_Cliff_temmbgfp/Medium/temmbgfp_tier_2/Textures/T_temmbgfp_2K_B"
T_GRAIN_N = MS + "Weathered_Sandstone_Cliff_temmbgfp/Medium/temmbgfp_tier_2/Textures/T_temmbgfp_2K_N"
T_MOUSSE_B = MS + "Mossy_Forest_Floor_vfylbge/Medium/vfylbge_tier_2/Textures/T_vfylbge_2K_B"

# nom : teinte, mousse (0-1), crasse (0-1), rugosite, metal, taille du grain (m)
BATI = {
    "beton":         ((0.34, 0.33, 0.30), 0.55, 0.65, 0.92, 0.0, 2.5),
    "beton_int":     ((0.36, 0.35, 0.32), 0.05, 0.70, 0.92, 0.0, 2.5),    # interieur enterre : sans mousse
    "blanc_sale":    ((0.66, 0.63, 0.54), 0.40, 0.90, 0.88, 0.0, 3.0),
    "brique":        ((0.40, 0.19, 0.10), 0.45, 0.70, 0.90, 0.0, 2.0),    # brique nue (enduit tombe), joints dessines
    "carrelage":     ((0.52, 0.52, 0.48), 0.12, 0.55, 0.55, 0.0, 1.2),
    "metal_rouille": ((0.30, 0.12, 0.05), 0.10, 0.50, 0.78, 0.35, 1.0),
    "tole":          ((0.34, 0.22, 0.14), 0.15, 0.60, 0.72, 0.45, 1.5),
    "metal_vert":    ((0.10, 0.16, 0.10), 0.15, 0.55, 0.65, 0.30, 1.5),
    "acier":         ((0.26, 0.27, 0.28), 0.05, 0.45, 0.50, 0.80, 1.0),
    "bois":          ((0.27, 0.17, 0.09), 0.35, 0.50, 0.85, 0.0, 1.0),
    # mobilier et objets (peu de mousse : a l'interieur)
    "paillasse":     ((0.06, 0.07, 0.07), 0.05, 0.40, 0.35, 0.0, 0.8),
    "plastique_beige": ((0.52, 0.47, 0.36), 0.0, 0.35, 0.55, 0.0, 0.6),
    "ecran":         ((0.015, 0.02, 0.02), 0.0, 0.25, 0.18, 0.0, 0.5),
    "tableau":       ((0.78, 0.78, 0.74), 0.0, 0.45, 0.30, 0.0, 1.0),
    "papier":        ((0.70, 0.66, 0.55), 0.0, 0.50, 0.90, 0.0, 0.5),
    "matelas":       ((0.33, 0.30, 0.22), 0.20, 0.70, 0.95, 0.0, 0.8),
    "terre_cuite":   ((0.42, 0.19, 0.09), 0.30, 0.50, 0.90, 0.0, 0.8),
    "flacon_brun":   ((0.12, 0.05, 0.015), 0.0, 0.20, 0.15, 0.0, 0.5),
    "liquide_vert":  ((0.08, 0.30, 0.04), 0.0, 0.0, 0.10, 0.0, 0.5),
    "liquide_ambre": ((0.40, 0.19, 0.02), 0.0, 0.0, 0.10, 0.0, 0.5),
    "liquide_rouge": ((0.30, 0.025, 0.015), 0.0, 0.0, 0.10, 0.0, 0.5),
    "solaire":       ((0.02, 0.035, 0.08), 0.10, 0.40, 0.25, 0.3, 1.0),
    "noir":          ((0.015, 0.015, 0.015), 0.05, 0.30, 0.6, 0.0, 0.8),
    # bunker
    "peinture_kaki": ((0.20, 0.23, 0.13), 0.05, 0.65, 0.70, 0.0, 1.5),
    "toile_kaki":    ((0.20, 0.22, 0.12), 0.05, 0.50, 0.95, 0.0, 0.6),
    "sac_sable":     ((0.40, 0.35, 0.24), 0.30, 0.60, 0.95, 0.0, 0.6),
    "laiton":        ((0.55, 0.38, 0.12), 0.0, 0.20, 0.35, 0.9, 0.3),
    "flaque":        ((0.05, 0.045, 0.04), 0.0, 0.0, 0.04, 0.0, 0.5),
}
VERRE = ("verre",)
# motifs dessines dans la matiere (0 = aucun) : joints de briques (cours de 8 cm, briques de 29 cm), ondes de la tole
BRIQUES = {"brique": 1.0, "blanc_sale": 0.3}
ONDES = {"tole": 1.0}


def _node(m, cls, x, y, **props):
    e = mel.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def _link(a, pa, b, pb):
    mel.connect_material_expressions(a, pa, b, pb)


def _triplan(m, wp, poids, tex, taille_param, y0, normal=False):
    """Echantillonne tex projetee sur les trois plans du monde et melange selon la normale (poids = |N|^4 normalises)."""
    st = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    div = _node(m, unreal.MaterialExpressionDivide, -1500, y0)
    _link(wp, "", div, "A")
    _link(taille_param, "", div, "B")
    acc = None
    for k, (masque, canal) in enumerate((((False, True, True), "R"), ((True, False, True), "G"), ((True, True, False), "B"))):
        cm = _node(m, unreal.MaterialExpressionComponentMask, -1350, y0 + k * 130, r=masque[0], g=masque[1], b=masque[2], a=False)
        _link(div, "", cm, "")
        t = _node(m, unreal.MaterialExpressionTextureSample, -1200, y0 + k * 130, texture=eal.load_asset(tex), sampler_type=st)
        _link(cm, "", t, "UVs")
        w = _node(m, unreal.MaterialExpressionComponentMask, -1200, y0 + 400 + k * 40,
                  r=canal == "R", g=canal == "G", b=canal == "B", a=False)
        _link(poids, "", w, "")
        mu = _node(m, unreal.MaterialExpressionMultiply, -1000, y0 + k * 130)
        _link(t, "RGB", mu, "A")
        _link(w, "", mu, "B")
        if acc is None:
            acc = mu
        else:
            ad = _node(m, unreal.MaterialExpressionAdd, -850, y0 + k * 130)
            _link(acc, "", ad, "A")
            _link(mu, "", ad, "B")
            acc = ad
    return acc


def master(matdir):
    """M_Z_Bati : matiere maitresse des batiments (parametres : Couleur, Mousse, Crasse, Rugosite, Metal, Grain)."""
    path = matdir + "/M_Z_Bati"
    # on vide et refait la matiere au lieu de la supprimer : les instances des autres zones gardent leur parent
    if eal.does_asset_exist(path):
        m = eal.load_asset(path)
        mel.delete_all_material_expressions(m)
    else:
        m = tools.create_asset("M_Z_Bati", matdir, unreal.Material, unreal.MaterialFactoryNew())

    def sp(nom, v, x, y):
        return _node(m, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=nom, default_value=v)

    wp = _node(m, unreal.MaterialExpressionWorldPosition, -1700, 0)
    nws = _node(m, unreal.MaterialExpressionVertexNormalWS, -1700, 300)
    ab = _node(m, unreal.MaterialExpressionAbs, -1600, 300)
    _link(nws, "", ab, "")
    pw = _node(m, unreal.MaterialExpressionPower, -1500, 300, const_exponent=4.0)
    _link(ab, "", pw, "Base")
    # normalisation des poids : divise par la somme des trois composantes
    dot = _node(m, unreal.MaterialExpressionDotProduct, -1400, 380)
    _link(pw, "", dot, "A")
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -1500, 420, constant=unreal.LinearColor(1, 1, 1, 1)), "", dot, "B")
    poids = _node(m, unreal.MaterialExpressionDivide, -1300, 300)
    _link(pw, "", poids, "A")
    _link(dot, "", poids, "B")

    grain_m = _node(m, unreal.MaterialExpressionMultiply, -1600, -150, const_b=100.0)
    _link(sp("Grain", 2.5, -1750, -150), "", grain_m, "A")
    gb = _triplan(m, wp, poids, T_GRAIN_B, grain_m, -600)
    gn = _triplan(m, wp, poids, T_GRAIN_N, grain_m, 0, normal=True)

    # grain en niveaux de gris, recentre sur 1 : il module la teinte sans la changer
    lum = _node(m, unreal.MaterialExpressionDotProduct, -700, -600)
    _link(gb, "", lum, "A")
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -850, -520, constant=unreal.LinearColor(0.3, 0.59, 0.11, 1)), "", lum, "B")
    lum1 = _node(m, unreal.MaterialExpressionMultiply, -650, -600, const_b=2.2)
    _link(lum, "", lum1, "A")
    lum2 = _node(m, unreal.MaterialExpressionLinearInterpolate, -550, -600, const_a=1.0, const_alpha=0.45)   # grain adouci
    _link(lum1, "", lum2, "B")
    teinte = _node(m, unreal.MaterialExpressionVectorParameter, -700, -760, parameter_name="Couleur",
                   default_value=unreal.LinearColor(0.5, 0.5, 0.5, 1))
    base = _node(m, unreal.MaterialExpressionMultiply, -500, -680)
    _link(teinte, "", base, "A")
    _link(lum2, "", base, "B")

    # coulures de crasse : bruit etire verticalement (1,2 m de large, 10 m de haut)
    sc = _node(m, unreal.MaterialExpressionMultiply, -1500, -900)
    _link(wp, "", sc, "A")
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -1650, -860, constant=unreal.LinearColor(1 / 90.0, 1 / 90.0, 1 / 600.0, 1)), "", sc, "B")
    nz = _node(m, unreal.MaterialExpressionNoise, -1350, -900, scale=1.0, levels=3, output_min=0.0, output_max=1.0, turbulence=False)
    _link(sc, "", nz, "Position")
    cr = _node(m, unreal.MaterialExpressionMultiply, -1200, -900)
    _link(nz, "", cr, "A")
    _link(sp("Crasse", 0.6, -1350, -820), "", cr, "B")
    sombre = _node(m, unreal.MaterialExpressionOneMinus, -1050, -900)
    _link(cr, "", sombre, "")
    fonce = _node(m, unreal.MaterialExpressionLinearInterpolate, -900, -900, const_a=0.25, const_b=1.0)
    _link(sombre, "", fonce, "Alpha")
    base2 = _node(m, unreal.MaterialExpressionMultiply, -350, -760)
    _link(base, "", base2, "A")
    _link(fonce, "", base2, "B")

    # joints de briques : cours de 8 cm (z monde), briques de 29 cm decalees d'une demi-brique d'un cours a l'autre, le
    # long du mur (x ou y selon la face) ; seulement sur les faces verticales. Briques = force du dessin.
    def msk(src, r, g, b, x, y):
        e = _node(m, unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=False)
        _link(src, "", e, "")
        return e

    def op(cls, a, b_, x, y, **kw):
        e = _node(m, cls, x, y, **kw)
        _link(a, "", e, "A")
        if b_ is not None:
            _link(b_, "", e, "B")
        return e

    def un(cls, a, x, y, **kw):
        e = _node(m, cls, x, y, **kw)
        _link(a, "", e, "")
        return e

    zr = op(unreal.MaterialExpressionDivide, msk(wp, False, False, True, -1600, -1200), None, -1500, -1200, const_b=8.0)
    fz = un(unreal.MaterialExpressionFrac, zr, -1400, -1200)
    flz = un(unreal.MaterialExpressionFloor, zr, -1400, -1140)
    hx = op(unreal.MaterialExpressionMultiply, msk(wp, True, False, False, -1600, -1080), msk(poids, False, True, False, -1600, -1040), -1500, -1080)
    hy = op(unreal.MaterialExpressionMultiply, msk(wp, False, True, False, -1600, -1000), msk(poids, True, False, False, -1600, -960), -1500, -1000)
    hb = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionAdd, hx, hy, -1400, -1040), None,
                                             -1300, -1040, const_b=29.0),
            op(unreal.MaterialExpressionMultiply, flz, None, -1300, -1140, const_b=0.5), -1200, -1080)
    fh = un(unreal.MaterialExpressionFrac, hb, -1100, -1080)

    def joint(f, seuil, gain, x, y):
        d = un(unreal.MaterialExpressionAbs, op(unreal.MaterialExpressionSubtract, f, None, x, y, const_b=0.5), x + 80, y)
        d2 = op(unreal.MaterialExpressionSubtract, op(unreal.MaterialExpressionMultiply, d, None, x + 160, y, const_b=2.0), None, x + 240, y,
                const_b=seuil)
        return un(unreal.MaterialExpressionSaturate, op(unreal.MaterialExpressionMultiply, d2, None, x + 320, y, const_b=gain), x + 400, y)

    jz = joint(fz, 0.80, 5.0, -1300, -1260)
    jh = joint(fh, 0.93, 14.0, -1000, -1160)
    mortier = op(unreal.MaterialExpressionMax, jz, jh, -560, -1200)
    nvert = un(unreal.MaterialExpressionOneMinus, un(unreal.MaterialExpressionAbs, msk(nws, False, False, True, -800, -1300), -700, -1300),
               -600, -1300)
    pb = sp("Briques", 0.0, -560, -1100)
    am = op(unreal.MaterialExpressionMultiply, op(unreal.MaterialExpressionMultiply, mortier, nvert, -460, -1220), pb, -360, -1200)
    # teinte propre a chaque brique (bruit pris aux coordonnees entieres de la brique)
    cle = op(unreal.MaterialExpressionAppendVector, op(unreal.MaterialExpressionAppendVector, un(unreal.MaterialExpressionFloor, hb, -1000, -1000),
                                                       flz, -900, -1000), _node(m, unreal.MaterialExpressionConstant, -1000, -940, r=0.5),
             -800, -1000)
    cle2 = op(unreal.MaterialExpressionMultiply, cle, None, -700, -1000, const_b=0.37)
    nb = _node(m, unreal.MaterialExpressionNoise, -600, -1000, scale=1.0, levels=1, output_min=0.72, output_max=1.18, turbulence=False)
    _link(cle2, "", nb, "Position")
    tb_ = _node(m, unreal.MaterialExpressionLinearInterpolate, -450, -1000, const_a=1.0)
    _link(nb, "", tb_, "B")
    _link(op(unreal.MaterialExpressionMultiply, pb, nvert, -560, -940), "", tb_, "Alpha")
    base2t = op(unreal.MaterialExpressionMultiply, base2, tb_, -300, -900)
    mcol = op(unreal.MaterialExpressionMultiply, _node(m, unreal.MaterialExpressionConstant3Vector, -450, -860,
                                                        constant=unreal.LinearColor(0.42, 0.40, 0.35, 1)), fonce, -350, -860)
    base3 = _node(m, unreal.MaterialExpressionLinearInterpolate, -250, -820)
    _link(base2t, "", base3, "A")
    _link(mcol, "", base3, "B")
    _link(am, "", base3, "Alpha")
    # ondes de la tole : bandes claires et sombres le long de la largeur locale (y) de la piece, 12 ondes par piece
    lp = _node(m, unreal.MaterialExpressionLocalPosition, -700, -1400)
    sn = un(unreal.MaterialExpressionSine, msk(lp, False, True, False, -600, -1400), -500, -1400, period=100.0 / 12.0)
    snm = op(unreal.MaterialExpressionMultiply, sn, sp("Ondes", 0.0, -500, -1340), -400, -1400)
    ond = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, snm, None, -300, -1400, const_b=0.22), None, -200, -1400,
             const_b=1.0)
    base2 = op(unreal.MaterialExpressionMultiply, base3, ond, -150, -900)

    # mousse : faces vers le ciel + taches (bruit large), sur la texture de sol moussu vue de dessus
    nzc = _node(m, unreal.MaterialExpressionComponentMask, -1500, 700, r=False, g=False, b=True, a=False)
    _link(nws, "", nzc, "")
    haut = _node(m, unreal.MaterialExpressionMultiply, -1350, 700, const_b=2.5)
    _link(nzc, "", haut, "A")
    sc2 = _node(m, unreal.MaterialExpressionMultiply, -1500, 820)
    _link(wp, "", sc2, "A")
    _link(_node(m, unreal.MaterialExpressionConstant, -1650, 860, r=1 / 350.0), "", sc2, "B")
    nz2 = _node(m, unreal.MaterialExpressionNoise, -1350, 820, scale=1.0, levels=4, output_min=-0.6, output_max=1.0, turbulence=False)
    _link(sc2, "", nz2, "Position")
    ms = _node(m, unreal.MaterialExpressionAdd, -1200, 760)
    _link(haut, "", ms, "A")
    _link(nz2, "", ms, "B")
    ms2 = _node(m, unreal.MaterialExpressionMultiply, -1050, 760)
    _link(ms, "", ms2, "A")
    _link(sp("Mousse", 0.4, -1200, 860), "", ms2, "B")
    msat = _node(m, unreal.MaterialExpressionSaturate, -900, 760)
    _link(ms2, "", msat, "")
    uvm = _node(m, unreal.MaterialExpressionComponentMask, -1350, 980, r=True, g=True, b=False, a=False)
    dv = _node(m, unreal.MaterialExpressionDivide, -1500, 980, const_b=180.0)
    _link(wp, "", dv, "A")
    _link(dv, "", uvm, "")
    mt = _node(m, unreal.MaterialExpressionTextureSample, -1200, 980, texture=eal.load_asset(T_MOUSSE_B))
    _link(uvm, "", mt, "UVs")
    bc = _node(m, unreal.MaterialExpressionLinearInterpolate, -200, -500)
    _link(base2, "", bc, "A")
    _link(mt, "RGB", bc, "B")
    _link(msat, "", bc, "Alpha")
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # normale : grain tres attenue (les normales d'un plan projete ne sont qu'approchees : fortes, elles marbraient les
    # plafonds eclaires de pres)
    # pas de relief sur les faces horizontales (sols, plafonds) : sous une lampe au plafond, la lumiere rasante
    # exagerait le grain projete en marbrures noires et blanches
    nza = _node(m, unreal.MaterialExpressionAbs, -800, 200)
    _link(nzc, "", nza, "")
    nzb = _node(m, unreal.MaterialExpressionOneMinus, -700, 200)
    _link(nza, "", nzb, "")
    nzm = _node(m, unreal.MaterialExpressionMultiply, -600, 200, const_b=0.25)
    _link(nzb, "", nzm, "A")
    nl = _node(m, unreal.MaterialExpressionLinearInterpolate, -500, 0)
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -650, 80, constant=unreal.LinearColor(0, 0, 1, 1)), "", nl, "A")
    _link(gn, "", nl, "B")
    _link(nzm, "", nl, "Alpha")
    mel.connect_material_property(nl, "", unreal.MaterialProperty.MP_NORMAL)

    rg = _node(m, unreal.MaterialExpressionLinearInterpolate, -300, 200, const_b=0.95)
    _link(sp("Rugosite", 0.85, -450, 200), "", rg, "A")
    _link(msat, "", rg, "Alpha")
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mt2 = _node(m, unreal.MaterialExpressionLinearInterpolate, -300, 320, const_b=0.0)
    _link(sp("Metal", 0.0, -450, 320), "", mt2, "A")
    _link(msat, "", mt2, "Alpha")
    mel.connect_material_property(mt2, "", unreal.MaterialProperty.MP_METALLIC)

    m.set_editor_property("used_with_instanced_static_meshes", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    return eal.load_asset(path)


def verre(matdir):
    """M_Z_Verre : vitre translucide verdatre, plus opaque et plus mate ou elle est sale (bruit)."""
    path = matdir + "/M_Z_Verre"
    # on vide et refait la matiere au lieu de la supprimer : les instances des autres zones gardent leur parent
    if eal.does_asset_exist(path):
        m = eal.load_asset(path)
        mel.delete_all_material_expressions(m)
    else:
        m = tools.create_asset("M_Z_Verre", matdir, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
    wp = _node(m, unreal.MaterialExpressionWorldPosition, -900, 0)
    sc = _node(m, unreal.MaterialExpressionMultiply, -750, 0)
    _link(wp, "", sc, "A")
    _link(_node(m, unreal.MaterialExpressionConstant, -900, 100, r=1 / 90.0), "", sc, "B")
    nz = _node(m, unreal.MaterialExpressionNoise, -600, 0, scale=1.0, levels=3, output_min=0.0, output_max=1.0, turbulence=True)
    _link(sc, "", nz, "Position")
    op = _node(m, unreal.MaterialExpressionLinearInterpolate, -400, 0, const_a=0.22, const_b=0.75)
    _link(nz, "", op, "Alpha")
    mel.connect_material_property(op, "", unreal.MaterialProperty.MP_OPACITY)
    bc = _node(m, unreal.MaterialExpressionLinearInterpolate, -400, -150)
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -600, -200, constant=unreal.LinearColor(0.10, 0.14, 0.12, 1)), "", bc, "A")
    _link(_node(m, unreal.MaterialExpressionConstant3Vector, -600, -120, constant=unreal.LinearColor(0.20, 0.17, 0.11, 1)), "", bc, "B")
    _link(nz, "", bc, "Alpha")
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rg = _node(m, unreal.MaterialExpressionLinearInterpolate, -400, 150, const_a=0.08, const_b=0.7)
    _link(nz, "", rg, "Alpha")
    mel.connect_material_property(rg, "", unreal.MaterialProperty.MP_ROUGHNESS)
    m.set_editor_property("used_with_instanced_static_meshes", True)
    mel.recompile_material(m)
    eal.save_asset(path)
    return eal.load_asset(path)


def instance(matdir, nom, parent):
    """MI_Z_<nom> rattachee a M_Z_Bati avec les reglages de BATI."""
    path = "%s/MI_Z_%s" % (matdir, nom)
    if not eal.does_asset_exist(path):
        tools.create_asset("MI_Z_" + nom, matdir, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mi = eal.load_asset(path)
    mel.set_material_instance_parent(mi, parent)
    c, mousse, crasse, rug, metal, grain = BATI[nom]
    mel.set_material_instance_vector_parameter_value(mi, "Couleur", unreal.LinearColor(c[0], c[1], c[2], 1.0))
    for k, v in (("Mousse", mousse), ("Crasse", crasse), ("Rugosite", rug), ("Metal", metal), ("Grain", grain),
                 ("Briques", BRIQUES.get(nom, 0.0)), ("Ondes", ONDES.get(nom, 0.0))):
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    eal.save_asset(path)
    return mi
