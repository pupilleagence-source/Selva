"""Cirque de la cascade de la zone de depart (9 dec., photo de reference de Hugo : falaise de gres lite, chute blanche en
deux etages, embruns, bassin turquoise, rochers moussus et troncs au premier plan).
  - eau du bassin : plan d'eau et matiere du Rain Forest Pack (SM_WaterPlane_high, M_Water)
  - chute : maillage et matiere de cascade du pack (SM_Waterfall, M_Waterfall), en plusieurs etages et filets
  - embruns : vapeur du pack (P_Steam_Lit_MOD) et brume locale
  - ilot de rochers moussus, troncs et plantes au milieu du bassin (point de vue de la photo), gue vers la berge
Importe par build_depart.py (construction complete) et par cirque_run.py (cirque seul, environ une minute).
Tout ce qui est pose va dans le dossier « Depart/Cirque » de la carte ; relancer remplace."""
import json
import math
import os
import random

import unreal

eal = unreal.EditorAssetLibrary
ell = unreal.EditorLevelLibrary
mel = unreal.MaterialEditingLibrary

RF = "/Game/RainforestPack/"
OUT = "/Game/Ile/Depart"
DOSSIER = "Depart/Cirque"
# anciens acteurs remplaces par le cirque (poses par build_depart.py)
ANCIENS = ("Depart_SM_Depart_Bassin", "Depart_SM_Depart_Chute")
ANCIENS_PREFIXES = ("Depart_Vapeur_cascade_", "Depart_Brume_cascade_")


def V(x, y, z):
    return unreal.Vector(x, y, z)


def rot(pitch=0.0, yaw=0.0, roll=0.0):
    return unreal.Rotator(roll, pitch, yaw)


def retirer():
    n = 0
    for a in ell.get_all_level_actors():
        lab = a.get_actor_label()
        if str(a.get_folder_path()).startswith(DOSSIER) or lab in ANCIENS or lab.startswith(ANCIENS_PREFIXES):
            ell.destroy_actor(a)
            n += 1
    return n


def sol(world, x, y, z_guess):
    """Hauteur du terrain (cm) sous (x, y), seuls le Landscape et ses morceaux comptent."""
    hits = unreal.SystemLibrary.line_trace_multi_for_objects(
        world, V(x, y, z_guess + 6000.0), V(x, y, z_guess - 3000.0),
        [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1], False, [], unreal.DrawDebugTrace.NONE, True)
    for h in hits or []:
        t = h.to_tuple()
        actor = None
        for v in t:
            if isinstance(v, unreal.Actor):
                actor = v
                break
        if actor and "Landscape" in actor.get_class().get_name():
            return t[4].z
    return None


