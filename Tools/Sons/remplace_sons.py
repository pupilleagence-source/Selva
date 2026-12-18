# Selva - remplace des sons de synthese par des enregistrements CC0 (Freesound, Kenney).
#   python -I Tools/Sons/gen_sons.py          (sons de synthese + manifeste)
#   python -I Tools/Sons/fetch_freesound.py   (telechargements Freesound CC0)
#   python -I Tools/Sons/remplace_sons.py     (ce script : decoupe, boucle, normalise, met a jour le manifeste)
# Les archives Kenney (CC0) sont attendues dans SourceAudio/Telechargements/Kenney (RPGsounds_Kenney.zip,
# kenney_interfaceSounds.zip, miroirs OpenGameArt). Les cles non citees ici restent en synthese (provisoires).
import json
import os
import subprocess
import sys
import tempfile
import wave
import zipfile

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MAN = os.path.join(ROOT, "Tools", "Sons", "manifest.json")
OUT = os.path.join(ROOT, "SourceAudio", "Sons")
FS = os.path.join(ROOT, "SourceAudio", "Telechargements", "Freesound")
KEN = os.path.join(ROOT, "SourceAudio", "Telechargements", "Kenney")
KZIP = {"rpg": "RPGsounds_Kenney.zip", "ui": "kenney_interfaceSounds.zip", "imp": "kenney_impact-sounds.zip", "jin": "kenney_music-jingles.zip"}
KPAGE = {"rpg": "https://opengameart.org/content/50-rpg-sound-effects", "ui": "https://opengameart.org/content/interface-sounds",
         "imp": "https://kenney.nl/assets/impact-sounds", "jin": "https://kenney.nl/assets/music-jingles"}
# Archives gratuites Sonniss #GameAudioGDC (fichiers choisis extraits par sonniss.py) : licence
# https://sonniss.com/gdc-bundle-license/ (jeu commercial, sans attribution, pas de diffusion des sons seuls).
SON = os.path.join(ROOT, "SourceAudio", "Telechargements", "Sonniss")
SON_LABEL = "Sonniss #GameAudioGDC (gratuit, licence Sonniss GDC Bundle) : %s"

# cle -> liste de (source, reference, mode, parametre)
#   source : "fs" (id Freesound), "rpg"/"ui" (nom dans l'archive Kenney) ou "rfp" (wav extrait du Rain Forest Pack
#            par extrait_rainforest.py)
#   mode : "lit" (lit d'ambiance STEREO : (secondes, debut en s)), "boucle" (mono 3D : secondes ou (secondes, debut)),
#          "coupe" (duree max), "tranches" (nombre, duree max[, debut, fin, passe-haut Hz]),
#          "sable", "sniper", "chute" (sons composes, voir plus bas)
# Passe du 8 decembre (reference : cartes de demo du Rain Forest Pack) : lits stereo longs (60 a 150 s) au lieu de
# boucles mono de 30 a 60 s, fenetres choisies sans parasites (pluie : pas de radio), rivieres du Rain Forest Pack,
# one-shots d'oiseaux, grenouilles, craquements et singes lointains pris dans de vrais enregistrements.
R = {
    "Amb.JungleJour": [("fs", 737513, "lit", (150, 20))],
    "Amb.JungleNuit": [("fs", 868987, "lit", (150, 60))],
    "Amb.PluieLegere": [("fs", 523391, "lit", (60, 3))],
    # 673957 : 0 a 120 s sans la radio du camp (pics tonals vers 140 s et 236-252 s).
    "Amb.PluieForte": [("fs", 673957, "lit", (110, 4))],
    # Sous un abri : pluie sur une petite tente, la bache juste au-dessus de la tete.
    "Amb.PluieAbri": [("fs", 592996, "lit", (60, 3))],
    "Amb.Vent": [("fs", 669113, "lit", (54, 45))],
    "Amb.Mer": [("fs", 868988, "lit", (120, 30))],
    "Amb.Riviere": [("rfp", "A_Stream_Forest", "boucle", 15.5), ("fs", 721616, "boucle", 40)],
    "Amb.Rapides": [("rfp", "A_JungleSmallRapids", "boucle", 28.5)],
    "Amb.Cascade": [("fs", 468241, "boucle", 40)],
    "Amb.Feu": [("fs", 868895, "boucle", 30)],
    "Amb.OiseauJour": [("fs", 737513, "tranches", (10, 3.0, 0, 208, 1500))],
    "Amb.Grenouille": [("fs", 868987, "tranches", (8, 1.5, 0, 360, 600))],
    "Amb.Craquement": [("fs", 670300, "tranches", (6, 0.7, 0, 5.5, 300))],
    "Amb.SingeLointain": [("fs", 812933, "tranches", (3, 9.0))],
    "Cuisson": [("fs", 593182, "boucle", 20)],
    "Animal.Ara": [("fs", 504988, "tranches", (4, 2.5)), ("fs", 535815, "tranches", (2, 2.5))],
    "Animal.Toucan": [("fs", 845715, "tranches", (3, 2.5))],
    "Animal.Monkey.Idle": [("fs", 812933, "tranches", (2, 9.0))],
    "Animal.OiseauNuit": [("fs", 735744, "tranches", (3, 3.0))],
    "Arbre.Hache": [("fs", 536736, "coupe", 1.0), ("fs", 537434, "coupe", 1.0), ("fs", 386224, "coupe", 1.0), ("rpg", "chop", "coupe", 1.0)],
    "Arbre.Chute": [("fs", 670300, "chute", 2)],
    "Arbre.Craque": [("rpg", "creak1", "coupe", 3.0), ("rpg", "creak2", "coupe", 3.0), ("rpg", "creak3", "coupe", 3.0)],
    "Pas.Herbe": [("fs", 343696, "tranches", (8, 0.35)), ("fs", 505139, "coupe", 0.35)],
    "Pas.Terre": [("fs", 545511, "tranches", (8, 0.35))],
    "Pas.Roche": [("fs", 609173, "tranches", (8, 0.35))],
    "Pas.Boue": [("fs", 730197, "tranches", (8, 0.5))],
    "Pas.Eau": [("fs", 861370, "tranches", (8, 0.6))],
    "Pas.Sable": [("fs", 543699, "sable", 10)],
    "Pas.Bois": [("rpg", "footstep0%d" % i, "coupe", 0.4) for i in range(10)],
    "M4.Tir": [("fs", 855655, "coupe", 1.2)],
    # Tir de precision : le claquement du fusil d'assaut, plus grave, et la queue d'un tir lointain.
    "Sniper.Tir": [("fs", 855655, "sniper", 541164)],
    "Arme.Queue": [("fs", 541164, "coupe", 3.0)],
    "Arme.Vide": [("rpg", "metalClick", "coupe", 0.5)],
    "Arme.Recharge": [("rpg", "metalLatch", "coupe", 1.0)],
    "Boire": [("fs", 528182, "coupe", 2.5)],
    "Manger": [("fs", 718593, "coupe", 1.2)],
    "Feu.Allume": [("fs", 256799, "coupe", 2.0)],
    "Objet.Ramasse": [("rpg", "handleSmallLeather", "coupe", 1.0), ("rpg", "handleSmallLeather2", "coupe", 1.0), ("rpg", "dropLeather", "coupe", 1.0)],
    "Sac.Ouvre": [("rpg", "cloth1", "coupe", 1.0), ("rpg", "cloth2", "coupe", 1.0), ("rpg", "clothBelt", "coupe", 1.0)],
    "Sac.Ferme": [("rpg", "cloth3", "coupe", 1.0), ("rpg", "cloth4", "coupe", 1.0), ("rpg", "clothBelt2", "coupe", 1.0)],
    "UI.Clic": [("ui", "click_00%d" % i, "coupe", 0.5) for i in range(1, 6)],
    "UI.Survol": [("ui", n, "coupe", 0.4) for n in ("tick_001", "tick_002", "tick_004")],
    "UI.Ouvre": [("ui", "open_00%d" % i, "coupe", 0.8) for i in range(1, 5)],
    "UI.Refus": [("ui", "error_00%d" % i, "coupe", 0.8) for i in range(1, 4)],
    "UI.Carte": [("rpg", "bookFlip%d" % i, "coupe", 1.0) for i in range(1, 4)],
}

