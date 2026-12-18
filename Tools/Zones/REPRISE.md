# Reprise du chantier « zones suivantes » (8 déc. 2026)

Worktree : `Documents\Unreal Projects\Selva-zones`, branche `feat/zones-suivantes` (jamais fusionnée dans main sans l'accord de Hugo).
Derniers commits : 45f1150 (zone 1, habillage), 2ab25a4 (zone 2), 573c87e (zone 3 en blocs), puis Rain Forest Pack et correctif du plantage (8 déc. soir).

## Décisions déjà prises

- **Une zone = un sous-niveau** : `/Game/Maps/Zones/L_Ile_ForetInondee`, `L_Ile_Plateau`, `L_Ile_Mission`. Chacun est chargé en permanence dans `L_Ile`.
- **`L_Ile.umap` est jetable.** Il est refait par `appliquer_zones_suivantes.py`, qui pose le relief et ajoute les sous-niveaux construits. On ne retouche jamais le relief à la main.
- **Données sources** : `Tools/Zones/zones-suivantes-3d.json`. Repère des données : mètres, origine à la barque, +X vers l'est, +Y vers le sud.
  - Conversion vers le monde : `zc.d2w` ; retour : `zc.w2d`.
  - Le Nord du GPS correspond à -Y.
- **Nuit locale à la várzea** : un PostProcessVolume de priorité 60, limité au sous-niveau, règle l'exposition minimale à -1,5 EV et la maximale à 20. La nuit est plus sombre, le jour ne change pas, et la frontale reste lisible.
  - Il est créé par la fabrique d'acteurs, pour obtenir la brosse cube de 200 uu.
- **Lieux enterrés** : le relief est un champ de hauteur sans trou, donc on ne descend pas à pied sous la surface. Les portes sont des **passages** `ASelvaPassage` (`Source/Selva/SelvaPassage.*`).
  - Le serveur déplace le joueur dans la même carte, avec un délai de 1,5 s par joueur.
  - Le point d'arrivée est toujours hors de la zone du passage d'en face.
  - Dans la fiche : `F.acteur("SelvaPassage", …, proprietes={target_x/y/z en cm, target_yaw, half_*, label_text})`.
- **Rain Forest Pack** (payant, acheté par Hugo le 8 déc.) : végétation principale des 3 zones.
  - `Content/RainforestPack` est une **jonction** vers celui de Selva-zone (4,3 Go) : ne jamais réenregistrer un asset du pack depuis Selva-zones.
  - Familles dans `zones_vegetation.py` (préfixe `RF`, repli `ou(rf, avant)` sur les anciens maillages) ; nouvelles familles `racine` et `fruitier_rf`.
  - Carte de démonstration inventoriée par `inspect_rainforest.py` ; sa teinte (verts désaturés, exposition -0,4) est reprise dans `PP_Varzea_Nuit`.
  - Ne pas lancer `build_zone.py` pendant qu'un jeu de ce worktree tourne : les matériaux sont verrouillés et l'enregistrement échoue.
- **Assets (avant le pack)** : seulement des packs gratuits déjà installés (Megascans gratuits, DZ Sample Trees, Shrubs, Tropical Palm Trees Pack, Banana Plants).
  - Tout ce qui est en blocs est provisoire et rangé dans les dossiers `Provisoire/…`.
  - Aucun téléchargement ni aucune génération 3D sans un « oui » écrit par Hugo lui-même.
  - Les 8 assets gratuits proposés attendent ce oui direct :
    - Fab (Megascans) : Mossy Log, Alder Tree Trunk, Coconut.
    - Poly Haven (CC0) : Jacaranda Tree, Island Tree 01 et 02, Dead Tree Trunk 02, Fern 02.
  - Le relais du coordinateur ne suffit pas.
  - Pour Fab, attention au compte : la session Fab de l'éditeur n'était pas sur le compte du Launcher.
- **Interdits** :
  - n'importer quoi que ce soit depuis `Documents\Assets-3D` ;
  - extraire des assets des démos ;
  - `git add -A` (des jonctions de Content apparaissent comme non suivies) ;
  - commiter `Config/DefaultEngine.ini` (bruit de l'éditeur, à annuler avec `git checkout`).

## Chaîne de scripts (Tools/Zones)

| Étape | Commande |
|---|---|
| Relief (écrit `zones_heightmap.r16` et `zones_meta`) | `python -I Tools/Zones/relief_zones.py` |
| Fiche zone 1 | `python -I Tools/Zones/gen_foret_inondee.py` (`HABILLAGE = True` pour la végétation) |
| Fiche zone 2 | `python -I Tools/Zones/gen_plateau_bunker1.py` |
| Construire un sous-niveau | `Tools/Zones/ue_script.ps1 build_zone.py <foret_inondee\|plateau_bunker1>` |
| Poser relief + sous-niveaux dans L_Ile | `Tools/Zones/ue_script.ps1 appliquer_zones_suivantes.py` |
| Captures (vues de la fiche) | `Tools/Zones/captures_zones.ps1 -Zone <zone> -Prefix z2b_ [-Only vue1,vue2]` (va dans `Desktop\The Forest Custom\captures_zones`) |
| Images par seconde | `Tools/Zones/fps_zone.ps1 -Zone <zone> [-Vues …] [-Quals 3,1,0] [-Extra "Selva after 95 <cmd>"]` |

- Les fiches `fiche_*.json` sont régénérées et ignorées par git.
- Le journal de chaque script est dans `%TEMP%\selva_zones_<script>.log`, celui des fps dans `%TEMP%\selva_fps_<zone>.log`.
- **Ne pas lancer `build_zone` ni `appliquer` pendant qu'un jeu de mesure ou de capture tourne** : le jeu verrouille les `.uasset` et l'enregistrement échoue (« Error moving file »).
- Les végétations passent par `zones_vegetation.py`. Chaque famille y a ses maillages, son mode de taille, ses distances d'affichage, son ombre et sa collision.

## État par zone

### Zone 1 : forêt inondée (várzea) et station Remanso 6 (faite)

- Relief, eau brune et eau noire (matériau double face, car les nappes sont tournées vers le bas), sentiers et station en blocs.
- Nuit locale. Végétation du Rain Forest Pack : 53 860 plantes (canopée, racines, lianes, fromagers, couvre-sol le long des sentiers).
- Captures `z1r_*` (pack) ; anciennes `z1h_*` (packs gratuits).
- **fps avec le pack** (RTX 4060 Ti, 1080p, GPU libre), Épique / Moyen / Bas :

| Vue | Épique | Moyen | Bas |
|---|---|---|---|
| Entrée | 56 | 121 | 191 |
| Station | 55 | 115 | 186 |
| Chenal | 53 | 120 | 195 |

  - Attention : les mesures sont fausses si un autre fil fait tourner un jeu qui rend (on a vu 18 fps en Épique) ;
    `fps_zone.ps1` ne le vérifie pas, `Tools/Zones/libre.ps1` attend qu'aucun autre jeu ne tourne.
  - Sur la station, toutes les instances ne coûtent qu'environ 0,5 ms en Bas.
  - Pour une GTX 1660 Ti, compter environ la moitié en Bas : à peu près 85-95 fps, l'objectif de 60 est tenu.
- **Plantage GPU en Épique : corrigé le 8 déc.** DXGI_ERROR_DEVICE_HUNG, défaut de page dans `RenderVirtualShadowMaps(Nanite) > NodeAndClusterCull`.
  - Cause : le jeu démarre en Bas, et un saut direct Bas (ou Moyen) → Épique plante 3 images plus tard
    (3 sur 3 avec le Rain Forest Pack et le couvre-sol). En passant par Élevé, jamais de plantage.
  - Correctif : `ASelvaCharacter::ApplyQualityLevelsSafe` (Source/Selva/SelvaCharacter.cpp) applique Élevé, puis la
    qualité demandée 1 s plus tard. **Le menu de qualité de feat/pc-leger doit l'appeler aussi** à la fusion.
    Le réservoir de pages des ombres virtuelles est en plus fixé à 2048 à tous les niveaux (`Config/DefaultScalability.ini`) :
    il rendait le plantage plus rare mais ne suffisait pas seul.
  - Fausses pistes écartées : mémoire vidéo pleine, ressources réservées, rastériseur programmable de Nanite.
  - Essai : `Tools/Zones/essai_plantage.ps1 -Runs 4 -Sw 2` (lancement, puis `scal 3` direct à l'entrée de la zone 1).
- Reste à faire :
  - captures finales de nuit et du labo avec les mêmes cadrages ;
  - Fab Megascans Mossy Log et Alder Tree Trunk (accord de Hugo donné ; secondaires depuis le Rain Forest Pack).

### Zone 2 : plateau et bunker 1 (en blocs, construite et appliquée)

- **Bunker** : repère rigide `B(xd, yd)` ancré à la porte (-45, -955).
  - Sol intérieur 59,5 m, porte sur la butte à 71,15 m.
  - Blockhaus plein ; son passage « B-1 » mène au haut de l'escalier intérieur.
  - L'escalier va des marches 30 à 62, de 65,3 m à 59,5 m. Il est fermé en haut par une porte d'acier, avec un passage de retour vers l'extérieur.
  - Salles : sas, radio, armurerie, couloir, dortoir, groupe électrogène, stand de tir de 50 m.
  - Tunnel de x -22 à 50, sans murs de bout, fermé à l'est par une porte d'acier. Ses passages mènent au fond du hangar et en reviennent.
  - Hangar à planeur à l'air libre dans l'encoche à 61 m, bouche est de 20 × 6,4 m, planeur provisoire.
- **Relief** : terre sur le bloc principal et le bas de l'escalier (toit 68,6 + 1,2 m) et sur le tunnel (65,4 + 1,2 m). Il reste au moins 1,5 m de terre au-dessus de chaque plafond (vérifié).
- **Décor** : mât radio, cheminées, barbelés, mirador, piste et sentiers, camps, campements, grotte PG9, caisses, équipement, petits lieux (repères provisoires), et une forêt sèche de 52 040 plantes.
- Captures `z2a_*` : 10 vues, dont bunker_porte, escalier, sas, couloir, hangar, éperon, aerien_plateau et bunker_nuit.
- **Corrigé le 8 déc.** : lumières du clavier et de la porte du haut de l'escalier à 3 (rayon 0,9 m) ; textes en matériau
  une face (`M_Z_Texte`, ils étaient doublés et vus en miroir) ; captures `z2b_*`.
- **Les 4 passages marchent en jeu** (journal `[Passage]`). La sortie du bunker ne se déclenche pas par `tp` (le serveur refuse
  un téléport qui chevauche) mais bien en marchant : `Selva after … walkpath walk SortieB1`.
- **fps avec le pack** plateau_foret / bunker_porte / couloir : Épique 72/64/69, Moyen 131/100/83, Bas 115/128/140.
  En Bas le GPU ne prend que 2 à 3 ms par image : la limite venait du processeur (d'autres fils compilaient et testaient).
- Captures `z2r_*` (pack).
- À faire : sol du plateau (matériau de sol de l'île, fil zone de départ), essai à 2 joueurs.

### Zone 3 : mission en ruine (construite en blocs, 8 déc.)

- Script `gen_mission.py`, sous-niveau `L_Ile_Mission`. Repère rigide `M(xd, yd)` ancré en données (-1300, -460).
- **Rivière** : ruban en pente (eau brune, 40 m de large) d'après `riviere_mission` de `zones_relief.json`, et 56 volumes de nage.
- **Enceinte** en tronçons de 8 m de hauteurs variées (blanc sale), portails, brèches et gravats.
- **Bâtiments** : école (toit tombé à 45 %, pupitres), maison à étage en partie effondrée, annexe en murets, cour carrelée et puits.
- **Église** : nef aux murs de 9 m, fenêtres, porte et oculus, poutres, tôles tombées, bancs, autel ; trois arbres dans la nef et des lianes sur les murs.
- **Clocher carré** penché de 3° vers l'ouest : 7 volées de rampes intérieures (3 m de montée pour 6 m), paliers, beffroi de 21 à 25 m, toit en cône, cloche.
  - En haut : grappin (1) et corde (3) à ramasser.
  - Tyrolienne fixe « Tyrolienne_Clocher » de 417 m (51,7 m vers 6,9 m) jusqu'à un poteau sur l'autre rive. `ASelvaZipline` a reçu `FixedEndB` : une tyrolienne fixe ne se décroche pas et n'est pas sauvée.
- **Cimetière** 4 × 3 (tombes et stèles Megascans, croix de bois provisoires, muret), **verger** de 9 arbres Poly Haven (Island Tree 01/02).
- **Jacarandas** Poly Haven (2 arbres remarquables : coin de la cour, devant l'école).
- **Rivière** : ponton pourri, bac à câble, 4 piles du pont effondré avec dalles tombées.
- **Repères** : sentiers, rubans orange, camps (Brûlés, Enracinés, campement), PG10, PB4, caisses, E18, petits lieux (textes provisoires).
- Végétation : environ 46 000 plantes, hors várzea, plateau, sentiers, rivière, enceinte, cimetière, verger et couloir de la tyrolienne.
- Lumière plus franche : volume de post-traitement `PP_Mission_Lumiere` (exposition +0,35, priorité 55).
- 9 vues : arrivee_sud, cour, nef, clocher_escalier, clocher_haut, ponton_bac, cimetiere, pont_effondre, aerien_mission.
- Appliquée à L_Ile, captures `z3a_*` (la vue `cour` est trop près de la façade, à reprendre).
- **Essais en jeu** : montée du clocher à pied (`walkpath walk Clocher`, 20 points, 105 m en 20 s, jusqu'à 50,6 m) ;
  tyrolienne (`ride`) jusqu'à l'autre rive en 30 s environ.
- **fps avec le pack** arrivee_sud / cour / nef : Épique 63/72/74, Moyen 114/108/99, Bas 198/158/175.
  Le jacaranda Poly Haven (3,9 millions de triangles, feuilles masquées) coûtait 18 ms en Épique avec son ombre : il est sans ombre portée.
- Captures `z3r_*` (pack) ; la vue `cour` reste trop près de la façade.
- À faire : essai à 2 joueurs.

## Bâtiments modélisés par script (8 déc. soir)

Remplacent les blocs, toujours sans rien importer : assemblages de blocs et de maillages générés.
- **Matières** `materiaux_bati.py` : maîtresse `M_Z_Bati`, refaite sur place à chaque construction (ne jamais la supprimer :
  les MI des autres zones la gardent comme parent). Elle porte le grain Megascans en trois plans, des coulures de crasse et de
  la mousse. S'y ajoutent les joints de briques (paramètre `Briques`) et les ondes de la tôle (`Ondes`). `M_Z_Verre` est translucide.
  Les dossiers `Materiaux` sont communs aux 3 zones.
- **Station Remanso 6** `station_remanso6.py` (b28938e) ; **bunker 1** `bunker1_details.py` (9ba32cb) ;
  **mission** `mission_details.py` (54545c1, 408bbc6, fef3f6e) :
  - baies (linteaux, appuis, volets, portes sans collision) ;
  - toits de tôle en ruine ;
  - fronton de l'église ;
  - clocher (chaînes d'angle, cloche, toit en pyramide crevé côté ouest, le côté de la tyrolienne) ;
  - enduit tombé en escalier ;
  - dallages au-dessus du sol (marche de 0,42 m au plus).
- **Pièges** :
  - Sens des faces d'un maillage : la face avant de (v0, v1, v2) a pour normale (v1−v0)×(v2−v0) en mètres monde.
    `F.maillage` retourne les triangles mal tournés. Une nappe vue de dos dans une matière double face est noire.
  - `F.mur` : les baies superposées (étage) se rebouchaient avant le 8 déc. Le défaut est corrigé (colonnes à plusieurs vides).
  - Un bloc décoratif plein au pied d'une porte la bouche (soubassement du clocher). Les décors sont sans collision, sauf ceux sur lesquels on marche.
- **Essais du 8 déc.** :
  - montée du clocher 20/20 ;
  - à deux joueurs (`net_zones.ps1` du scratchpad, hôte `L_Ile?listen` + invité `-SelvaClientCmds`), pour l'invité : passages
    Entrée, Tunnel→Hangar et Hangar→Tunnel, sortie à pied (`walkpath walk SortieB1`), nage dans le chenal noir et dans la
    rivière de la mission, montée du clocher.
  - Le premier essai de la sortie avait échoué : l'invité avait été téléporté trop bas (z 6540), dans une marche. Avec z 6560, c'est OK.
- **Captures** : `z1x/z1w/z1u/z1v/z3v` (station), `z2w/z2y` (bunker), `z3x/z3y` (mission).
- **Reste** :
  - pas d'arcs aux baies ;
  - les ondes de la tôle ne sont qu'un dessin de couleur ;
  - jacarandas Poly Haven ternes (leurs matières ne se compilent pas dans le commandlet) ;
  - Megascans Fab (Mossy Log, Alder Trunk, Coconut) non téléchargés : il faut le oui de Hugo.

## Rappels de fonctionnement

- Langue : français.
- Rapports et liste d'avancement : uniquement par l'outil d'envoi vers la session parente.
- Ne jamais décrire l'histoire au-delà de l'ouverture.
- Profil PC léger obligatoire : au moins 60 fps en Bas sur une GTX 1660 Ti, HISM avec distances d'affichage, pas de Lumen en Bas.
