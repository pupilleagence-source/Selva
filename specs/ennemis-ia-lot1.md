# IA ennemie, lot 1 (socle) : état et intégration

Branche `feat/mutants-lot1`. Code seulement : aucune carte ni asset modifié.

## Ce qui est en place

| Classe | Rôle |
| --- | --- |
| `ASelvaEnemyCharacter` | Ennemi répliqué : mannequin Epic teinté, racines en cylindres, lampe frontale, état court `Selva.AI.State.*`, compteur d'attaques, mort (lampe éteinte, corps 30 s). |
| `USelvaEnemyArchetype` | Fiche d'un type (Data Asset). Sans asset : `GetDefaultGreffe()` (60 PV, 12 dégâts, 1,80 m). |
| `USelvaHealthComponent` | Vie répliquée, zones de dégâts par os. |
| `ASelvaEnemyAIController` | Hôte uniquement. Vue, ouïe, dégâts ; mémoire courte ; rôder, cri d'alerte qui prévient les mutants à 30 m, chasser, frapper, chercher la cible perdue. Navigation si NavMesh, sinon guidage direct avec évitement. |
| `FSelvaTask_Wander/Hunt/Strike`, `FSelvaCondition_HasTarget/CanStrike` | Tâches StateTree qui appellent les mêmes étapes. Sans StateTree dans la fiche, le contrôleur fait le même parcours en C++. |

Bruits : pas des joueurs (course 15 m, marche 5 m), coup de hache sur un arbre (25 m), sur un ennemi (15 m).
Coup de hache sur un Greffé : 20 dégâts (3 coups), même portée et même endurance que sur un arbre.

## À faire par le fil de l'éditeur

1. Redémarrer l'éditeur : deux plugins activés (StateTree, GameplayStateTree), nouveaux modules.
2. Conseillé : un `NavMeshBoundsVolume` sur la zone jouable de L_Sandbox (sans lui, guidage direct, qui marche mais contourne mal les gros obstacles).
3. Facultatif : un StateTree `ST_Greffe` (schéma StateTree AI Component) branché sur `DA_Greffe`, selon l'en-tête de `SelvaStateTreeTasks.h`.

## Tests

- Console : `Selva.AI.Spawn 3`, `Selva.AI.Kill`, `Selva.AI.Freeze`, `Selva.AI.Debug`.
- `DebugCommand` du personnage : `aispawn 3`, `aikill`.
- Deux processus : lancer l'hôte avec `-SelvaTestAI=3` (3 Greffés 10 s après le lancement).

Test du 2026-12-04 (hôte + invité sans écran, L_Sandbox) : les 3 Greffés apparaissent à 12-18 m, l'un crie, les trois chassent et frappent l'hôte puis l'invité, aucun avertissement. Reste à vérifier à l'écran : fluidité chez l'invité et 60 i/s.