# --- Passe du 8 decembre au soir : plus aucun son de synthese (Hugo). Sources : Sonniss GDC (« son »), Freesound CC0
# (« fs »), Kenney CC0 (« imp » impacts, « jin » jingles, « rpg »). Pas : un fichier par pas (pas enregistres un par un).
R.update({
    "Pas.Herbe": [("son", "SDGS_113", "coupe", 0.6), ("son", "SDGS_14 ", "coupe", 0.6), ("son", "SDGS_186", "coupe", 0.6),
                  ("son", "grass 3 single step", "coupe", 0.6), ("fs", 488074, "coupe", 0.5), ("fs", 421135, "coupe", 0.5),
                  ("fs", 487858, "coupe", 0.5), ("fs", 390760, "coupe", 0.5), ("fs", 842187, "coupe", 0.5), ("fs", 517143, "coupe", 0.5)],
    "Pas.Terre": [("son", "Single_Step_Footstep_19", "coupe", 0.6), ("son", "Single_Step_Footstep_46", "coupe", 0.6),
                  ("son", "Ground Civilian Walk N03", "coupe", 0.5), ("son", "Ground Civilian Walk N05", "coupe", 0.5),
                  ("fs", 487862, "coupe", 0.5), ("fs", 487869, "coupe", 0.5), ("fs", 487863, "coupe", 0.5)],
    "Pas.Boue": [("fs", 488082, "coupe", 0.6), ("fs", 703678, "tranches", (4, 0.6)), ("fs", 505160, "coupe", 0.6), ("fs", 730197, "tranches", (2, 0.5))],
    "Pas.Sable": [("fs", 778568, "coupe", 0.5), ("fs", 464699, "coupe", 0.5), ("fs", 505160, "coupe", 0.5), ("fs", 543699, "sable", 4)],
    "Pas.Eau": [("fs", 672205, "coupe", 0.7), ("fs", 393494, "coupe", 0.7), ("fs", 478705, "coupe", 0.7), ("fs", 861370, "tranches", (5, 0.6))],
    "Pas.Roche": [("fs", 197781, "coupe", 0.5), ("fs", 505135, "coupe", 0.5), ("fs", 390764, "coupe", 0.5),
                  ("son", "Concrete Soldier Crouch N02", "coupe", 0.5), ("son", "Concrete Soldier Crouch N05", "coupe", 0.5)]
                 + [("imp", "footstep_concrete_00%d" % i, "coupe", 0.5) for i in range(5)],
    "Pas.Bois": [("imp", "footstep_wood_00%d" % i, "coupe", 0.5) for i in range(5)]
                + [("son", "Wood Civilian Crouch N03", "coupe", 0.5), ("son", "Wood Civilian Crouch N05", "coupe", 0.5)]
                + [("rpg", "footstep0%d" % i, "coupe", 0.4) for i in range(4)],
    "Pas.Saut": [("son", "CLOTHING_MATERIAL_MOVEMENT_08", "coupe", 0.5), ("fs", 494797, "coupe", 0.6),
                 ("son", "soldier_gear_equipment", "coupe", 0.8)],
    "Pas.Atterrissage": [("fs", 422754, "coupe", 0.8), ("fs", 827435, "coupe", 1.0), ("son", "IMPACT_LOW_THUD_10", "coupe", 0.5)]
                        + [("imp", "impactSoft_heavy_00%d" % i, "coupe", 0.6) for i in range(5)],
    # Passage dans la vegetation (nouveau) : feuillage, hautes herbes, branches.
    "Veg.Feuillage": [("fs", 178615, "coupe", 1.2), ("fs", 825425, "coupe", 1.2), ("fs", 489915, "tranches", (3, 1.0)),
                      ("son", "foliage_impact_short_012", "coupe", 1.2), ("son", "Slow Shuffling 2 Leaves", "tranches", (3, 0.9)),
                      ("fs", 540278, "coupe", 1.2)],
    "Veg.Herbe": [("fs", 559082, "tranches", (5, 0.9)), ("fs", 411148, "tranches", (3, 0.8)), ("son", "SDGS_213", "coupe", 1.0)],
    "Veg.Branches": [("son", "Dry Tree Branches Contact 024", "tranches", (3, 0.9)), ("son", "forest_tree_branch_texture_1_004", "coupe", 1.5),
                     ("son", "WOODFric_Scrapes09", "coupe", 0.6)],
    # Hache et arbres.
    "Arbre.Hache": [("fs", 536736, "coupe", 1.0), ("fs", 537434, "coupe", 1.0), ("fs", 386224, "coupe", 1.0), ("fs", 386223, "coupe", 1.0),
                    ("fs", 847818, "tranches", (4, 0.9)), ("rpg", "chop", "coupe", 1.0)],
    "Arbre.Craque": [("fs", 797994, "coupe", 3.0), ("fs", 797992, "coupe", 3.0), ("son", "tree_wood_texture_creaking_016", "coupe", 2.7),
                     ("son", "wood_texture_crack_heavy_rumble_006", "coupe", 4.0)],
    "Arbre.Chute": [("fs", 670300, "chute", 2), ("son", "texture_tree_falling_002", "coupe", 8.0)],
    "Arbre.Impact": [("son", "wood_log_debris_falling_3_007", "coupe", 1.6), ("son", "creature_wood_attack_impact_dust_006", "coupe", 1.6)]
                    + [("imp", "impactWood_heavy_00%d" % i, "coupe", 1.0) for i in range(3)],
    "Buche.Ramasse": [("son", "WOODMvmt_FoleyMovement01", "tranches", (3, 0.8)), ("son", "foley_object_grab_pickup_04", "coupe", 0.6),
                      ("son", "sports_bag_grab_pickup", "coupe", 0.4)],
    "Buche.Pose": [("son", "WOODImpt_Drops20", "coupe", 0.7)] + [("imp", "impactPlank_medium_00%d" % i, "coupe", 0.7) for i in range(3)]
                  + [("imp", "impactWood_medium_00%d" % i, "coupe", 0.7) for i in range(2)],
    "Constr.Plan": [("son", "WOODFric_Scrapes09", "coupe", 0.6), ("imp", "impactWood_light_000", "coupe", 0.5)],
    "Constr.Depot": [("imp", "impactPlank_medium_003", "coupe", 0.7), ("imp", "impactPlank_medium_004", "coupe", 0.7),
                     ("imp", "impactWood_heavy_003", "coupe", 0.8), ("imp", "impactWood_heavy_004", "coupe", 0.8)],
    "Constr.Piece": [("son", "Nail Hammering 03", "tranches", (3, 0.6)), ("fs", 707525, "coupe", 1.5), ("fs", 707864, "coupe", 1.5), ("fs", 342542, "coupe", 1.5)],
    "Constr.Fini": [("son", "Nail Hammering 03", "coupe", 3.1)],
    "Constr.Annule": [("son", "WOODBrk_Snap09", "coupe", 1.2)],
    "Craft.Fabrique": [("son", "WOODMvmt_FoleyMovement01", "coupe", 1.6), ("rpg", "clothBelt", "coupe", 1.0)],
    # Corps a corps.
    "Melee.Swing": [("son", "HighSwings15", "coupe", 0.6), ("son", "NormalSwings39", "coupe", 0.8), ("son", "DesignedSwings12", "coupe", 0.9),
                    ("son", "whoosh_weapon_knife_swing_04", "coupe", 0.4), ("son", "metal knife swing - 4.", "coupe", 0.6),
                    ("son", "metal knife swing - 5.", "coupe", 0.8), ("son", "metal knife swing - 17", "coupe", 0.4),
                    ("son", "SWSH_Swing 3 Large 03", "coupe", 0.7), ("son", "Spin Whoosh 2a", "coupe", 0.6)],
    "Melee.SwingLourd": [("son", "LowSwings31", "coupe", 1.2), ("son", "Seq1.2 Whoosh 5", "coupe", 1.0), ("son", "Action Swirl Whoosh_HW 04", "coupe", 1.1),
                         ("son", "WHOOSH AIR Steady Smooth_02", "coupe", 1.2)],
    "Impact.Chair": [("son", "wood beating flesh wet blood splat - medium - 11", "coupe", 1.0), ("son", "wood beating flesh wet blood splat - soft - 14", "coupe", 1.0),
                     ("son", "wood beating flesh wet blood splat - soft - 4", "coupe", 1.0), ("son", "crunchy flesh impact and blood squirt", "coupe", 1.0),
                     ("son", "punch_general_body_impact_03", "coupe", 0.5), ("son", "Punch Sound Pack/punch_grit_wet_impact_05", "coupe", 0.5),
                     ("son", "Two-Handed Axe Flesh Hit", "tranches", (4, 0.8)), ("son", "Melee_Deep_Wound_05", "coupe", 1.2),
                     ("son", "GORE Chop 02", "coupe", 1.0), ("son", "PUNCH_PERCUSSIVE_HEAVY_06", "coupe", 0.4)]
                    + [("imp", "impactPunch_heavy_00%d" % i, "coupe", 0.5) for i in range(3)],
    "Impact.Bois": [("son", "STICK HIT-07", "coupe", 0.8), ("son", "STICK HIT-13", "coupe", 0.8), ("son", "WOODEN SWORD HIT-11", "coupe", 0.4),
                    ("son", "WOODImpt_Impact Wood 23", "coupe", 1.0)] + [("imp", "impactWood_medium_00%d" % i, "coupe", 0.7) for i in range(2, 5)]
                   + [("imp", "impactPlank_medium_00%d" % i, "coupe", 0.7) for i in range(2)],
    "Impact.Pierre": [("son", "stone_impact_015", "coupe", 1.0), ("son", "stone_impact_041", "coupe", 1.0), ("son", "stone_impact_hammer_015", "coupe", 0.7),
                      ("son", "Source_53 Rocks", "coupe", 1.0), ("son", "Source_92 Rocks", "coupe", 1.0), ("son", "Medium Rock Dropping 011", "coupe", 0.6)]
                     + [("imp", "impactMining_00%d" % i, "coupe", 0.6) for i in range(5)],
    "Melee.Blocage": [("son", "punch_blocked_02", "coupe", 0.5), ("son", "STICK-07 - SLIDE", "coupe", 0.9), ("son", "Metal Shield Block Hits", "tranches", (3, 0.8))],
    "Melee.GardeBrisee": [("son", "IMPACT METAL Short Slam_03", "coupe", 1.5), ("son", "IMPACT DARK Epic Punch_01", "coupe", 1.6),
                          ("son", "punch_heavy_huge_distorted_01", "coupe", 0.5)],
    "Esquive": [("fs", 494797, "coupe", 0.6), ("fs", 802490, "coupe", 0.6), ("fs", 443466, "coupe", 0.7), ("son", "Whoosh land 1a", "coupe", 1.2)],
    # Armes.
    "Pistolet.Tir": [("fs", 844540, "coupe", 1.2), ("fs", 476433, "coupe", 1.2)],
    "Arc.Bande": [("fs", 384917, "coupe", 0.5), ("son", "STICK-07 - SLIDE", "coupe", 0.6)],
    "Arc.Relache": [("fs", 394179, "coupe", 0.8), ("fs", 536068, "coupe", 0.8), ("fs", 384917, "coupe", 1.2)],
    "Fleche.Impact": [("fs", 534956, "coupe", 0.8), ("fs", 205938, "coupe", 0.8), ("imp", "impactWood_light_001", "coupe", 0.5),
                      ("imp", "impactWood_light_002", "coupe", 0.5)],
    "Harpon.Tir": [("fs", 249810, "coupe", 1.2), ("fs", 384919, "coupe", 1.0)],
    "LanceFlammes.Allume": [("son", "Lighter_Blue Flame", "coupe", 2.0)],
    "LanceFlammes.Boucle": [("fs", 563138, "boucle", 8)],
    "LanceFlammes.Eteint": [("son", "Lighter_Blue Flame", "coupe", 1.0)],
    # Joueur.
    "Joueur.Douleur": [("fs", 667697, "coupe", 1.0), ("fs", 413186, "coupe", 1.0), ("fs", 464486, "coupe", 1.0),
                       ("son", "Male_Grunt-Shout_317", "coupe", 1.0), ("son", "Male_Shout-of-Pain_132", "coupe", 1.0)],
    "Joueur.Mort": [("son", "voice_male_b_death_low_09", "coupe", 5.6), ("fs", 554443, "coupe", 2.5)],
    # Faune.
    "Animal.Capybara.Idle": [("fs", 849980, "tranches", (3, 1.5))],
    "Animal.Capybara.Alerte": [("fs", 815837, "tranches", (2, 1.2))],
    "Animal.Capybara.Attaque": [("fs", 815837, "tranches", (1, 1.0))],
    "Animal.Capybara.Douleur": [("fs", 815837, "tranches", (3, 0.8))],
    "Animal.Capybara.Mort": [("fs", 815837, "coupe", 2.0)],
    "Animal.Peccary.Idle": [("son", "Pig 01 Snort 01", "tranches", (3, 1.5)), ("son", "Pig, Grunt, Breathe", "coupe", 0.6), ("son", "Pig_Grunt_09", "tranches", (2, 1.2))],
    "Animal.Peccary.Alerte": [("son", "Pig 02 Snort 12", "tranches", (3, 1.2)), ("son", "Pig 02 Snort 18", "coupe", 2.0)],
    "Animal.Peccary.Attaque": [("son", "Pig 07 Squeal 08", "tranches", (2, 1.5)), ("son", "Pig Groan 03", "coupe", 1.0)],
    "Animal.Peccary.Douleur": [("son", "Pig 07 Squeal 20", "tranches", (3, 1.5)), ("son", "Pig, Baby, Scream", "coupe", 2.2)],
    "Animal.Peccary.Mort": [("son", "Pig 08 Squeal 03", "coupe", 4.0)],
    "Animal.Deer.Idle": [("fs", 696776, "coupe", 1.2)],
    "Animal.Deer.Alerte": [("fs", 696776, "tranches", (2, 1.0))],
    "Animal.Deer.Attaque": [("son", "goat_call_03", "coupe", 0.6)],
    "Animal.Deer.Douleur": [("son", "goat_call_03", "coupe", 0.6), ("son", "bear_pain_hurt_groan_01", "coupe", 1.1)],
    "Animal.Deer.Mort": [("son", "bear_pain_hurt_groan_01", "coupe", 1.1)],
    "Animal.Tapir.Idle": [("son", "Seals_08", "tranches", (2, 0.8)), ("son", "Pig, Grunt, Breathe", "coupe", 0.6)],
    "Animal.Tapir.Alerte": [("son", "Seals_08", "coupe", 1.7)],
    "Animal.Tapir.Attaque": [("son", "Pig Groan 03", "coupe", 1.0)],
    "Animal.Tapir.Douleur": [("son", "bear_pain_hurt_groan_01", "coupe", 1.1)],
    "Animal.Tapir.Mort": [("son", "Pig 08 Squeal 03", "tranches", (1, 2.0))],
    "Animal.Caiman.Idle": [("fs", 511430, "tranches", (2, 1.5))],
    "Animal.Caiman.Alerte": [("son", "snake_hiss_03", "coupe", 1.6), ("fs", 553374, "coupe", 2.0)],
    "Animal.Caiman.Attaque": [("fs", 734900, "tranches", (2, 1.5))],
    "Animal.Caiman.Douleur": [("fs", 734900, "coupe", 1.2), ("son", "Dinosaur Growl 3", "coupe", 2.0)],
    "Animal.Caiman.Mort": [("son", "Dinosaur Growl 3", "coupe", 4.2)],
    "Animal.Jaguar.Idle": [("fs", 536761, "tranches", (2, 2.5)), ("fs", 676477, "coupe", 2.0)],
    "Animal.Jaguar.Alerte": [("fs", 516829, "tranches", (2, 2.5)), ("fs", 63668, "coupe", 2.5)],
    "Animal.Jaguar.Attaque": [("fs", 410343, "coupe", 2.5)],
    "Animal.Jaguar.Douleur": [("son", "bear_pain_hurt_groan_01", "coupe", 1.1), ("fs", 516829, "tranches", (1, 1.0))],
    "Animal.Jaguar.Mort": [("fs", 410343, "tranches", (1, 3.0))],
    "Animal.Monkey.Alerte": [("fs", 833439, "tranches", (2, 1.5)), ("son", "Gibbons_02", "tranches", (2, 2.0))],
    "Animal.Monkey.Attaque": [("fs", 332726, "coupe", 1.5)],
    "Animal.Monkey.Douleur": [("fs", 833439, "coupe", 1.2), ("fs", 397054, "coupe", 1.2)],
    "Animal.Monkey.Mort": [("fs", 332726, "tranches", (1, 2.0))],
    "Animal.Snake.Idle": [("fs", 252768, "tranches", (2, 2.0))],
    "Animal.Snake.Alerte": [("son", "snake_hiss_03", "coupe", 1.6), ("fs", 540162, "coupe", 2.0)],
    "Animal.Snake.Attaque": [("fs", 553374, "coupe", 1.0)],
    "Animal.Snake.Douleur": [("fs", 540162, "tranches", (1, 1.0))],
    "Animal.Snake.Mort": [("fs", 252768, "coupe", 2.5)],
    # Mutants.
    "Mutant.Souffle": [("son", "Monster1_Breathing3", "coupe", 1.3), ("son", "breathing_mask_loop_run_02", "tranches", (2, 1.5)),
                       ("fs", 483702, "coupe", 2.5), ("son", "Mouthy,growl,sustained", "coupe", 4.9)],
    "Mutant.Chuchote": [("fs", 489897, "tranches", (2, 3.0)), ("fs", 832743, "coupe", 2.5), ("fs", 851760, "tranches", (2, 3.0))],
    "Mutant.Rire": [("fs", 559977, "coupe", 3.0), ("fs", 128913, "coupe", 3.0), ("son", "Talking Mutant 1", "coupe", 2.1)],
    "Mutant.Os": [("son", "Bone Cracking 18", "coupe", 0.5), ("son", "Bone Cracking 34", "coupe", 0.8), ("son", "bone break wet juicy", "coupe", 1.1),
                  ("son", "bone break and flesh tear dry", "coupe", 1.4), ("son", "Bone Breaks Celery", "tranches", (3, 0.8)), ("son", "GORE Snap 05", "coupe", 1.0)],
    "Mutant.Gargouille": [("fs", 826999, "tranches", (2, 2.0)), ("fs", 476437, "coupe", 2.5), ("son", "Corroded Thorat", "coupe", 3.5)],
    "Mutant.PasRapides": [("son", "creature_wood_footstep_medium_004", "tranches", (3, 0.4)), ("son", "Running Leaves Foley", "tranches", (5, 0.35))],
    "Mutant.Alerte": [("son", "Rage Monster 13", "coupe", 3.4), ("son", "Orc Creature Library/surprise_2", "coupe", 0.6), ("son", "Monster4_Call2", "coupe", 1.4),
                      ("son", "Monster10_Call09", "coupe", 1.1), ("son", "Monster_Roar_Growl_164", "coupe", 1.4)],
    "Mutant.Attaque": [("son", "Orc Creature Library/attack_7", "coupe", 1.0), ("son", "Monster06_Attack13", "coupe", 1.4),
                       ("son", "Aggressive Zombie 02", "tranches", (2, 2.0)), ("son", "Aggressive Zombie 32", "tranches", (2, 2.0)), ("son", "troll_monster_taunt_03", "coupe", 2.5)],
    "Mutant.Douleur": [("son", "Orc Creature Library/hit_injured_5", "coupe", 0.9), ("son", "troll_monster_hurt_pain_01", "coupe", 1.1),
                       ("son", "Monster_Struggle_Grunt_240", "coupe", 1.4), ("son", "pain_scream_5", "coupe", 3.0)],
    "Mutant.Mort": [("son", "troll_monster_death_01", "coupe", 3.2), ("son", "Monster9_Death10", "coupe", 1.3), ("son", "Monster09_Death02", "coupe", 4.3),
                    ("son", "Monster_Pain_Death_121", "coupe", 1.9)],
    "Mutant.Granulaire": [("son", "Monster Voices 11 A", "tranches", (3, 3.0)), ("son", "Female Ragging Creature 03", "tranches", (2, 3.0))],
    # Grottes.
    "Amb.Grotte": [("fs", 476318, "boucle", 40)],
    "Amb.Goutte": [("fs", 249806, "tranches", (5, 1.2))],
    # Musique : enregistrements libres (Freesound CC0, Kenney CC0).
    "Mus.Tension": [("fs", 560618, "boucle", 60)],
    "Mus.Combat": [("fs", 878033, "boucle", 40)],
    "Mus.Danger": [("fs", 714563, "coupe", 5.0), ("fs", 440413, "coupe", 4.0)],
    "Mus.Mort": [("fs", 879280, "coupe", 10.0)],
    "Mus.Decouverte": [("jin", "jingles_PIZZI0%d" % i, "coupe", 6.0) for i in (2, 5)],
    "Mus.Construit": [("jin", "jingles_PIZZI0%d" % i, "coupe", 4.0) for i in (0, 1, 3)],
})

