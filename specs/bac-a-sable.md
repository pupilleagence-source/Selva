# Bac à sable de test

Niveau plat où tout le contenu du jeu est posé à portée, pour tester sans chercher.

## Lancer

- Double-clic sur `Tools/BacASable/Lancer-BacASable.bat` (jeu en fenêtre, en hôte).
- Ou, depuis n'importe quelle partie (éditeur ou jeu), console (touche ²) : `Bac ouvrir` (ou `Bac ouvrir coop` pour héberger).
- Ligne de commande : `UnrealEditor.exe Selva.uproject "/Engine/Maps/Entry?game=/Script/Selva.SelvaBacGameMode?listen" -game`.

Aucun fichier de carte : la carte vide du moteur est ouverte avec `ASelvaBacGameMode`, qui pose tout au lancement à partir des catalogues. Un objet, un plan, une espèce ou un mutant ajouté au jeu apparaît donc tout seul.

## Disposition (le joueur part de l'origine en regardant +X)

| Où | Quoi |
|---|---|
| Devant (+X) | Un exemplaire de chaque objet du catalogue, en rangées par catégorie (outils, armes, munitions et piles, soins, nourriture et boissons, ressources, objets de collection), étiqueté. Puis 10 bûches, 4 arbres à abattre, 3 mannequins. |
| Derrière (-X) | Chaque plan de construction terminé, étiqueté, puis 4 plans à remplir. |
| À droite (+Y) | Un enclos (murs de 1,3 m) par espèce : capybara, pécari, daguet, tapir, caïman, jaguar, singe (avec deux arbres), fer-de-lance. |
| À gauche (-Y) | Un enclos fermé (murs de 3,8 m) par type de mutant présent dans le build. Les types de la branche des mutants pas encore fusionnée apparaissent d'eux-mêmes après la fusion. |

Les compagnons IA arrivent comme dans une partie normale. Midi figé, mode dieu actif, pas de faune naturelle, pas de cueillette éparpillée, pas de sauvegarde automatique. Navmesh générée au lancement (les murs la coupent : les mutants restent dans leur enclos).

## Commandes (console, agissent sur l'hôte)

| Commande | Effet |
|---|---|
| `Bac aide` | Liste des commandes et des types de mutants |
| `Bac dieu [0/1]` | Aucun dégât, besoins pleins (joueurs et compagnons) |
| `Bac vol [0/1]` | Vol libre sans collision : Espace monte, Ctrl descend, Maj accélère |
| `Bac vague [N] [type]` | N mutants (5 par défaut, Greffés) à 15-25 m |
| `Bac animal <espèce> [N]` | Animaux à 8 m devant (capybara, pecari, daguet, tapir, caiman, jaguar, singe, serpent) |
| `Bac zone <nom>` | Téléporte : depart, objets, construction, plans, faune, mutants |
| `Bac kit` | Armes, munitions, soins dans le sac (limite de poids) |
| `Bac jour` / `Bac nuit` / `Bac temps` | Midi figé, nuit figée, reprise du cycle |
| `Bac calme [0/1]` | Fige les mutants (`Selva.AI.Freeze`) |
| `Bac tuer` | Tue tous les mutants |
| `Bac reset` | Remet tout le contenu à neuf |
| `Bac test` | Vérification automatique, résultats `[Bac]` au journal |

Les commandes existantes restent valables (`Selva giveitem Stone 5`, `Selva.AI.Spawn`, `Selva faune ...`).

## Test sans écran

`-SelvaBacTest=30 -SelvaBacTestQuit` : vérifie au bout de 30 s que chaque objet, plan, espèce et mutant est en place, que la navigation relie le départ aux enclos de faune et pas l'intérieur d'un enclos de mutant, et que le mode dieu arrête les dégâts.

## Limites

- Décor fixe (sol, murs, panneaux) construit sur chaque machine, pas répliqué ; le contenu, lui, est répliqué.
- Les commandes `Bac` agissent sur l'hôte ; un invité utilise `Selva fly`, `Selva giveitem`...
- Sans les packs Fab du dossier (worktree), le personnage et les bûches prennent leur forme de repli.
- Les singes sont arboricoles : l'un peut rester dans un arbre de l'enclos.
