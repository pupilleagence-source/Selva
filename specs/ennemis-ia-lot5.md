# Ennemis, lot 5 : mémoire de la forêt

Code : `SelvaForestMemory` (sous-système de l'instance de jeu, hôte), appels dans
`SelvaEnemyAIController` (WitnessTactics, TickProwl), feux de test à durée dans `SelvaLightSubsystem`.

## Compteurs

- Six tactiques : feu, pièges, tir, hauteur, base, voix.
- Un compteur ne monte que si un mutant voit la tactique (témoin). Rien n'est appris dans une
  fumée épaisse : `AddSmokeZone(centre, rayon, durée)` ou tout acteur marqué « SelvaSmoke » (pour la
  future liane langue-de-feu).
- Seuils des trois réponses : 3, 7, 12.
- Baisse lente : après 30 min de jeu sans voir la tactique, 1 point par tranche de 30 min.
- Chaque usage n'est compté qu'une fois (un feu donné, un perchoir par joueur et par 2 min).

## Ce qui est déjà vu par les mutants

- Feu : un joueur vu dans la lueur d'un feu de camp (chaque feu compte une fois).
- Hauteur : un joueur vu perché à plus de 3 m au-dessus, à moins de 15 m.
- Pièges, tir, base, voix : `RecordWitnessed(tactique, témoin, lieu, clé)` à appeler par ces
  systèmes quand ils existeront.

## Réponses branchées

- Feu 1 : au lieu de rôder au bord de la lueur, les mutants se postent dans le noir à 3 m de plus,
  immobiles, et attendent. Dès que le feu meurt, ils attaquent.
- Les autres niveaux se lisent par `GetResponseLevel(tactique)` pour les lots suivants (Gorgé et
  mottes de terre pour feu 2, pierres pour feu 3, etc.).

## Sauvegarde

- Emplacement à part « SelvaForestMemory », écrit à chaque changement. Recharger une partie
  n'efface rien.
- Règle « un rechargement fait gagner au plus une réponse » : la future sauvegarde de partie garde
  `GetLevelsSnapshot()` et appelle `OnGameLoaded(niveaux)` au chargement.

## Commandes et options

- `Selva.AI.Memory [show|reset|set feu 3|smoke Rayon Durée]`.
- Lancement : `-SelvaMemoryReset`, `-SelvaTestMemFires=N` (N feux de 22 s aux pieds de l'hôte, un
  toutes les 25 s).

## Test de fin de lot

Partie à 2 sans rendu, 4 Greffés, phase de pic gardée, 4 feux successifs. Les feux 1 et 2 sont vus
et les mutants rôdent au bord. Le feu 3 n'est pas compté, car le groupe se reposait loin et ne l'a
pas vu. Au feu 4, la forêt apprend (réponse 1) : les trois mutants attendent dans le noir, puis
attaquent dès que le feu s'éteint. Relancé sans effacer, la mémoire est relue (feu 3, r1) et ils
attendent dès le premier feu.