# Cles nouvelles (absentes du manifeste de gen_sons.py) : reglages du registre.
NEW = {
    "Amb.Mer": dict(soundClass="Ambiance", attenuation="", concurrency="", loop=True, volume=0.5, pitchMin=1, pitchMax=1,
                    desc="ressac lointain a travers la foret (bord de l'ile)"),
    "Amb.Rapides": dict(soundClass="Ambiance", attenuation="Riviere", concurrency="", loop=True, volume=0.8, pitchMin=1, pitchMax=1,
                        desc="petits rapides (bassin de la cascade, gues)"),
    "Amb.Grenouille": dict(soundClass="Ambiance", attenuation="Loin", concurrency="Animal", loop=False, volume=0.45, pitchMin=0.92, pitchMax=1.08,
                           desc="grenouille ou insecte de nuit ponctuel, autour du joueur"),
    "Amb.Craquement": dict(soundClass="Ambiance", attenuation="Moyen", concurrency="Animal", loop=False, volume=0.4, pitchMin=0.85, pitchMax=1.15,
                           desc="branche qui craque dans le sous-bois"),
    "Veg.Feuillage": dict(soundClass="SFX", attenuation="Pas", concurrency="Pas", loop=False, volume=0.7, pitchMin=0.9, pitchMax=1.1,
                          desc="on traverse un buisson, des fougeres ou des palmes"),
    "Veg.Herbe": dict(soundClass="SFX", attenuation="Pas", concurrency="Pas", loop=False, volume=0.6, pitchMin=0.9, pitchMax=1.1,
                      desc="on traverse de hautes herbes"),
    "Veg.Branches": dict(soundClass="SFX", attenuation="Pas", concurrency="Pas", loop=False, volume=0.6, pitchMin=0.9, pitchMax=1.1,
                         desc="des branches basses frottent et fouettent"),
    "Amb.SingeLointain": dict(soundClass="Ambiance", attenuation="TresLoin", concurrency="Animal", loop=False, volume=0.55, pitchMin=0.95, pitchMax=1.05,
                              desc="singes hurleurs au loin (aube et soir)"),
}
# Variation de hauteur des sons repetes (pas, impacts, oiseaux) : plus de repetition audible.
PITCH = {"Pas.": (0.9, 1.1), "Impact.": (0.9, 1.1), "Arbre.Hache": (0.92, 1.08), "Amb.OiseauJour": (0.85, 1.15),
         "Animal.Ara": (0.9, 1.1), "Animal.Toucan": (0.9, 1.1)}
