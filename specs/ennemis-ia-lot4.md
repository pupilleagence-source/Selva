# Ennemis, lot 4 : à terre et capture

Code : `SelvaDownedComponent` (sur le joueur), `SelvaCaptureSubsystem`, `SelvaCaptureCamp`, et des
branchements dans `SelvaSurvivalComponent::ApplyDamage`, `ASelvaCharacter` (composant + vitesse),
`ASelvaGameMode` (mort, réapparition), `ASelvaEnemyAIController::TickDrag`.

## À terre

- Vie à 0 : le joueur tombe à terre au lieu de mourir. Il rampe (12 % de la vitesse), sa caméra
  descend au ras du sol, il ne prend plus de dégâts.
- Un allié a une minute pour le relever : maintenir H à côté de lui pendant 4 s. Il se relève avec
  30 points de vie.
- Un mutant le saisit et le traîne à 15 m, à l'opposé des joueurs debout et des feux. Frapper ce
  mutant le fait lâcher. Un joueur n'est traîné qu'une fois par chute ; les autres mutants vont
  chercher ceux qui sont encore debout. Plus aucun coup sur un joueur à terre.
- Personne ne l'a relevé au bout de la minute : il meurt, puis réapparaît (voir plus bas).

## Mort et réapparition

Règle de Hugo du 4 décembre, déjà codée par la survie et gardée telle quelle :

- Mort en surface : réapparition au dernier abri (couchage), sinon au point de départ. Tout sauf le
  kit de départ (briquet, couteau, GPS) reste dans le sac, sur le lieu de la mort.
- Mort en grotte, avec un point de passage : réveil pendu par les pieds à ce point de passage (le
  sac y reste). Maintenir H 3 s pour couper la liane.

## Camp de capture (séquences scénarisées seulement)

Désactivé par défaut. Il reste dans le code pour une séquence écrite (activé par
`Selva.Capture.Test enable 1` ou `-SelvaTestCapture=camp`) :

- réveil dans la cage du camp le plus proche (à moins de 400 m), avec 15 % de vie, sac caché dans
  le camp ;
- sans camp posé dans la carte, un camp des Brûlés provisoire en blocs gris est posé par le code à
  20-60 m, sur la navigation (cage, feu, tentes, caisses, postes de garde) ; les cartes ne sont pas
  modifiées ;
- évasion : H 6 s contre la pierre pour le lien, H devant la porte (5 s de l'intérieur, 2 s pour un
  ami de dehors), sortir du camp (25 m) ;
- le camp apprend : après chaque évasion, le sac change de cachette et un poste de garde s'ajoute.

## Pas encore fait (vient avec les clans)

- Pour le camp scénarisé : gardes, rondes, alarme, être repris en route.
- Objets clés jamais perdus : à vérifier dans `DropIntoBag`.
- Les Pendus autour de la liane en grotte.
- Animation du joueur à terre ou pendu : pour l'instant seules la caméra et la vitesse changent.
- La touche H est provisoire.

## Commandes et options

- `Selva.Capture.Test down|die|help|helpoff|revive|free [host|client|all]`
- `Selva.Capture.Test enable 0|1`
- `Selva.Capture.Test time Secondes`
- Lancement :
  - `-SelvaDownedTime=8` raccourcit la minute de relevé ;
  - `-SelvaTestCapture=revive` : l'invité tombe, l'hôte le relève ;
  - `-SelvaTestCapture=camp` : active le camp, l'hôte tombe, meurt, se réveille au camp et s'évade seul.

## Tests (2 joueurs, sans rendu)

- Relevé : l'invité tombe, l'hôte le rejoint et le relève en 4 s, avec encore 50 s sur la minute.
- Traînage : 3 Greffés au pic. Un joueur tombe et un mutant le saisit, le traîne puis le lâche dans
  le noir. Les autres mutants vont sur le joueur debout.
- Camp : chute, minute écoulée, mort. Le camp est posé à 60 m et le sac y est caché. Le joueur se
  réveille ligoté, se détache en 6 s, crochète la porte en 5 s et sort du camp. Cela fait 17 s du
  réveil à la sortie, avec un déplacement de test ; il faut moins de 10 min.
