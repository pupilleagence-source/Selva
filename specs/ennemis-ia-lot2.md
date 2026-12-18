# IA ennemie, lot 2 : lumière, feu et regard

Branche `feat/mutants-lot2`, posée sur `main` (lot 1 et cycle jour-nuit déjà fusionnés). Code seulement : aucune carte ni aucun asset touché.

## Ce que fait le lot

| Situation | Réaction | Où le régler |
|---|---|---|
| Lampe d'un joueur visible au loin | Le Greffé vient voir au pas rapide, sans crier, jusqu'à voir le joueur (puis cri et chasse). La nuit, la lampe attire de plus loin (agressivité de nuit du GameState). | Fiche : `LampReaction`, `LampAttractMultiplier` ; lampe : `FlashlightAttractRange` |
| Torche brandie à moins de 2,6 m | Le Greffé recule d'un pas en la fixant, puis revient (au plus une fois toutes les 2 s). | Fiche : `TorchReaction`, `TorchBackAwayDistance` |
| Feu de camp terminé | Aucun Greffé n'entre dans sa lueur (4,5 m). Si la cible y est, ils rôdent au bord, s'arrêtent, la fixent, repartent. Pas de coup tant qu'elle reste dans la lueur. | Fiche : `FireReaction`, `FireProwlMargin` ; rayon : `USelvaLightSubsystem::CampfireRefugeRadius` |
| Veilleur pris dans un faisceau | Il se fige net (animation arrêtée, coup en préparation annulé) tant qu'il est éclairé, et retient qui tient la lampe. Les doigts de sa main se referment un par un. | Fiche : `LampReaction = FreezesInBeam` |
| Souriant | Immobile tant qu'un joueur le regarde. Le premier regard « marque » le joueur. Dès que plus personne ne le regarde (0,15 s de délai), il fonce à 20 m/s vers le marqué le plus proche et s'arrête net s'il est revu. Contact : 35 dégâts puis 3 s de repos (la saisie et la mise à terre viennent au lot 4). | Fiche : `SprintSpeed`, `DepartDelay`, `ContactDamage`, `ContactCooldown` |

## Pièces

- `USelvaLightSourceComponent` + `USelvaLightSubsystem` (SelvaLightSubsystem.h) : registre des lumières. `IsLit(point)`, `IsInBeam(acteur)`, `FindFireRefuge`, `FindNearestFire`, `GetAttractingLights`, `IsHoldingTorch`. Les feux de camp sont relevés une fois par seconde parmi les `ASelvaBuildSite` dont la fonction active est « Feu » : le code de construction n'est pas modifié.
- `USelvaPlayerLightComponent` (sur le joueur, accroché à la caméra) : **L** allume ou éteint la lampe, **T** brandit ou range la torche. Provisoire en attendant les objets d'inventaire. État répliqué, touches ajoutées d'elles-mêmes pour le joueur local. Intensités à l'échelle des cartes (lampe 150 lm, torche 80 lm, comme la frontale à 90 lm) : à régler à l'œil.
- `USelvaWatchSubsystem` + `USelvaWatchReporterComponent` (SelvaWatchSubsystem.h) : condition générique « est regardé ». Chaque joueur envoie à l'hôte, 10 fois par seconde, les mutants sensibles au regard qu'il voit à l'écran sans obstacle ; l'hôte revalide (cône large et trace) et marque. Testé : les rapports de l'invité sont bien validés par l'hôte.
- Fiches en code : `USelvaEnemyArchetype::GetBuiltIn("greffe" | "veilleur" | "souriant")`, répliquées par leur nom. Nouveaux champs : `Behavior`, `BodyWidthScale`, `MaxAcceleration`, `HiddenBones`, `Shapes` (formes simples avec pose « figée »).
- États répliqués nouveaux : `Selva.AI.State.Frozen`, `Lured`, `Recoil`, `Prowl`, `Rush`.
- StateTree : conditions « Selva Est regardé », « Selva Dans le faisceau », « Selva Cible près du feu » ; tâches « Selva Figé », « Selva Souriant ». Sans StateTree, le cerveau natif fait tout.

## Apparences provisoires

- **Veilleur** : 2,40 m, corps aminci, bras et tête cachés, une grande main ouverte à la place de la tête avec trois yeux dans la paume et une plaie ouverte. Les doigts se referment un par un dans le faisceau.
- **Souriant** : mannequin pâle, sourire trop large et trop blanc, deux yeux noirs. Il garde la pose où on l'a surpris (animation figée).
- Formes attachées à la capsule (pas aux os) : stables mais elles ne suivent pas la tête quand l'animation bouge. À remplacer par les vrais modèles au lot 7.

## Tester en jeu (éditeur, PIE à 2 joueurs)

Commandes console (hôte ou invité, elles agissent sur l'hôte) :

- `Selva.AI.Spawn 2 souriant` puis `Selva.AI.MarkAll 1` : deux Souriants ; regarder, se retourner.
- `Selva.AI.Spawn 2 veilleur` puis touche **L** et viser : il se fige, les doigts se ferment.
- `Selva.AI.Fire 450` : feu fictif (refuge) à vos pieds, puis `Selva.AI.Spawn 3` : ils rôdent au bord.
- Touche **T** avec des Greffés proches : ils reculent.
- `Selva.AI.Light lamp all` : lampe de tous les joueurs ; `Selva.AI.Debug 1` affiche « faisceau » et « regardé ».

Test sans écran à deux processus : options `-SelvaTestAIType=veilleur|souriant`, `-SelvaTestFire=900`, `-SelvaTestLight=lamp|torch`, `-SelvaTestMark`, `-SelvaTestAIFront`, `-SelvaTestAIDist=3200` en plus de `-SelvaTestAI=N`.

## Limites connues

- Sans NavMesh (aucune carte n'en a), le guidage direct évite la lueur du feu. Avec un NavMesh, le chemin calculé par le moteur peut la couper : il faudra un NavArea « feu » au lot 3.
- Le marquage est perdu quand un joueur meurt (nouveau pion).
- Le regard ne tient pas compte de la lumière (voulu par le plan) ni du brouillard.
- Fluidité et rendu à 60 images/s non vérifiés sans écran : à regarder en jeu.