# Enregistrements melanges dans les sons composes.
EXTRA_SOURCES = {"sniper": [541164], "chute": [543699, 422963]}
RFP = os.path.join(ROOT, "SourceAudio", "Telechargements", "RainForestPack")
RFP_LABEL = "Rain Forest Pack (Kaizen Digital Interactive, Fab, licence Fab Standard, achat du 8 dec. 2026) : %s.uasset"


SON_FILES = sorted(os.path.relpath(os.path.join(d, f), SON).replace(os.sep, "/")
                   for d, _, fs in os.walk(SON) for f in fs if f.lower().endswith(".wav")) if os.path.isdir(SON) else []


def decode(data_path, sr, channels=1):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", data_path, "-ac", str(channels), "-ar", str(sr), "-f", "f32le", "-"],
                         check=True, capture_output=True).stdout
    x = np.frombuffer(raw, dtype=np.float32).astype(np.float64)
    return x.reshape(-1, channels) if channels > 1 else x


def write(path, x, sr):
    x = np.clip(x, -1.0, 1.0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(x.shape[1] if x.ndim == 2 else 1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes((x * 32767).astype("<i2").tobytes())


def peak_norm(x, db=-3.0):
    p = np.max(np.abs(x)) if len(x) else 0
    return x * (10 ** (db / 20) / p) if p > 1e-6 else x


def fades(x, sr, fin=0.004, fout=0.03):
    n1 = min(len(x), int(fin * sr))
    n2 = min(len(x), int(fout * sr))
    x = x.copy()
    if n1:
        x[:n1] *= np.linspace(0, 1, n1)
    if n2:
        x[-n2:] *= np.linspace(1, 0, n2)
    return x


def envelope(x, sr, ms=10):
    k = max(1, int(sr * ms / 1000))
    return np.convolve(np.abs(x), np.ones(k) / k, mode="same")


def coupe(x, sr, maxlen):
    env = envelope(x, sr)
    thr = env.max() * 0.05
    idx = np.nonzero(env > thr)[0]
    if len(idx) == 0:
        return None
    start = max(0, idx[0] - int(0.005 * sr))
    end = min(len(x), idx[-1] + int(0.05 * sr), start + int(maxlen * sr))
    return fades(peak_norm(x[start:end]), sr)


def tranches(x, sr, count, maxlen, t0=None, t1=None, hp=0):
    if t0 is not None:
        x = x[int(t0 * sr):int(t1 * sr)]
    if hp:
        x = highpass(x, sr, hp)
    # Attaques : pics d'enveloppe au-dessus de 30 % du maximum, espaces d'au moins 0,25 s ; on garde les plus forts.
    env = envelope(x, sr, 8)
    thr = env.max() * 0.3
    gap = int(0.25 * sr)
    onsets = []
    i = 0
    while i < len(env):
        if env[i] > thr:
            j = min(len(env), i + gap)
            onsets.append((env[i:j].max(), i))
            i = j
        else:
            i += 1
    onsets.sort(reverse=True)
    picked = sorted(o for _, o in onsets[:count])
    out = []
    all_onsets = sorted(o for _, o in onsets)
    for o in picked:
        nxt = [a for a in all_onsets if a > o + gap // 2]
        start = max(0, o - int(0.03 * sr))
        end = min(len(x), start + int(maxlen * sr), (nxt[0] - int(0.02 * sr)) if nxt else len(x))
        seg = x[start:end]
        if len(seg) > int(0.05 * sr):
            out.append(fades(peak_norm(seg), sr, 0.003, min(0.08, maxlen / 4)))
    return out


def boucle(x, sr, seconds, start=None):
    # Morceau choisi (le milieu par defaut), puis fondu enchaine fin -> debut pour une boucle sans clic ; niveau RMS commun.
    # x mono (n,) ou stereo (n, 2).
    n = min(len(x), int(seconds * sr))
    start = max(0, (len(x) - n) // 2) if start is None else min(int(start * sr), len(x) - n)
    seg = x[start:start + n].copy()
    xf = min(int(3.0 * sr), len(seg) // 4)
    head = seg[:xf].copy()
    seg = seg[xf:]
    ramp = np.linspace(0, 1, xf)
    if seg.ndim == 2:
        ramp = ramp[:, None]
    seg[-xf:] = seg[-xf:] * (1 - ramp) + head * ramp
    rms = np.sqrt(np.mean(seg ** 2)) + 1e-9
    seg *= 10 ** (-22 / 20) / rms
    p = np.max(np.abs(seg))
    if p > 0.89:
        seg *= 0.89 / p
    return seg


def highpass(x, sr, hz, order=2):
    from scipy.signal import butter, sosfilt
    return sosfilt(butter(order, hz, "highpass", fs=sr, output="sos"), x, axis=0)


def lowpass(x, sr, hz, order=2):
    from scipy.signal import butter, sosfilt
    return sosfilt(butter(order, hz, "lowpass", fs=sr, output="sos"), x, axis=0)


def repitch(x, factor):
    # factor < 1 : plus grave et plus long (reechantillonnage simple)
    n = int(len(x) / factor)
    return np.interp(np.arange(n) * factor, np.arange(len(x)), x)


def mix_at(base, add, at):
    end = at + len(add)
    if end > len(base):
        base = np.concatenate([base, np.zeros(end - len(base))])
    base[at:end] += add
    return base


def sable(x, sr, count):
    # Pas dans le sable : on garde les tranches de « heavy sand impacts » mais sans le coup sourd du talon
    # (passe-haut 260 Hz), aigus adoucis, attaque moins seche, niveau plus bas que les autres sols.
    out = []
    for c in tranches(x, sr, count, 0.32):
        c = lowpass(highpass(c, sr, 260), sr, 7000)
        c = fades(peak_norm(c, -6.0), sr, 0.012, 0.08)
        out.append(c)
    return out


def sniper(x, sr, tail_id):
    # Claquement (855655) descendu d'une quarte, renfort grave, puis la queue d'un tir lointain (541164) qui roule
    # dans la jungle. Deux variantes de hauteur.
    tail = decode(os.path.join(FS, "%d.mp3" % tail_id), sr)
    tail = coupe(tail, sr, 3.0)
    crack = coupe(x, sr, 1.2)
    out = []
    for f in (0.74, 0.8):
        a = repitch(crack, f)
        body = lowpass(a, sr, 220) * 1.4
        y = a + body
        y = mix_at(y, tail * 0.55, int(0.04 * sr))
        out.append(fades(peak_norm(y, -1.0), sr, 0.002, 0.4))
    return out


def chute(x, sr, count):
    # Chute d'arbre : craquements et fracas de l'enregistrement 670300 coupes juste apres l'impact (la fin porte
    # un bruit tonal), plus un choc sourd au sol (impact de sable descendu d'une octave et filtre) et des feuilles
    # qui retombent. count variantes (choc un peu different).
    env = envelope(x, sr, 30)
    p = int(np.argmax(env))
    base = x[:min(len(x), p + int(2.2 * sr))].copy()
    base = fades(base, sr, 0.05, 0.6)
    sand = decode(os.path.join(FS, "543699.mp3"), sr)
    hits = tranches(sand, sr, count, 0.5)
    fall_leaves = decode(os.path.join(FS, "422963.mp3"), sr)
    out = []
    for i in range(count):
        thud = lowpass(repitch(hits[i % len(hits)], 0.5), sr, 260, 4)
        thud = peak_norm(thud, -2.0) * 0.9
        y = mix_at(peak_norm(base, -3.0), thud, max(0, p - int(0.02 * sr)))
        # Feuilles qui retombent : enregistrement Freesound 422963 (plus aucun bruit de synthese).
        leaves = fall_leaves[:int(2.5 * sr)] * np.exp(-np.linspace(0, 3, min(len(fall_leaves), int(2.5 * sr))))
        y = mix_at(y, peak_norm(leaves, -12.0), p + int(0.15 * sr) + i * int(0.05 * sr))
        out.append(fades(peak_norm(y, -1.0), sr, 0.05, 0.5))
    return out


def main():
    manifest = json.load(open(MAN, encoding="utf-8"))
    by_key = {e["key"]: e for e in manifest}
    fs_sources = {}
    for lst in json.load(open(os.path.join(FS, "sources.json"), encoding="utf-8")).values():
        for s in lst:
            fs_sources[s["id"]] = s
    zips = {k: zipfile.ZipFile(os.path.join(KEN, v)) for k, v in KZIP.items() if os.path.exists(os.path.join(KEN, v))}
    tmp = tempfile.mkdtemp(prefix="selva_sons_")
    licences = []
    only = set(sys.argv[1:])
    for key, extra in NEW.items():
        if key not in by_key:
            e = dict(key=key, files=["%s/S_%s_00.wav" % (key.split(".")[0], key.replace(".", "_"))], provisoire=True, source="", **extra)
            manifest.append(e)
            by_key[key] = e
    for e in manifest:
        for prefix, (lo, hi) in PITCH.items():
            if e["key"].startswith(prefix) and not e["loop"]:
                e["pitchMin"], e["pitchMax"] = lo, hi
    for key, specs in R.items():
        if only and key not in only:
            continue
        e = by_key.get(key)
        if not e:
            print("cle absente du manifeste :", key)
            continue
        group = e["files"][0].split("/")[0]
        sr = 32000 if e["loop"] and key.startswith("Amb.") else 44100
        clips, sources, clip_src = [], [], []
        for src, ref, mode, param in specs:
            if src == "rfp":
                path = os.path.join(RFP, ref + ".wav")
                if not os.path.exists(path):
                    print("absent (lancer extrait_rainforest.py) :", key, ref)
                    continue
                label = RFP_LABEL % ref
            elif src == "son":
                # ref : un morceau du chemin « pack/fichier.wav » (unique), pour eviter les caracteres speciaux.
                hits = [f for f in SON_FILES if ref.lower() in f.lower()]
                path = os.path.join(SON, hits[0].replace("/", os.sep)) if len(hits) == 1 else ""
                if len(hits) > 1:
                    print("ambigu :", key, ref, hits[:3])
                ref = hits[0] if len(hits) == 1 else ref
                if not path or not os.path.exists(path):
                    print("absent (lancer sonniss.py extrait) :", key, ref)
                    continue
                label = SON_LABEL % ref
            elif src == "fs":
                path = os.path.join(FS, "%d.mp3" % ref)
                info = fs_sources.get(ref)
                if not os.path.exists(path) or not info:
                    print("absent :", key, ref)
                    continue
                label = "Freesound #%d « %s » par %s (CC0) %s" % (ref, info["title"], info["author"], info["url"])
            else:
                z = zips.get(src)
                if not z:
                    print("archive Kenney absente :", src)
                    continue
                member = next((n for n in z.namelist() if n.endswith("/" + ref + ".ogg") or n == ref + ".ogg"), None)
                if not member:
                    print("absent de l'archive :", src, ref)
                    continue
                path = os.path.join(tmp, ref + ".ogg")
                open(path, "wb").write(z.read(member))
                label = "Kenney %s.ogg (CC0) %s" % (ref, KPAGE[src])
            x = decode(path, sr, 2 if mode == "lit" else 1)
            if mode == "lit":
                got = [boucle(x, sr, *param)]
            elif mode == "boucle":
                got = [boucle(x, sr, *(param if isinstance(param, tuple) else (param,)))]
            elif mode in ("sable", "sniper", "chute"):
                got = globals()[mode](x, sr, param)
            elif mode == "coupe":
                c = coupe(x, sr, param)
                got = [c] if c is not None else []
            else:
                got = tranches(x, sr, *param)
            clips += got
            clip_src += [label] * len(got)
            if got:
                sources.append(label)
                for extra in EXTRA_SOURCES.get(mode, []):
                    info = fs_sources.get(extra)
                    if info:
                        sources.append("Freesound #%d « %s » par %s (CC0) %s" % (extra, info["title"], info["author"], info["url"]))
        if not clips:
            print("rien pour", key, "(reste en synthese)")
            continue
        stem = "S_" + key.replace(".", "_")
        folder = os.path.join(OUT, group)
        for old in os.listdir(folder) if os.path.isdir(folder) else []:
            if old.startswith(stem + "_") and old.endswith(".wav"):
                os.remove(os.path.join(folder, old))
        files = []
        for i, c in enumerate(clips):
            fname = "%s_%02d.wav" % (stem, i)
            write(os.path.join(folder, fname), c, sr)
            files.append(group + "/" + fname)
        e["files"] = files
        e["provisoire"] = False
        e["source"] = " ; ".join(sources)
        e["fileSources"] = clip_src  # source de chaque fichier (page d'ecoute : seuls les CC0 y vont)
        licences.append((key, len(files), sources))
        print("%-20s %2d fichier(s)  %s" % (key, len(files), " | ".join(s.split(" (CC0)")[0] for s in sources)))
    json.dump(manifest, open(MAN, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    with open(os.path.join(ROOT, "Tools", "Sons", "licences_enregistrements.md"), "w", encoding="utf-8") as f:
        f.write("| Clé | Fichiers | Source (licence CC0 1.0, sauf Rain Forest Pack : licence Fab Standard) |\n|---|---|---|\n")
        for key, n, sources in licences:
            f.write("| %s | %d | %s |\n" % (key, n, "<br>".join(sources)))
    print("termine :", len(licences), "cles remplacees ;", sum(1 for e in manifest if e.get("provisoire")), "restent provisoires")


if __name__ == "__main__":
    main()