class Cirque:
    def __init__(self, d, world, log):
        self.world, self.log = world, log
        self.d = d
        ch = json.load(open(os.path.join(d, "depart_chute.json"), encoding="utf-8"))
        meta = json.load(open(os.path.join(d, "ile_meta.json"), encoding="utf-8"))
        self.base = (ch["base_cm"][0], ch["base_cm"][1])
        self.N = (ch["normale"][0], ch["normale"][1])            # de la paroi vers le bassin
        self.T = (-self.N[1], self.N[0])                         # le long de la paroi
        self.lv = meta["bassin_cascade_niveau_m"] * 100.0         # surface du bassin (cm)
        self.levre_z = ch["levre_cm"][2]
        self.yaw_n = math.degrees(math.atan2(self.N[1], self.N[0]))          # X local -> N
        self.yaw_fall = math.degrees(math.atan2(-self.N[0], self.N[1]))      # Y local -> N (maillage de cascade du pack)
        self.rng = random.Random(20261209)
        self.n = {}

    def P(self, d_m, s_m, z_cm):
        """Point du monde (cm) a d metres devant le pied de la chute (vers le bassin), s metres sur le cote, hauteur z en cm."""
        return V(self.base[0] + (self.N[0] * d_m + self.T[0] * s_m) * 100.0, self.base[1] + (self.N[1] * d_m + self.T[1] * s_m) * 100.0, z_cm)

    def mesh(self, path):
        m = eal.load_asset(path) if eal.does_asset_exist(path) else None
        if not m:
            self.log("cirque : maillage absent " + path)
        return m

    def acteur(self, m, loc, r, sc, label, sous, collision=False, ombre=False, mat=None):
        a = ell.spawn_actor_from_class(unreal.StaticMeshActor, loc, r)
        c = a.static_mesh_component
        c.set_static_mesh(m)
        if mat:
            for i in range(c.get_num_materials()):
                c.set_material(i, mat)
        a.set_actor_scale3d(sc if isinstance(sc, unreal.Vector) else V(sc, sc, sc))
        c.set_collision_profile_name("BlockAll" if collision else "NoCollision")
        c.set_cast_shadow(ombre)
        k = self.n.get(sous, 0)
        self.n[sous] = k + 1
        a.set_actor_label("Cirque_%s_%d" % (label, k))
        a.set_folder_path(DOSSIER + "/" + sous)
        return a

    def mi(self, name, src, scalars=None, vectors=None):
        """Copie d'une instance de matiere du pack (pour la regler sans toucher au pack)."""
        p = OUT + "/" + name
        if eal.does_asset_exist(p):
            eal.delete_asset(p)
        m = unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(name, OUT, eal.load_asset(src))
        for k, v in (scalars or {}).items():
            mel.set_material_instance_scalar_parameter_value(m, k, v)
        for k, v in (vectors or {}).items():
            mel.set_material_instance_vector_parameter_value(m, k, unreal.LinearColor(*v))
        mel.update_material_instance(m)
        eal.save_asset(p)
        return eal.load_asset(p)

    def assombrir(self, acteur, m):
        """Photo de reference : les verts de la paroi sont profonds, ceux du pack sont jaune clair au soleil. Les plantes du
        cirque recoivent des copies de leurs matieres de feuillage, moins lumineuses (le pack n'est pas touche)."""
        if not acteur:
            return
        cache = self.__dict__.setdefault("_sombres", {})
        try:
            comps = acteur.get_components_by_class(unreal.StaticMeshComponent)
            for i, sm in enumerate(m.static_materials):
                src = sm.material_interface
                if not isinstance(src, unreal.MaterialInstanceConstant) or "Leaf Brightness" not in [str(n) for n in mel.get_scalar_parameter_names(src)]:
                    continue
                key = src.get_path_name()
                if key not in cache:
                    lb = mel.get_material_instance_scalar_parameter_value(src, "Leaf Brightness")
                    ts_ = mel.get_material_instance_scalar_parameter_value(src, "Translucency Strength")
                    cache[key] = self.mi("MI_Cq_" + src.get_name(), key.split(".")[0], {"Leaf Brightness": lb * FEUILLE_LUM, "Translucency Strength": ts_ * FEUILLE_TRANS})
                for c in comps:
                    c.set_material(i, cache[key])
        except Exception as e:
            self.log("cirque : feuillage non assombri (%s) : %s" % (m.get_name(), e))

    # ------------------------------------------------------------------ eau du bassin
    def eau(self):
        m = self.mesh(RF + "Meshes/Water/SM_WaterPlane_high")
        if not m:
            return
        cote = 140.0                                    # metres : du pied de la chute (d = -12) a la sortie du bassin (d = 128)
        k = cote / 4.0                                  # le plan du pack fait 4 m
        # (9 dec. : le plan du lac du pack restait laiteux et sans reflets, « on dirait que c'est pas de l'eau ».) Eau du moteur
        import importlib
        import eau_vraie
        importlib.reload(eau_vraie)
        self.eaux = eau_vraie.construire(self.log)
        eau_vraie.appliquer(ell.get_all_level_actors(), self.eaux, self.log)
        mat = self.eaux["Bassin"]
        ch = json.load(open(os.path.join(self.d, "depart_chute.json"), encoding="utf-8"))
        nx_, ny_ = ch["normale"]
        pied = ch.get("pied_cm", ch["base_cm"])
        eau_vraie.remous(mat, (pied[0] + nx_ * 100.0, pied[1] + ny_ * 100.0), (-ny_, nx_), (nx_, ny_), 1400.0)
        a = self.acteur(m, self.P(58.0, 3.0, self.lv), rot(0.0, self.yaw_n), V(k, k, 1.0), "Eau_bassin", "Eau", mat=mat)
        if a:
            eau_vraie.hors_champ(a.static_mesh_component)
        self.log("cirque : plan d eau du pack, %d m de cote, niveau %.2f m" % (cote, self.lv / 100.0))

    # ------------------------------------------------------------------ chute
    def texture_filets(self):
        """Texture des filets d'eau (gen_chute_tex.py) : R gros filets, G filets fins, B ecume ; raccordable."""
        src = os.path.join(self.d, "depart_chute_filets.png")
        if not os.path.exists(src):
            self.log("cirque : texture des filets absente (lancer gen_chute_tex.py)")
            return None
        task = unreal.AssetImportTask()
        for k, v in (("filename", src), ("destination_path", OUT), ("destination_name", "T_Depart_ChuteFilets"), ("replace_existing", True),
                     ("automated", True), ("save", False)):
            task.set_editor_property(k, v)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        t = eal.load_asset(OUT + "/T_Depart_ChuteFilets")
        t.set_editor_property("srgb", False)
        t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        eal.save_asset(OUT + "/T_Depart_ChuteFilets")
        return t

    def matiere_chute(self):
        """Eau de la chute : paquets et filets blancs qui defilent vers le bas, bords effiloches (la couverture du maillage
        ronge les filets au lieu de les fondre), ecume en paquets sur les gradins. Couleur des sommets : R = 1 chute libre,
        R = 0 voiles sur la roche, A = couverture."""
        for p_ in eal.list_assets(OUT, recursive=False):
            if "/MI_Depart_ChuteRF" in p_:
                eal.delete_asset(p_.split(".")[0])
        dst = OUT + "/M_Depart_ChuteRF"
        if eal.does_asset_exist(dst):
            eal.delete_asset(dst)
        tex = self._tex = self.texture_filets()
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Depart_ChuteRF", OUT, unreal.Material, unreal.MaterialFactoryNew())
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property("two_sided", True)
        try:
            m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
        except Exception as e:
            self.log("cirque : eclairage translucide %s" % e)
        MP = unreal.MaterialProperty

        def nd(cls, x, y, **props):
            e = mel.create_material_expression(m, cls, x, y)
            for k_, v_ in props.items():
                e.set_editor_property(k_, v_)
            return e

        def par(name, v, x, y):
            return nd(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=v)

        def op(cls, a, b, x, y, oa="", ob=""):
            n = nd(cls, x, y)
            if isinstance(a, (int, float)):
                n.set_editor_property("const_a", float(a))
            else:
                mel.connect_material_expressions(a, oa, n, "A")
            if isinstance(b, (int, float)):
                n.set_editor_property("const_b", float(b))
            else:
                mel.connect_material_expressions(b, ob, n, "B")
            return n

        def sat(a, x, y):
            n = nd(unreal.MaterialExpressionSaturate, x, y)
            mel.connect_material_expressions(a, "", n, "")
            return n

        def lerp(a, b, al, x, y, oal=""):
            n = nd(unreal.MaterialExpressionLinearInterpolate, x, y)
            for src, pin in ((a, "A"), (b, "B")):
                if isinstance(src, (int, float)):
                    n.set_editor_property("const_a" if pin == "A" else "const_b", float(src))
                else:
                    mel.connect_material_expressions(src, "", n, pin)
            mel.connect_material_expressions(al, oal, n, "Alpha")
            return n
        Mul, Add, Sub = unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd, unreal.MaterialExpressionSubtract
        tc = nd(unreal.MaterialExpressionTextureCoordinate, -1900, 0)
        vc = nd(unreal.MaterialExpressionVertexColor, -1900, 500)
        smp = []
        # UV du rideau : u = metres en travers, v = metres le long de la chute. (1/largeur, 1/longueur du motif), vitesse en motifs/s
        for i, (lu, lv_, sp, ou) in enumerate(((9.0, 26.0, 0.72, 0.0), (5.0, 15.0, 1.20, 0.37), (3.2, 6.0, 0.80, 0.11), (6.0, 20.0, 1.00, 0.53))):
            mul = op(Mul, tc, nd(unreal.MaterialExpressionConstant2Vector, -1750, i * 220 + 90, r=1.0 / lu, g=1.0 / lv_), -1600, i * 220)
            add = op(Add, mul, nd(unreal.MaterialExpressionConstant2Vector, -1600, i * 220 + 90, r=ou, g=0.0), -1450, i * 220)
            pan = nd(unreal.MaterialExpressionPanner, -1300, i * 220, speed_x=0.0, speed_y=-sp)
            mel.connect_material_expressions(add, "", pan, "Coordinate")
            t = nd(unreal.MaterialExpressionTextureSample, -1150, i * 220, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
            mel.connect_material_expressions(pan, "", t, "UVs")
            smp.append(t)
        # chute libre : gros filets, filets fins, et paquets d'eau etires qui descendent (l'ecume, etiree et rapide)
        pf0 = op(Add, op(Add, op(Mul, smp[0], 0.40, -950, 0, "R"), op(Mul, smp[1], 0.25, -950, 110, "G"), -800, 50), op(Mul, smp[3], 0.35, -950, 660, "B"), -700, 60)
        # la somme de trois motifs est presque uniforme (une dalle blanche) : on en retend le contraste pour revoir les filets
        pf = sat(op(Mul, op(Sub, pf0, par("FiletsSeuil", 0.20, -700, 150), -620, 60), par("FiletsContraste", 1.5, -620, 150), -540, 60), -470, 60)
        # voiles : (9 dec., retour de Hugo « on dirait pas de l'eau de pres ») les paquets d'ecume courts laissaient voir la roche
        # en tirets gris ; de longs filets etires, comme la colonne, et un peu d'ecume seulement
        pv = op(Add, op(Add, op(Mul, smp[1], 0.50, -950, 440, "G"), op(Mul, smp[0], 0.30, -950, 385, "R"), -860, 400), op(Mul, smp[2], 0.20, -950, 330, "B"), -800, 380)
        pat = lerp(pv, pf, vc, -650, 200, "R")
        # levre vitreuse (references de Hugo) : en haut la nappe est lisse, presque sans filets, puis elle se dechire en blanc
        vitre = nd(unreal.MaterialExpressionComponentMask, -1700, 560, r=False, g=True, b=False, a=False)
        mel.connect_material_expressions(vc, "", vitre, "")
        pat = lerp(pat, op(Add, op(Mul, pat, 0.25, -600, 300), 0.42, -540, 300), vitre, -480, 250)
        # bords ronges : opacite = (motif - (1 - couverture) * Rongeur + Seuil) * Contraste
        inv = nd(unreal.MaterialExpressionOneMinus, -700, 600)
        mel.connect_material_expressions(vc, "A", inv, "")
        ero = op(Mul, inv, par("Rongeur", 0.95, -700, 700), -550, 620)
        o1 = op(Add, op(Sub, pat, ero, -400, 400), par("Seuil", 0.16, -400, 520), -250, 420)
        o2 = sat(op(Mul, o1, par("Contraste", 1.0, -250, 540), -100, 440), 50, 440)
        # fond : entre les filets blancs il reste une lame d'eau mince et translucide (sinon on voit la roche nette = des tirets)
        # (essai eau4 : lame pleine a 0,72 = marches blanches aux bords nets.) La lame suit les filets et se defait vers les bords
        a3 = op(Mul, op(Mul, vc, vc, 50, 700, "A", "A"), vc, 90, 700, "", "A")
        fond = op(Mul, op(Mul, a3, lerp(par("FondVoiles", 0.26, -50, 880), par("Fond", 0.30, 50, 800), vc, 90, 840, "R"), 120, 720), op(Add, op(Mul, pat, 0.7, 60, 940), 0.5, 120, 940), 180, 760)
        o2 = op(unreal.MaterialExpressionMax, o2, fond, 150, 520)
        o3 = op(Mul, op(Mul, o2, par("Opacite", 0.78, 50, 560), 200, 460), vc, 330, 480, "", "A")
        # la couverture nulle doit rester vide meme si le motif est plein
        o4 = op(Mul, o3, sat(op(Mul, vc, 6.0, 200, 620, "A"), 330, 620), 480, 500)
        mel.connect_material_property(o4, "", MP.MP_OPACITY)
        # 9 dec. (Hugo : « elle est full blanche, je la veux plus translucide ») : le blanc ne reste que dans le coeur des filets
        dense = sat(op(Sub, op(Mul, pat, 1.5, -400, -150), 0.30, -320, -150), -250, -150)
        col = lerp(nd(unreal.MaterialExpressionConstant3Vector, -400, -330, constant=unreal.LinearColor(0.42, 0.52, 0.56, 1.0)),
                   nd(unreal.MaterialExpressionConstant3Vector, -400, -240, constant=unreal.LinearColor(0.88, 0.91, 0.93, 1.0)), dense, -100, -260)
        mel.connect_material_property(col, "", MP.MP_BASE_COLOR)
        mel.connect_material_property(op(Mul, col, par("Lueur", 0.06, -100, -100), 80, -160), "", MP.MP_EMISSIVE_COLOR)
        mel.connect_material_property(nd(unreal.MaterialExpressionConstant, 80, 0, r=0.12), "", MP.MP_ROUGHNESS)
        # l'eau claire deforme ce qu'on voit derriere elle (roche, feuillage), comme une vraie lame d'eau
        try:
            mel.connect_material_property(lerp(1.0, par("Refraction", 1.06, 200, 1050), o4, 330, 1000), "", MP.MP_REFRACTION)
        except Exception as e:
            self.log("cirque : refraction non reliee (%s)" % e)
        # la nappe bat un peu d'avant en arriere en tombant (rien a la levre ni sur la roche : R = chute libre)
        try:
            wpz = nd(unreal.MaterialExpressionComponentMask, -1700, 1100, r=False, g=False, b=True, a=False)
            mel.connect_material_expressions(nd(unreal.MaterialExpressionWorldPosition, -1900, 1100), "", wpz, "")
            sn = nd(unreal.MaterialExpressionSine, -1300, 1100, period=1.0)
            mel.connect_material_expressions(op(Add, op(Mul, wpz, 1.0 / 420.0, -1550, 1100), op(Mul, nd(unreal.MaterialExpressionTime, -1700, 1200), 0.55, -1550, 1200), -1420, 1150), "", sn, "")
            wpo = op(Mul, nd(unreal.MaterialExpressionVertexNormalWS, -1300, 1250), op(Mul, op(Mul, sn, 9.0, -1150, 1100), vc, -1000, 1150, "", "R"), -850, 1200)
            mel.connect_material_property(wpo, "", MP.MP_WORLD_POSITION_OFFSET)
        except Exception as e:
            self.log("cirque : flottement du rideau non relie (%s)" % e)
        mel.recompile_material(m)
        eal.save_asset(dst)
        self.log("cirque : matiere de cascade (filets ronges aux bords, texture %s)" % ("importee" if tex else "ABSENTE"))
        return eal.load_asset(dst)

    def chute(self):
        """Un seul rideau d'eau qui suit la roche (gen_paroi.py, depart_chute.json) : colonne principale et filet fin en
        chute libre depuis la levre, puis voiles qui s'ouvrent sur les gradins jusqu'au bassin."""
        r = json.load(open(os.path.join(self.d, "depart_chute.json"), encoding="utf-8"))["rideau"]
        mat = self.matiere_chute()
        verts = [V(*p_) for p_ in r["vertices"]]
        uvs = [unreal.Vector2D(u, v) for u, v in r["uvs"]]
        cols = [unreal.LinearColor(*c_) for c_ in r["colors"]]
        nrms = [V(*n_) for n_ in r["normals"]]
        t = r["triangles"]
        tris = [t[k + o] for k in range(0, len(t), 3) for o in (0, 2, 1)]
        m = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_ChuteRF", verts, tris, uvs, cols, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_ChuteRF")
        a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        c = a.static_mesh_component
        c.set_static_mesh(m)
        c.set_collision_profile_name("NoCollision")
        c.set_cast_shadow(False)
        a.set_actor_label("Cirque_Chute_rideau")
        a.set_folder_path(DOSSIER + "/Eau")
        # seconde lame, 45 cm devant la premiere, motif decale : de pres l'eau a de l'epaisseur (deux nappes qui glissent
        # l'une devant l'autre) au lieu d'une image plate collee a la roche
        ch = json.load(open(os.path.join(self.d, "depart_chute.json"), encoding="utf-8"))
        nx, ny = ch["normale"]
        verts2 = [V(p_[0] + nx * 45.0, p_[1] + ny * 45.0, p_[2]) for p_ in r["vertices"]]
        uvs2 = [unreal.Vector2D(u + 2.37, v * 1.12 + 7.1) for u, v in r["uvs"]]
        cols2 = [unreal.LinearColor(c_[0], c_[1], c_[2], max(c_[3] * 1.25 - 0.3, 0.0)) for c_ in r["colors"]]
        m2 = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_ChuteRF_2", verts2, tris, uvs2, cols2, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_ChuteRF_2")
        a2 = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        c2 = a2.static_mesh_component
        c2.set_static_mesh(m2)
        c2.set_collision_profile_name("NoCollision")
        c2.set_cast_shadow(False)
        a2.set_actor_label("Cirque_Chute_rideau_2")
        a2.set_folder_path(DOSSIER + "/Eau")
        # troisieme lame, 80 cm derriere : avec une eau translucide, c'est l'empilement des lames qui donne le volume du jet
        verts3 = [V(p_[0] - nx * 80.0, p_[1] - ny * 80.0, p_[2]) for p_ in r["vertices"]]
        uvs3 = [unreal.Vector2D(u * 0.93 + 5.11, v * 0.9 + 3.3) for u, v in r["uvs"]]
        cols3 = [unreal.LinearColor(c_[0], c_[1], c_[2], c_[3] if c_[0] > 0.5 else 0.0) for c_ in r["colors"]]
        m3 = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_ChuteRF_3", verts3, tris, uvs3, cols3, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_ChuteRF_3")
        a3 = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        c3 = a3.static_mesh_component
        c3.set_static_mesh(m3)
        c3.set_collision_profile_name("NoCollision")
        c3.set_cast_shadow(False)
        a3.set_actor_label("Cirque_Chute_rideau_3")
        a3.set_folder_path(DOSSIER + "/Eau")
        self.gerbes(r, ch, mat)

    def gerbes(self, r, ch, mat):
        """Gerbes au pied de la chute (retour de Hugo du 9 dec. : « le pied de l'eau, c'est toujours pas ca ») : la ou le
        rideau entre dans le bassin, l'eau rejaillit. Trois nappes d'eau blanche qui montent du bassin en s'ecartant de la
        paroi (le motif de la chute, defilant vers le haut), dechirees vers le haut : le rideau ne se plante plus net dans
        une eau plate."""
        vs, cs = r["vertices"], r["colors"]
        z0 = vs[-1][2]
        base = [(v, c[3]) for v, c in zip(vs, cs) if abs(v[2] - z0) < 1.0]
        base = [(v, a_) for v, a_ in base if a_ > 0.05]
        if len(base) < 3:
            return
        nx, ny = ch["normale"]
        rnd = random.Random(77)
        verts, uvs, cols, nrms, tris = [], [], [], [], []
        # (avancee au pied (cm), avancee en haut, hauteur, couverture, decalage du motif)
        for k, (d0, d1, h, cov, du) in enumerate(((20.0, 150.0, 260.0, 1.0, 0.0), (60.0, 330.0, 190.0, 0.8, 3.1), (110.0, 520.0, 120.0, 0.6, 6.7))):
            b0 = len(verts)
            rows = 6
            for i, (v, a_) in enumerate(base):
                hh = h * (0.55 + 0.45 * a_) * (0.75 + 0.5 * rnd.random())
                for j in range(rows):
                    t_ = j / (rows - 1.0)
                    av = d0 + (d1 - d0) * (t_ ** 1.6)                      # monte presque droit puis se couche vers le large
                    verts.append(V(v[0] + nx * av, v[1] + ny * av, self.lv + 2.0 + hh * math.sin(t_ * math.pi * 0.5)))
                    uvs.append(unreal.Vector2D(i * 0.5 + du, -(hh * t_) / 100.0 * 2.4 + du))       # v diminue en montant : le motif monte
                    cols.append(unreal.LinearColor(1.0, 0.0, 1.0, cov * a_ * (1.0 - t_) ** 1.3))
                    nrms.append(V(nx, ny, 0.3))
            for i in range(len(base) - 1):
                for j in range(rows - 1):
                    a0 = b0 + i * rows + j
                    a1, a2_, a3 = a0 + 1, a0 + rows, a0 + rows + 1
                    tris += [a0, a2_, a1, a1, a2_, a3]
        m = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_Gerbes", verts, tris, uvs, cols, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_Gerbes")
        a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        c = a.static_mesh_component
        c.set_static_mesh(m)
        c.set_collision_profile_name("NoCollision")
        c.set_cast_shadow(False)
        a.set_actor_label("Cirque_Chute_gerbes")
        a.set_folder_path(DOSSIER + "/Eau")
        self.log("cirque : gerbes au pied de la chute, %d sommets sur %d m de large" % (len(verts), len(base) // 2))
        self.log("cirque : rideau d eau de %d sommets, %d triangles" % (len(verts), len(tris) // 3))

    # ------------------------------------------------------------------ particules d'eau (9 dec.)
    def matiere_particules(self, nom, vie, vitesse, pesanteur, taille, grossit, opacite, etire, teinte):
        """Particules calculees par la matiere (pas de systeme de particules : le script ne sait pas en fabriquer). Chaque
        particule est un carre dont les 4 sommets sont au point de depart ; la matiere le fait voyager (vitesse le long de la
        normale du sommet, pesanteur), le tourne vers la camera, le fait grossir et l'efface. Couleur du sommet : R = phase,
        G = vitesse, B = taille, A = opacite. Eclairee par la scene (noire la nuit)."""
        dst = OUT + "/" + nom
        if eal.does_asset_exist(dst):
            eal.delete_asset(dst)
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(nom, OUT, unreal.Material, unreal.MaterialFactoryNew())
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property("two_sided", True)
        try:
            m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
        except Exception as e:
            self.log("cirque : eclairage des particules %s" % e)
        MP = unreal.MaterialProperty
        Mul, Add, Sub = unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd, unreal.MaterialExpressionSubtract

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

        def un(cls, src_, x, y, o_src="", pin="", **props):
            n = nd(cls, x, y, **props)
            if not mel.connect_material_expressions(src_, o_src, n, pin):
                self.log("cirque : PARTICULES, liaison refusee vers %s (%s)" % (cls.__name__, pin))
            return n

        def c3(x_, y_, z_, x, y):
            return nd(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(x_, y_, z_, 1.0))
        vc = nd(unreal.MaterialExpressionVertexColor, -2200, 0)
        tc = nd(unreal.MaterialExpressionTextureCoordinate, -2200, 600)
        tps = nd(unreal.MaterialExpressionTime, -2200, 300)
        t = un(unreal.MaterialExpressionFrac, op(Add, op(Mul, tps, 1.0 / vie, -2000, 300), op(Mul, vc, 7.0, -2000, 200, "R"), -1850, 260), -1700, 260)
        age = op(Mul, t, vie, -1550, 260)                                         # secondes
        v0 = op(Mul, op(Add, op(Mul, vc, 0.9, -2000, 80, "G"), 0.55, -1850, 80), vitesse * 100.0, -1700, 80)   # cm/s
        dep = op(Mul, nd(unreal.MaterialExpressionVertexNormalWS, -1700, -80), op(Mul, v0, age, -1550, 80), -1400, 0)
        chute = op(Mul, c3(0.0, 0.0, -1.0, -1550, 420), op(Mul, op(Mul, age, age, -1400, 300), 0.5 * pesanteur * 100.0, -1250, 300), -1100, 360)
        tl = op(Mul, op(Mul, op(Add, op(Mul, vc, 0.8, -2000, 720, "B"), 0.6, -1850, 720), taille * 100.0, -1700, 720),
                op(Add, op(Mul, t, grossit, -1550, 800), 1.0, -1400, 800), -1250, 740)
        ux = un(unreal.MaterialExpressionComponentMask, tc, -2000, 560, r=True, g=False, b=False, a=False)
        uy = un(unreal.MaterialExpressionComponentMask, tc, -2000, 640, r=False, g=True, b=False, a=False)
        TS, TT = unreal.MaterialVectorCoordTransformSource, unreal.MaterialVectorCoordTransform
        droite = un(unreal.MaterialExpressionTransform, c3(1.0, 0.0, 0.0, -1700, 950), -1500, 950, "", "",
                    transform_source_type=TS.TRANSFORMSOURCE_VIEW, transform_type=TT.TRANSFORM_WORLD)
        if etire > 1.0:
            haut = c3(0.0, 0.0, etire, -1500, 1080)                              # paquets d'eau etires dans le sens de la chute
        else:
            haut = un(unreal.MaterialExpressionTransform, c3(0.0, 1.0, 0.0, -1700, 1080), -1500, 1080, "", "",
                      transform_source_type=TS.TRANSFORMSOURCE_VIEW, transform_type=TT.TRANSFORM_WORLD)
        coin = op(Add, op(Mul, droite, op(Mul, op(Sub, ux, 0.5, -1850, 560), tl, -1100, 600), -950, 700),
                  op(Mul, haut, op(Mul, op(Sub, 0.5, uy, -1850, 640), tl, -1100, 760), -950, 860), -800, 780)
        mel.connect_material_property(op(Add, op(Add, dep, chute, -950, 200), coin, -650, 400), "", MP.MP_WORLD_POSITION_OFFSET)
        # forme : halo doux, ronge par le motif d'ecume ; nait et meurt en fondu ; rien sous la surface du bassin
        ray = un(unreal.MaterialExpressionLength, op(Sub, tc, nd(unreal.MaterialExpressionConstant2Vector, -2000, 1300, r=0.5, g=0.5), -1850, 1250), -1700, 1250)
        # (pas de noeud Puissance : sa broche ne se reliait pas et donnait des carres pleins, essai part2)
        h1 = un(unreal.MaterialExpressionSaturate, op(Sub, 1.0, op(Mul, ray, 2.0, -1550, 1250), -1400, 1250), -1250, 1250)
        halo = op(Mul, h1, h1, -1100, 1250)
        tex = getattr(self, "_tex", None)
        if tex:
            uvn = op(Add, op(Mul, tc, 0.45, -1850, 1450), op(Mul, vc, 3.7, -1850, 1540, "B"), -1700, 1480)
            tn = nd(unreal.MaterialExpressionTextureSample, -1550, 1480, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
            mel.connect_material_expressions(uvn, "", tn, "UVs")
            halo = op(Mul, halo, op(Add, op(Mul, tn, 0.9, -1400, 1480, "B"), 0.45, -1250, 1480), -950, 1350)
        sinus = un(unreal.MaterialExpressionSine, op(Mul, t, 0.5, -1550, 1700), -1400, 1700, period=1.0)
        fondu = un(unreal.MaterialExpressionSaturate, sinus, -1250, 1700)
        wz = un(unreal.MaterialExpressionComponentMask, nd(unreal.MaterialExpressionWorldPosition, -1700, 1900), -1500, 1900, r=False, g=False, b=True, a=False)
        hors = un(unreal.MaterialExpressionSaturate, op(Mul, op(Sub, wz, self.lv, -1350, 1900), 1.0 / 60.0, -1200, 1900), -1050, 1900)
        o = op(Mul, op(Mul, op(Mul, halo, fondu, -800, 1500), hors, -650, 1600), op(Mul, op(Add, op(Mul, vc, 0.6, -1000, 2050, "A"), 0.4, -850, 2050), opacite, -700, 2050), -500, 1700)
        try:
            # la broche mal nommee ne se reliait pas : le noeud rendait 1 partout, d'ou des carres pleins (essais part2 et part3)
            df = nd(unreal.MaterialExpressionDepthFade, -350, 1700, fade_distance_default=60.0)
            if mel.connect_material_expressions(o, "", df, "Opacity"):
                o = df
            else:
                self.log("cirque : fondu de profondeur des particules non relie")
        except Exception as e:
            self.log("cirque : fondu de profondeur des particules non relie (%s)" % e)
        mel.connect_material_property(o, "", MP.MP_OPACITY)
        mel.connect_material_property(c3(teinte[0], teinte[1], teinte[2], -350, 1400), "", MP.MP_BASE_COLOR)
        mel.connect_material_property(nd(unreal.MaterialExpressionConstant, -350, 1500, r=0.6), "", MP.MP_ROUGHNESS)
        mel.recompile_material(m)
        eal.save_asset(dst)
        return eal.load_asset(dst)

    def particules(self):
        """Couche de particules de la cascade (9 dec., Hugo : « c'est toujours pas ca » ; les jeux posent sur la nappe des
        paquets d'eau qui tombent, des gerbes a l'impact et des nuages d'embruns) : trois maillages de carres animes par
        leur matiere."""
        ch = json.load(open(os.path.join(self.d, "depart_chute.json"), encoding="utf-8"))
        r = ch["rideau"]
        nx, ny = ch["normale"]
        tx, ty = -ny, nx
        pied = ch.get("pied_cm", ch["base_cm"])
        rnd = random.Random(4242)

        def nuage(nom, pts, mat):
            verts, uvs, cols, nrms, tris = [], [], [], [], []
            for (px, py, pz, dx, dy, dz) in pts:
                b0 = len(verts)
                c_ = unreal.LinearColor(rnd.random(), rnd.random(), rnd.random(), rnd.random())
                for u_, v_ in ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)):
                    # carre de 3 cm : un carre de taille nulle est retire a la construction du maillage (essai part1 : rien a l'ecran)
                    verts.append(V(px + (u_ - 0.5) * 3.0, py + (v_ - 0.5) * 3.0, pz))
                    uvs.append(unreal.Vector2D(u_, v_))
                    cols.append(c_)
                    nrms.append(V(dx, dy, dz))
                tris += [b0, b0 + 1, b0 + 2, b0, b0 + 2, b0 + 3]
            sm = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_" + nom, verts, tris, uvs, cols, nrms, mat, False)
            eal.save_asset(OUT + "/SM_Depart_" + nom)
            a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
            c = a.static_mesh_component
            c.set_static_mesh(sm)
            c.set_collision_profile_name("NoCollision")
            c.set_cast_shadow(False)
            c.set_editor_property("bounds_scale", 4.0)                           # les particules voyagent hors du maillage
            a.set_actor_label("Cirque_" + nom)
            a.set_folder_path(DOSSIER + "/Eau")
            return len(pts)

        def direction(elev_min, elev_max, vers_large=0.0):
            az = rnd.uniform(0.0, 2.0 * math.pi)
            el = math.radians(rnd.uniform(elev_min, elev_max))
            dx, dy, dz = math.cos(az) * math.cos(el) + nx * vers_large, math.sin(az) * math.cos(el) + ny * vers_large, math.sin(el)
            n_ = math.sqrt(dx * dx + dy * dy + dz * dz)
            return dx / n_, dy / n_, dz / n_

        def autour(ra, rb, z_cm):
            a_, k_ = rnd.uniform(0.0, 2.0 * math.pi), math.sqrt(rnd.random())
            u_, w_ = math.cos(a_) * k_ * ra, math.sin(a_) * k_ * rb + 60.0
            return pied[0] + tx * u_ + nx * w_, pied[1] + ty * u_ + ny * w_, z_cm
        # 1. embruns : gros nuages clairs qui montent du point de chute et derivent vers le large
        m1 = self.matiere_particules("M_Depart_Embruns", 5.0, 1.6, 0.25, 2.2, 1.8, 0.20, 1.0, (0.82, 0.86, 0.87))
        n1 = nuage("Embruns", [autour(650.0, 380.0, self.lv + 40.0) + direction(15.0, 70.0, 0.5) for _ in range(260)], m1)
        # 2. gerbes : eau blanche projetee vers le haut a l'impact, qui retombe
        m2 = self.matiere_particules("M_Depart_Gerbes", 1.5, 4.2, 9.8, 0.75, 1.4, 0.55, 1.0, (0.90, 0.93, 0.94))
        n2 = nuage("Gerbes", [autour(480.0, 230.0, self.lv + 15.0) + direction(50.0, 88.0, 0.15) for _ in range(320)], m2)
        # 3. paquets d'eau qui tombent devant la nappe, tout le long du jet
        libres = [(v, c) for v, c in zip(r["vertices"], r["colors"]) if c[3] > 0.55 and c[0] > 0.5 and v[2] > self.lv + 1400.0]
        pts = []
        for _ in range(620):
            v, c = rnd.choice(libres)
            av = rnd.uniform(20.0, 130.0)
            sx = rnd.uniform(-45.0, 45.0)
            d_ = (nx * 0.10 + tx * rnd.uniform(-0.03, 0.03), ny * 0.10 + ty * rnd.uniform(-0.03, 0.03), -1.0)
            n_ = math.sqrt(sum(k * k for k in d_))
            pts.append((v[0] + nx * av + tx * sx, v[1] + ny * av + ty * sx, v[2] + rnd.uniform(-25.0, 25.0), d_[0] / n_, d_[1] / n_, d_[2] / n_))
        m3 = self.matiere_particules("M_Depart_Paquets", 1.3, 7.0, 9.8, 0.55, 0.9, 0.42, 3.2, (0.86, 0.90, 0.92))
        n3 = nuage("Paquets", pts, m3) if libres else 0
        self.log("cirque : particules d'eau, %d embruns, %d gerbes, %d paquets qui tombent" % (n1, n2, n3))

    # ------------------------------------------------------------------ embruns
    def embruns(self):
        ps = eal.load_asset(RF + "ParticleSystems/P_Steam_Lit_MOD") if eal.does_asset_exist(RF + "ParticleSystems/P_Steam_Lit_MOD") else None
        n = 0
        for d_, s_, z_m, ech in EMBRUNS:
            if not ps:
                break
            em = ell.spawn_actor_from_class(unreal.Emitter, self.P(d_, s_, z_m * 100.0), rot())
            if not em:
                continue
            pc = em.get_component_by_class(unreal.ParticleSystemComponent)
            pc.set_editor_property("template", ps)
            pc.set_editor_property("auto_activate", True)
            em.set_actor_scale3d(V(ech, ech, ech))
            em.set_actor_label("Cirque_Vapeur_%d" % n)
            em.set_folder_path(DOSSIER + "/Embruns")
            n += 1
        for i, (d_, s_, z_m, rayon_m, dens) in enumerate(BRUMES):
            try:
                fog = ell.spawn_actor_from_class(unreal.LocalFogVolume, self.P(d_, s_, z_m * 100.0), rot())
                fog.set_actor_scale3d(V(rayon_m, rayon_m, rayon_m * 0.6))
                fc = fog.get_component_by_class(unreal.LocalFogVolumeComponent)
                for k, v in (("radial_fog_extinction", dens), ("height_fog_extinction", dens * 0.6), ("height_fog_falloff", 500.0),
                             ("fog_albedo", unreal.LinearColor(0.92, 0.95, 0.95, 1.0))):
                    fc.set_editor_property(k, v)
                fog.set_actor_label("Cirque_Brume_%d" % i)
                fog.set_folder_path(DOSSIER + "/Embruns")
            except Exception as e:
                self.log("cirque : brume impossible %s" % e)
        self.log("cirque : %d vapeurs du pack, %d brumes" % (n, len(BRUMES)))

    # ------------------------------------------------------------------ ilot, gue et premier plan
    def pose(self, path, d_, s_, cap, ech, sous, label, haut_cm=None, enfonce=0.0, tangage=0.0, roulis=0.0, collision=True, ombre=True):
        """Pose un maillage au sol (terrain) en (d, s) ; haut_cm : hauteur voulue du sommet (cm) au lieu de l'echelle."""
        m = self.mesh(path)
        if not m:
            return None
        p = self.P(d_, s_, 0.0)
        g = sol(self.world, p.x, p.y, self.lv)
        if g is None:
            g = self.lv - 300.0
        bb = m.get_bounding_box()
        if haut_cm is not None:
            ech = (haut_cm - g) / max(bb.max.z, 1.0)
        z = g - bb.min.z * ech - enfonce * 100.0
        return self.acteur(m, V(p.x, p.y, z), rot(tangage, cap, roulis), ech, label, sous, collision=collision, ombre=ombre)

    def pose_z(self, path, d_, s_, z_cm, cap, ech, sous, label, tangage=0.0, roulis=0.0, collision=False, ombre=True):
        m = self.mesh(path)
        if not m:
            return None
        return self.acteur(m, self.P(d_, s_, z_cm), rot(tangage, cap, roulis), ech, label, sous, collision=collision, ombre=ombre)

    def trouve(self, nom):
        """Maillage du pack ou des Megascans installes, par son nom (pack) ou son dossier (Megascans)."""
        if not hasattr(self, "_cat"):
            self._cat = {}
            for p in eal.list_assets(RF + "Meshes", recursive=True):
                self._cat.setdefault(p.split(".")[-1], p.split(".")[0])
        if nom in self._cat:
            return self._cat[nom]
        for p in eal.list_assets("/Game/Fab/Megascans/3D/" + nom, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.StaticMesh):
                self._cat[nom] = p.split(".")[0]
                return self._cat[nom]
        self.log("cirque : maillage introuvable " + nom)
        return None

    def ilot(self):
        """Premier plan de la photo : rochers moussus, troncs couches, fougeres et grandes feuilles sur l'ilot du point de vue."""
        n = 0
        vus = set()
        for nom, d_, s_, cap, mode, val, tang, roul, enf in PREMIER_PLAN + CADRE:
            path = self.trouve(nom)
            m = self.mesh(path) if path else None
            if not m:
                continue
            bb = m.get_bounding_box()
            ext = (bb.max.x - bb.min.x, bb.max.y - bb.min.y, bb.max.z - bb.min.z)
            if nom not in vus:
                vus.add(nom)
                self.log("cirque : %s fait %.1f x %.1f x %.1f m (z %.2f..%.2f)" % (nom, ext[0] / 100, ext[1] / 100, ext[2] / 100, bb.min.z / 100, bb.max.z / 100))
            p = self.P(d_, s_, 0.0)
            g = sol(self.world, p.x, p.y, self.lv)
            if g is None:
                g = self.lv - 300.0
            if d_ < 10.0 and abs(s_) > 8.0 and g < self.lv + 4000.0:
                self.log("cirque : %s saute (rebord non trouve a d %.0f s %.0f, sol %.0f cm)" % (nom, d_, s_, g))
                continue
            if mode == "h":                       # hauteur du sommet au-dessus du sol (m)
                ech = val * 100.0 / max(bb.max.z, 1.0)
            elif mode == "L":                     # plus grande longueur (m)
                ech = val * 100.0 / max(ext)
            else:
                ech = val
            roche = "Rock" in nom or "Stone" in nom
            tronc = mode == "L"
            z = g - (bb.min.z * ech if not tronc else 0.0) - enf * 100.0
            self.acteur(m, V(p.x, p.y, z), rot(tang, self.yaw_n + cap, roul), ech, nom.replace("SM_", ""), "PremierPlan", collision=roche or tronc or "Tree" in nom, ombre=True)
            n += 1
        self.log("cirque : %d objets au premier plan (ilot du point de vue)" % n)

    # ------------------------------------------------------------------ plantes des corniches
    def corniche(self):
        """Fougeres, taros, buissons et petits palmiers du pack sur la corniche et les gradins du cirque, fougeres et lierres
        pendus au nez des replats (points de gen_paroi.py). Instances, sans collision."""
        pts = json.load(open(os.path.join(self.d, "depart_chute.json"), encoding="utf-8")).get("corniche") or []
        if self.plan_falaises:                           # les plantes que les falaises scannees recouvrent sont deja retirees
            pts = self.plan_falaises.get("corniche") or pts
        if not pts:
            self.log("cirque : pas de points de corniche (relancer gen_paroi.py)")
            return
        rng = self.rng
        # nom, poids, echelle mini, maxi, profondeur minimale du replat (m)
        sol_ = (("SM_Fern_01", 16, 0.9, 1.6, 0), ("SM_Fern_02", 14, 0.9, 1.7, 0), ("SM_Fern_03", 14, 0.8, 1.4, 0), ("SM_Fern_04", 12, 0.9, 1.6, 0),
                ("SM_HartTongueFern01", 4, 0.5, 0.9, 1.6), ("SM_DrynariaFern01", 5, 0.8, 1.3, 0), ("SM_Taro_01", 4, 0.7, 1.1, 1.8), ("SM_Taro_02", 4, 0.7, 1.1, 1.8),
                ("SM_BroadLeaf_02", 4, 0.6, 1.0, 2.0), ("SM_BroadLeaf_03", 3, 0.6, 1.0, 2.0), ("SM_SmallBush01", 6, 0.8, 1.3, 1.6), ("SM_ThinLeafBush_01", 5, 0.8, 1.3, 1.6),
                ("SM_Galanga_01", 3, 0.7, 1.1, 2.0), ("SM_Heliconia01", 2, 0.6, 0.9, 2.5), ("SM_SmallPalm_01", 2, 0.7, 1.0, 3.0), ("SM_SmallPalm_03", 2, 0.7, 1.0, 3.0),
                ("SM_FanPalm01", 1, 0.6, 0.9, 3.0), ("SM_ForestSmallTreeA_02", 1, 0.5, 0.8, 3.5))
        # les lierres du pack sont des brins de 4 a 5 m : poses par touffes de plusieurs brins cote a cote (rideaux)
        IVY = ("SM_Ivy_A_01", "SM_Ivy_A_02", "SM_Ivy_A_03", "SM_Ivy_A_04", "SM_Ivy_B_01", "SM_Ivy_B_02", "SM_Ivy_B_03", "SM_Ivy_B_04")
        pend = (("SM_Fern_01_L_Hanging", 5, 0.9, 1.5, 0), ("SM_DrynariaFern_Hanging01", 5, 0.9, 1.5, 0), ("IVY", 9, 0.7, 1.3, 0))
        # rebord du cirque (profondeur 9 dans les points) : buissons, palmiers nains et petits arbres, la foret deborde
        bord = (("SM_SmallBush01", 6, 1.2, 1.9, 0), ("SM_ThinLeafBush_01", 5, 1.2, 1.9, 0), ("SM_ForestSmallTreeA_02", 4, 0.8, 1.3, 0), ("SM_SmallPalm_01", 2, 0.9, 1.3, 0),
                ("SM_FanPalm01", 2, 0.8, 1.2, 0), ("SM_Heliconia01", 2, 0.8, 1.2, 0), ("SM_Fern_03", 4, 1.2, 1.8, 0), ("SM_BroadLeaf_02", 3, 0.8, 1.2, 0))
        pend_bord = (("IVY", 12, 1.1, 2.0, 0), ("SM_Fern_01_L_Hanging", 3, 1.1, 1.7, 0), ("SM_DrynariaFern_Hanging01", 3, 1.1, 1.7, 0))
        for nom_ in ("SM_Ivy_A_01", "SM_Ivy_B_02", "SM_Fern_01_L_Hanging", "SM_DrynariaFern_Hanging01"):
            p_ = self.trouve(nom_)
            m_ = self.mesh(p_) if p_ else None
            if m_:
                b_ = m_.get_bounding_box()
                self.log("cirque : %s fait %.1f x %.1f x %.1f m (z %.2f..%.2f)" % (nom_, (b_.max.x - b_.min.x) / 100, (b_.max.y - b_.min.y) / 100, (b_.max.z - b_.min.z) / 100, b_.min.z / 100, b_.max.z / 100))
        lots = {}

        def choix(table, dep):
            ok = [t for t in table if dep >= t[4]]
            tot = sum(t[1] for t in ok)
            x = rng.uniform(0.0, tot)
            for t in ok:
                x -= t[1]
                if x <= 0.0:
                    return t
            return ok[-1]
        n = [0, 0]
        for x, y, z, yaw, kind, dep in pts:
            riche = dep >= 8.5
            nom, _w, e0, e1, _d = choix((pend_bord if riche else pend) if int(kind) == 1 else (bord if riche else sol_), dep)
            if nom == "IVY":
                tx, ty = -math.sin(math.radians(yaw)), math.cos(math.radians(yaw))
                for _k in range(rng.randint(4, 7) if riche else rng.randint(2, 4)):
                    pi_ = self.trouve(rng.choice(IVY))
                    mi_ = self.mesh(pi_) if pi_ else None
                    if not mi_:
                        continue
                    o_, e_ = rng.uniform(-1.1, 1.1) * 100.0, rng.uniform(e0, e1)
                    lots.setdefault(pi_, (mi_, []))[1].append(unreal.Transform(V(x + tx * o_, y + ty * o_, z + rng.uniform(-20.0, 25.0)),
                                                                                  rot(0.0, yaw + rng.uniform(-35.0, 35.0), 0.0), V(e_, e_, e_)))
                n[1] += 1
                continue
            path = self.trouve(nom)
            m = self.mesh(path) if path else None
            if not m:
                continue
            ech = rng.uniform(e0, e1)
            bb = m.get_bounding_box()
            if int(kind) == 1:
                loc, r_ = V(x, y, z - bb.max.z * ech * 0.25), rot(0.0, yaw + rng.uniform(-35.0, 35.0), 0.0)
            else:
                loc, r_ = V(x, y, z - bb.min.z * ech - 8.0), rot(rng.uniform(-6.0, 6.0), rng.uniform(0.0, 360.0), rng.uniform(-6.0, 6.0))
            lots.setdefault(path, (m, []))[1].append(unreal.Transform(loc, r_, V(ech, ech, ech)))
            n[int(kind)] += 1
        for path, (m, ts) in lots.items():
            a = unreal.SelvaEditorTools.spawn_instanced_mesh_actor(self.world, m, ts, "Cirque_Corniche_" + m.get_name(), DOSSIER + "/Corniche", 0, 30000, True, False)
            self.assombrir(a, m)
        self.log("cirque : %d plantes sur les replats, %d pendues (%d sortes)" % (n[0], n[1], len(lots)))

    # ------------------------------------------------------------------ falaises scannees
    def falaises(self):
        """Falaises scannees (Megascans gratuits, gres lite) assemblees sur le haut du cirque : poses calculees hors du moteur
        par gen_falaises_cirque.py (assises qui se chevauchent, strates a plat, bords enfouis)."""
        if not self.plan_falaises:
            self.log("cirque : pas de falaises scannees (paroi continue seule)")
            return
        n = 0
        for q in self.plan_falaises["poses"]:
            path = self.trouve(q["nom"])
            m = self.mesh(path) if path else None
            if not m:
                continue
            a = self.acteur(m, V(q["x"], q["y"], q["z"]), rot(0.0, q["cap"], 0.0), V(*q["ech"]), "Falaise_" + q["nom"].split("_")[-1], "Falaises",
                            collision=True, ombre=True, mat=self.matiere_falaise(m, int(q.get("teinte", 0))))
            n += 1
        self.log("cirque : %d falaises scannees posees" % n)
        self.fond()
        self.lianes()

    def fond(self):
        """Roche de fond entre les pieces (gen_falaises_cirque.fond_roche) : la meme roche que les falaises, pour qu'aucune
        piece ne paraisse posee dans le vide. Deux maillages : haut (gres clair) et bas (roche sombre et humide)."""
        path = self.trouve("Desert_Western_Cliff_Layered_XL_05_vcepaakga")
        src = self.mesh(path) if path else None
        for f in (self.plan_falaises or {}).get("fond") or []:
            if not f.get("vertices") or not src:
                continue
            nom = "SM_Depart_FondRoche_" + ("bas" if f["bas"] else "haut")
            verts = [V(*p_) for p_ in f["vertices"]]
            uvs = [unreal.Vector2D(u, v) for u, v in f["uvs"]]
            nrms = [V(*n_) for n_ in f["normals"]]
            cols = [unreal.LinearColor(1.0, 1.0, 1.0, 1.0)] * len(verts)
            m = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, nom, verts, f["triangles"], uvs, cols, nrms, self.matiere_falaise(src, int(f["bas"])), False)
            eal.save_asset(OUT + "/" + nom)
            a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
            c = a.static_mesh_component
            c.set_static_mesh(m)
            c.set_collision_profile_name("NoCollision")
            c.set_cast_shadow(True)
            a.set_actor_label("Cirque_FondRoche_" + ("bas" if f["bas"] else "haut"))
            a.set_folder_path(DOSSIER + "/Falaises")
            self.log("cirque : roche de fond %s, %d sommets" % ("basse" if f["bas"] else "haute", len(verts)))

    def matiere_falaise(self, m, bas=0):
        """Copie de la matiere du scan, un peu desaturee et tiree vers le chamois : le gres de la photo est beige raye
        d'ocre, pas orange vif ; la meme teinte sur toutes les pieces les fond entre elles et avec la paroi continue."""
        src = m.get_material(0)
        if not src or not isinstance(src, unreal.MaterialInstanceConstant):
            return None
        name = "MI_Depart_Falaise_" + src.get_name().split("_")[-1] + ("_bas" if bas else "")
        sat_, lum_, teinte_ = (FALAISE_BAS if bas else (FALAISE_SAT, FALAISE_LUM, FALAISE_TEINTE))
        if not hasattr(self, "_mif"):
            self._mif = {}
        if name in self._mif:
            return self._mif[name]
        if eal.does_asset_exist(OUT + "/" + name):
            eal.delete_asset(OUT + "/" + name)
        mi = unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(name, OUT, src)
        mel.set_material_instance_scalar_parameter_value(mi, "Saturation", sat_)
        mel.set_material_instance_scalar_parameter_value(mi, "Brightness", lum_)
        mel.set_material_instance_vector_parameter_value(mi, "BaseColor Tint", unreal.LinearColor(*teinte_))
        mel.update_material_instance(mi)
        eal.save_asset(OUT + "/" + name)
        self._mif[name] = mi
        return mi

    def lianes(self):
        """Lianes et racines pendues devant les falaises scannees (gen_falaises_cirque.py), meme matiere que celles de la paroi."""
        L = (self.plan_falaises or {}).get("lianes") or {}
        if not L.get("vertices"):
            return
        path = self.trouve("Long_Liana_Stem_wdoicd0")
        src = self.mesh(path) if path else None
        mat = src.get_material(0) if src else None
        verts = [V(*p_) for p_ in L["vertices"]]
        uvs = [unreal.Vector2D(u, v) for u, v in L["uvs"]]
        nrms = [V(*n_) for n_ in L["normals"]]
        cols = [unreal.LinearColor(1.0, 1.0, 1.0, 1.0)] * len(verts)
        m = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_LianesCirque", verts, L["triangles"], uvs, cols, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_LianesCirque")
        a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        c = a.static_mesh_component
        c.set_static_mesh(m)
        c.set_collision_profile_name("NoCollision")
        c.set_cast_shadow(True)
        a.set_actor_label("Cirque_Lianes")
        a.set_folder_path(DOSSIER + "/Falaises")
        self.log("cirque : lianes pendues devant les falaises, %d sommets" % len(verts))

    def matiere_ecume(self):
        """Ecume a plat sur l'eau : deux nappes de paquets blancs croisees (une tournee d'un quart de tour) qui glissent
        lentement l'une sur l'autre, rongees vers le bord (alpha des sommets). Eclairee par la scene (sombre la nuit)."""
        dst = OUT + "/M_Depart_Ecume"
        if eal.does_asset_exist(dst):
            eal.delete_asset(dst)
        tex = getattr(self, "_tex", None) or self.texture_filets()
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Depart_Ecume", OUT, unreal.Material, unreal.MaterialFactoryNew())
        m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property("two_sided", True)
        try:
            m.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
        except Exception as e:
            self.log("cirque : eclairage translucide %s" % e)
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
        Mul, Add, Sub = unreal.MaterialExpressionMultiply, unreal.MaterialExpressionAdd, unreal.MaterialExpressionSubtract
        tc = nd(unreal.MaterialExpressionTextureCoordinate, -1500, 0)
        vc = nd(unreal.MaterialExpressionVertexColor, -1500, 500)
        smp = []
        for i, (lu, lv_, sx, sy, swap) in enumerate(((5.0, 9.0, 0.012, 0.020, False), (7.0, 12.0, -0.016, 0.010, True))):
            src = tc
            if swap:                                    # quart de tour : (u, v) -> (v, u)
                mu = nd(unreal.MaterialExpressionComponentMask, -1400, 250, r=True, g=False, b=False, a=False)
                mv = nd(unreal.MaterialExpressionComponentMask, -1400, 330, r=False, g=True, b=False, a=False)
                mel.connect_material_expressions(tc, "", mu, "")
                mel.connect_material_expressions(tc, "", mv, "")
                ap = nd(unreal.MaterialExpressionAppendVector, -1300, 280)
                mel.connect_material_expressions(mv, "", ap, "A")
                mel.connect_material_expressions(mu, "", ap, "B")
                src = ap
            mul = op(Mul, src, nd(unreal.MaterialExpressionConstant2Vector, -1250, i * 220 + 90, r=1.0 / lu, g=1.0 / lv_), -1150, i * 220)
            pan = nd(unreal.MaterialExpressionPanner, -1000, i * 220, speed_x=sx, speed_y=sy)
            mel.connect_material_expressions(mul, "", pan, "Coordinate")
            t = nd(unreal.MaterialExpressionTextureSample, -850, i * 220, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
            mel.connect_material_expressions(pan, "", t, "UVs")
            smp.append(t)
        pat = op(Add, op(Mul, smp[0], 0.6, -650, 0, "B"), op(Mul, smp[1], 0.6, -650, 220, "B"), -500, 100)
        inv = nd(unreal.MaterialExpressionOneMinus, -500, 500)
        mel.connect_material_expressions(vc, "A", inv, "")
        o1 = op(Sub, op(Add, pat, 0.25, -350, 100), op(Mul, inv, 1.25, -350, 500), -200, 250)
        o2 = nd(unreal.MaterialExpressionSaturate, 50, 250)
        mel.connect_material_expressions(op(Mul, o1, 2.4, -80, 250), "", o2, "")
        o3 = op(Mul, op(Mul, o2, 0.92, 180, 250), vc, 300, 300, "", "A")
        mel.connect_material_property(o3, "", MP.MP_OPACITY)
        col = nd(unreal.MaterialExpressionConstant3Vector, -100, -200, constant=unreal.LinearColor(0.90, 0.94, 0.95, 1.0))
        mel.connect_material_property(col, "", MP.MP_BASE_COLOR)
        mel.connect_material_property(nd(unreal.MaterialExpressionConstant, 80, 0, r=0.5), "", MP.MP_ROUGHNESS)
        mel.recompile_material(m)
        eal.save_asset(dst)
        return eal.load_asset(dst)

    def ecume(self):
        """Ecume au pied de la chute : nappe blanche posee sur l'eau, qui s'etale du point de chute vers le large (le motif
        des voiles defile du centre vers le bord) et s'efface a 9 m."""
        mat = self.matiere_ecume()
        c0 = self.P(4.3, 0.2, 0.0)                      # 9 dec. : le jet entre dans le bassin 3 m plus loin de la roche
        nseg, radii = 48, (0.3, 1.2, 2.5, 4.0, 6.0, 8.0, 10.5, 13.0, 15.5, 18.0)
        cov = (0.9, 1.0, 0.95, 0.8, 0.62, 0.45, 0.3, 0.17, 0.07, 0.0)
        nx, ny = self.N
        a0 = math.atan2(-ny, -nx)                       # la couture des UV est tournee vers la paroi (cachee par la chute)
        verts, uvs, cols, nrms, tris = [], [], [], [], []
        for i, r_m in enumerate(radii):
            for k in range(nseg + 1):
                a = a0 + 2.0 * math.pi * k / nseg
                ca, sa = math.cos(a), math.sin(a)
                # moitie cote paroi rabotee : l'ecume ne rentre pas dans la roche
                back = max(0.0, ca * (-nx) + sa * (-ny))
                rr_ = r_m * (1.0 - 0.72 * back)
                wob = 1.0 + 0.16 * math.sin(3.0 * a + 1.3) + 0.09 * math.sin(7.0 * a + 0.4)
                verts.append(V(c0.x + ca * rr_ * wob * 100.0, c0.y + sa * rr_ * wob * 100.0, self.lv + 8.0))
                uvs.append(unreal.Vector2D(ca * rr_ * wob, sa * rr_ * wob))          # metres, a plat sur l'eau
                cols.append(unreal.LinearColor(0.0, 0.0, 0.0, cov[i]))
                nrms.append(V(0, 0, 1))
        for i in range(len(radii) - 1):
            for k in range(nseg):
                a, b = i * (nseg + 1) + k, i * (nseg + 1) + k + 1
                c, e = a + nseg + 1, b + nseg + 1
                tris += [a, b, c, b, e, c]          # face vers le haut (a l'envers, l'ecume sortait noire)
        m = unreal.SelvaEditorTools.create_static_mesh_asset(OUT, "SM_Depart_Ecume", verts, tris, uvs, cols, nrms, mat, False)
        eal.save_asset(OUT + "/SM_Depart_Ecume")
        a = ell.spawn_actor_from_class(unreal.StaticMeshActor, V(0, 0, 0), rot())
        cc = a.static_mesh_component
        cc.set_static_mesh(m)
        cc.set_collision_profile_name("NoCollision")
        cc.set_cast_shadow(False)
        a.set_actor_label("Cirque_Ecume")
        a.set_folder_path(DOSSIER + "/Eau")
        self.log("cirque : ecume au pied de la chute (%d sommets)" % len(verts))

    def poser(self):
        p_ = os.path.join(self.d, "depart_falaises.json")
        self.plan_falaises = json.load(open(p_, encoding="utf-8")) if (AVEC_FALAISES and os.path.exists(p_)) else None
        self.falaises()
        self.eau()
        self.chute()
        self.ecume()
        self.particules()
        self.embruns()
        self.ilot()
        self.corniche()


# ---------------------------------------------------------------------- reglages (a ajuster capture apres capture)
# falaises scannees sur le haut du cirque (SELVA_CIRQUE_FALAISES=0 : paroi continue seule, pour comparer)
AVEC_FALAISES = os.environ.get("SELVA_CIRQUE_FALAISES", "1") != "0"
# teinte commune des falaises scannees : saturation, luminosite, teinte de la couleur de base
FALAISE_SAT, FALAISE_LUM, FALAISE_TEINTE = 0.70, 1.0, (0.95, 1.01, 1.06, 1.0)      # gres beige de la photo, pas orange
# bas du cirque : meme roche, sombre et mouillee (un peu verdie)
FALAISE_BAS = (0.60, 0.50, (0.93, 1.0, 0.92, 1.0))
FEUILLE_LUM, FEUILLE_TRANS = 0.62, 0.6          # feuillage des plantes de la paroi : plus sombre que le pack
EAU_COULEUR = (0.032, 0.100, 0.094, 1.0)          # vert turquoise de la photo (le lac du pack : 0.016, 0.024, 0.019)
CHUTE_COULEUR = (0.93, 0.97, 1.0, 1.0)
# l'ecume du pack ne se montre que loin de ce qu'il y a derriere (FoamDistance 500 cm) : contre la paroi la nappe restait
# grise et transparente. Ecume partout (20 cm), couleur pleine, bord fondu sur 25 cm au contact de la roche.
CHUTE_SCAL = {"FoamDistance": 20.0, "FoamScalar": 4.0, "DepthContribution_1": 1.0, "FadeDistance_1": 25.0}
CHUTE_ESSAIS = {}
# nom, d (m devant le pied), s (m de cote), z du haut (m), hauteur de chute (m), portee vers l'avant (m), largeur (m)
CHUTE_ETAGES = (
    ("haute", -12.3, 0.0, 59.7, 30.6, 4.6, 5.0),
    ("filet_gauche", -12.0, -4.4, 59.4, 30.0, 3.3, 1.3),
    ("milieu", -8.3, 0.3, 29.6, 11.0, 4.4, 8.0),
    ("basse", -4.2, -0.3, 19.0, 9.9, 4.7, 10.5),
    ("cote_gauche_1", -7.5, -6.8, 27.8, 8.3, 3.2, 2.2),
    ("cote_gauche_2", -4.6, -8.2, 19.6, 10.3, 4.2, 2.6),
    ("cote_droit_1", -7.0, 6.6, 26.8, 9.2, 3.2, 2.0),
    ("cote_droit_2", -4.0, 7.8, 17.6, 8.4, 3.6, 2.4),
)
# d, s, z (m), echelle
EMBRUNS_OLD = ((-5.6, 0.0, 28.6, 2.6), (-3.2, 0.0, 20.0, 3.0), (1.0, -3.0, 10.0, 4.0), (1.5, 3.0, 10.0, 4.0), (4.0, 0.0, 10.5, 4.5), (6.5, -5.0, 10.0, 3.5),
           (6.5, 5.0, 10.0, 3.5), (9.0, 0.0, 10.0, 4.0))
# 9 dec. : les vapeurs du pack sortent en fumee noire a l'ombre devant la brume claire : retirees, la brume suffit
EMBRUNS = ()
# d, s, z (m), rayon (m), densite
# 9 dec. : densites divisees par deux (le matin, soleil dans le cirque, la brume eblouissait tout le pied de la chute)
# le dernier : voile leger en haut du cirque, ou les rayons du soleil qui passent entre les arbres du rebord deviennent visibles
BRUMES = ((6.5, 0.5, 11.5, 8.5, 0.085), (3.0, 0.0, 13.0, 11.0, 0.014), (-4.5, 0.0, 28.0, 7.0, 0.02), (6.0, 0.0, 50.0, 24.0, 0.014))
# Premier plan (vu de l'ilot en (46, 1.5), la chute droit devant ; s positif = gauche de l'image) :
# maillage, d, s, cap (deg, 0 = vers le bassin), mode (h sommet a val m du sol, L longueur val m, e echelle val), tangage, roulis, enfonce (m)
PREMIER_PLAN = (
    ("SM_Rock01_Moss", 42.6, 3.4, 20.0, "h", 1.05, 0.0, 0.0, 0.15),
    ("SM_Rock01_Wet", 40.6, 6.6, 140.0, "h", 0.8, 0.0, 0.0, 0.15),
    ("SM_Stone01_Moss", 43.6, 0.3, 70.0, "h", 0.45, 0.0, 0.0, 0.05),
    ("SM_Rock01_Moss", 41.4, -3.6, 250.0, "h", 0.95, 0.0, 0.0, 0.15),
    ("SM_RockGroup01_B", 40.4, -6.2, 0.0, "h", 0.7, 0.0, 0.0, 0.1),
    ("SM_SmallStones01", 44.2, 2.2, 30.0, "e", 1.0, 0.0, 0.0, 0.0),
    ("SM_SmallStones02", 43.2, -1.6, 200.0, "e", 1.0, 0.0, 0.0, 0.0),
    ("Mossy_Wooden_Log_rhfdj", 42.4, -1.2, 78.0, "L", 5.5, 0.0, 0.0, -0.18),
    ("Wooden_Log_riqga", 43.6, 5.6, 120.0, "L", 4.2, 0.0, 0.0, -0.15),
    ("SM_BananaTree_S_01", 45.7, 4.4, 0.0, "e", 1.0, 0.0, 0.0, 0.1),
    ("SM_Taro_02", 44.9, 3.5, 40.0, "e", 1.2, 0.0, 0.0, 0.0),
    ("SM_BroadLeaf_02", 45.3, 5.3, 200.0, "e", 1.1, 0.0, 0.0, 0.0),
    ("SM_Fern_03", 43.4, 5.0, 10.0, "e", 1.1, 0.0, 0.0, 0.0),
    ("SM_Fern_01", 46.9, 5.3, 130.0, "e", 1.2, 0.0, 0.0, 0.0),
    ("SM_Galanga_01", 47.3, 3.9, 250.0, "e", 1.1, 0.0, 0.0, 0.0),
    ("SM_Fern_02", 45.0, -2.8, 0.0, "e", 1.2, 0.0, 0.0, 0.0),
    ("SM_Fern_01", 46.2, -3.6, 90.0, "e", 1.3, 0.0, 0.0, 0.0),
    ("SM_Fern_04", 44.0, -4.4, 180.0, "e", 1.1, 0.0, 0.0, 0.0),
    ("SM_HartTongueFern01", 43.3, -2.4, 300.0, "e", 1.0, 0.0, 0.0, 0.0),
    ("SM_Fern_03", 47.6, -2.4, 230.0, "e", 1.3, 0.0, 0.0, 0.0),
    ("SM_Taro_01", 47.8, -4.2, 60.0, "e", 1.1, 0.0, 0.0, 0.0),
)

# cadre de feuillage de la photo : quelques arbres a lianes sur les deux greves, au pied de la paroi basse (ils entrent par
# les bords de l'image depuis l'ilot), hauteur en metres. Arbres de decor (acteurs), pas des instances de la foret.
CADRE = (
    ("SM_MahoganyTree02_Vines", 27.0, 27.5, 30.0, "h", 26.0, 0.0, 0.0, 0.4),
    ("SM_ForestTree_M_02_Vines", 38.0, 30.5, 200.0, "h", 21.0, 0.0, 0.0, 0.4),
    ("SM_BananaTree_L_Vines_01", 30.5, 30.0, 80.0, "h", 6.5, 0.0, 0.0, 0.2),
    ("SM_FernTree02", 41.5, 26.0, 0.0, "h", 5.0, 0.0, 0.0, 0.2),
    ("SM_MahoganyTree02_Vines", 26.0, -27.5, 120.0, "h", 24.0, 0.0, 0.0, 0.4),
    ("SM_ForestTree_M_02_Vines", 33.0, -33.0, 300.0, "h", 22.0, 0.0, 0.0, 0.4),
    ("SM_FernTree01", 30.0, -22.5, 0.0, "h", 5.5, 0.0, 0.0, 0.2),
    ("SM_BananaTree_L_Vines_01", 23.0, -23.0, 250.0, "h", 6.0, 0.0, 0.0, 0.2),
    # canopee du rebord (photo : la jungle deborde au-dessus de la paroi, le ciel ne se voit qu'au-dessus de la chute)
    ("SM_ForestTree_M_02_Vines", -21.0, 11.0, 40.0, "h", 17.0, 0.0, 0.0, 0.5),
    ("SM_EbonyTreeVines01", -22.0, 24.0, 150.0, "h", 18.0, 0.0, 0.0, 0.5),
    ("SM_ForestTreeCanopyVines_01", -12.0, 36.0, 0.0, "h", 20.0, 0.0, 0.0, 0.5),
    ("SM_EbonyTreeVines01", 4.0, 46.0, 220.0, "h", 17.0, 0.0, 0.0, 0.5),
    ("SM_ForestTree_M_02_Vines", -21.0, -12.0, 300.0, "h", 16.0, 0.0, 0.0, 0.5),
    ("SM_EbonyTreeVines01", -21.0, -26.0, 60.0, "h", 19.0, 0.0, 0.0, 0.5),
    ("SM_ForestTreeCanopyVines_01", -10.0, -38.0, 100.0, "h", 20.0, 0.0, 0.0, 0.5),
    ("SM_ForestTree_M_02_Vines", 5.0, -47.0, 180.0, "h", 17.0, 0.0, 0.0, 0.5),
)


def poser(d, world, log):
    c = Cirque(d, world, log)
    c.poser()
    return c
