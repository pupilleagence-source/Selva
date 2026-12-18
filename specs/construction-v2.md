# Construction v2 (branche feat/construction-2)

Suite de la construction par plan (`construction-par-plan.md`). Même principe : le plan se pose gratuitement,
chacun y apporte les ressources pièce par pièce (E), l'hôte décide de tout. Formes provisoires (formes simples
du moteur et bûche Megascans), implémentation originale.

## Ressources
- Bûches (portées à bras, 2 max), bâtons, pierres et **corde** (nouvelle ressource `ESelvaResource::Rope`,
  objet `Rope` de l'inventaire au poids). Chaque pièce d'une recette demande une ressource précise.
- Les compagnons IA ne montent que les recettes sans corde (règle existante « ressources simples »).

## Recettes ajoutées (livre B)
| Onglet | Recette | Rôle |
|---|---|---|
| Murs et sols | Fondation 3x3 m | piliers de pierre, aimantée, reçoit murs, portails, escalier |
| Murs et sols | Plancher d'étage 3x3 m | posé sur le haut des murs : étage ou toit plat |
| Murs et sols | Escalier | sur une fondation, 4 sens, monte au plancher d'étage (2,34 m) |
| Murs et sols | Portail | double battant de 3 m, E ouvre/ferme (répliqué) |
| Stockage | Porte-bâtons (30), Porte-pierres (30) | E range ou reprend par 5, le tas se voit |
| Stockage | Coffre (60 kg) | objets partagés par tous, répliqué |
| Feu et repos | Séchoir à viande (6) | viande/poisson crus séchés : « Viande séchée » ne pourrit jamais |
| Feu et repos | Récupérateur d'eau (6 gorgées) | se remplit, vite sous la pluie |
| Défenses | Collet | tue le petit gibier (PV max <= 80), réarmé avec 1 bâton |
| Défenses | Pieux à ressort | 150 dégâts au gibier ou au Greffé, réarmé avec 1 bâton |
| Défenses | Piège à mutant | Greffé immobilisé 10 s et blessé (8 PV/s), réarmé avec 1 corde |

Recettes existantes modifiées : Mur (aimanté, rôle mur), Porte (rôle bord), Pieux (blessent au contact),
Barricade (400 PV).

## Aimantation (grille de 3 m)
Rôle de recette `ESelvaSnapRole` : Foundation, Wall, Floor, Stairs, Edge. Points d'accroche calculés en code
(`ASelvaBuildSite::GetSnapSockets`) :
- fondation / plancher : 4 bords (murs, portes, portails ; face retournable), 4 voisins du même rôle, le dessus
  (escalier, quart de tour au plus près de la visée) ;
- mur : son sommet (autre mur) et, de chaque côté, un plancher d'étage.
À moins de 1,6 m (et 2,6 m en hauteur) d'un point libre, le plan s'y cale : place et angle imposés, pas de
contrôle de sol (on bâtit sur les structures et à l'étage). Refus si la place est prise par une pièce du même
genre ou si un arbre / rocher gêne. Même calcul chez le client (aperçu) et sur l'hôte (validation).
Le plancher d'étage n'existe qu'aimanté. Sans point proche, fondation, mur et portail se posent au sol comme avant.

## Couchage
Déjà là : E = dormir (sommeil, endurance, sauvegarde) et le dernier lit devient le point de réapparition.

## Points de vie, dégâts, réparation, démontage
- PV par structure terminée : recette `MaxHealth`, sinon 60/bûche, 12/bâton, 25/pierre, 10/corde.
- Dégâts par `TakeDamage` (créatures, feu, explosions) ; **les coups des joueurs sont ignorés** (pas de tir ami
  sur les bases). À 0 PV la structure s'écroule : rien n'est rendu, le contenu (coffre, séchoir, râteliers) tombe.
- E sur une structure abîmée : réparation avec 1 unité de sa ressource principale (rend 1,5 fois sa part des PV).
- C maintenu : démontage, rend la moitié du coût (arrondie au-dessus) multipliée par la solidité restante, plus
  tout le contenu.
- Barricade de grotte : 400 PV ; détruite, l'emplacement se rouvre. `ASelvaBuildSite::FindBarricadeOn(Socket)`
  donne le chantier d'un emplacement : à brancher sur `ASelvaBarricadeSocket::ApplyWear` après la fusion de
  feat/mutants-suite (usure des barricades par les mutants).

## Interaction
- E coffre : range la pile choisie (Tab) ; Ctrl+E (accroupi) ou équipement de départ choisi : tout reprendre.
- E séchoir : prend ce qui est sec, sinon suspend la viande et le poisson crus.
- E récupérateur : remplit la gourde vide ; Ctrl+E : boire (25).
- E piège déclenché : réarmer.
- HUD : solidité si abîmé, contenu, invites.

## Réseau et sauvegarde
- `USelvaStructureStateComponent` sur chaque chantier : PV, coffre, séchoir, eau, piège armé, répliqués à tous
  (chantier dormant, réveillé à chaque changement ; l'eau ne réveille qu'à chaque gorgée entière).
- Sauvegardé par le mécanisme existant des composants (`ISelvaSaveable`) : durées restantes, pas d'heures
  serveur ; format des fiches inchangé.

## Réglages de test
- `selva.Construction.Rain 1` : il pleut (en attendant une météo).
- `selva.Construction.DryingSeconds N` : durée de séchage (défaut : un quart de cycle jour-nuit).

## Tests
- `Selva construction2test` (L_Sandbox, hôte, sans écran).
- Réseau à deux processus : hôte `Selva c2 netsetup`, invité `-SelvaClientCmds` avec `c2net check`,
  `c2 gonear <Recette>`, `c2net use <Recette> [Objet] [alt]`, `c2net repair <Recette>`.
- Résultats (8 déc.) : construction2test 81 OK / 0 échec ; buildtest 0 échec ; réseau : l'invité voit les
  7 constructions (PV, eau, piège), vide le coffre, ouvre le portail et répare un mur (240 -> 330 PV), tout
  répliqué.

## Provisoire / reste
- Visuels en formes simples ; pas d'animation de piège.
- Pas de météo : pluie simulée par la variable console.
- Les Greffés de main ne s'en prennent pas encore aux murs (usure des barricades sur feat/mutants-suite).
