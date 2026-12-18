# Cache derrière la cascade (zone de départ) et escalade au piolet

Version 1, 2026-12-08. Demande de Hugo : une entrée sur la falaise derrière la cascade du départ, accessible seulement avec le piolet, un mini-boss et un bon butin. Plan : `/mnt/project-files/plans/cache-cascade-plan-v2.png` (v1 validée par Hugo, v2 = sans lumière du jour, demande de Hugo 2026-12-08 13:05 Paris) (script `plans/sources/zones/cache_cascade.py`). [H] = valeur à régler en jeu.

## Idée

On la voit dès le jour 1, on ne peut pas y monter. Le groupe revient avec le piolet (camp d'altitude, milieu de partie). Lieu facultatif, 10 à 15 min, aucun lien avec l'histoire. Il respecte les règles : rien d'obligatoire en discrétion, tout se tue, munitions rares mais pas nécessaires pour le boss.

## Parcours (repère local : 0 m = surface du bassin, cascade de 50 m)

1. **Bassin.** Derrière le rideau d'eau, un creux sombre. Une corniche mouillée part de la rive ouest.
2. **Le Rideau (0 m), ouvert à tous.** Alcôve de 18 x 9 m. Vieille corde d'escalade coupée à 4 m du sol, sac tombé (2 bandages, quelques flèches), griffures fraîches. Le fond est une paroi de **roche à piolet**. Sans piolet : message « Trop lisse. Il faudrait de quoi s'accrocher. » La nuit, on entend gratter au-dessus.
3. **Paroi du rideau, 18 m.** Palier de repos à +9 m. En haut, un point d'ancrage : le premier grimpeur y déroule une **échelle de corde**. Ensuite tout le groupe monte sans piolet (état sauvegardé).
4. **La Fente (+18 à +22 m).** Boyau de 32 m, le bruit de la cascade s'éteint, cocons de sève aux murs. **Point de passage** à l'entrée (règle des grottes : réveil pendu par les pieds).
5. **Le Puits.** Salle ronde de 24 m, haute de 28 m (sol +22, voûte +46), **noire** : aucune lumière du jour (Hugo), seulement lampes et torches des joueurs. Deux pans de roche à piolet mènent à une galerie à +32 m. Arène de l'Aïeule.
6. **La Réserve.** Derrière un mur de cocons qui se taille (hache, machette) ou se brûle (torche). Planque ancienne [H : contrebandiers ou orpailleurs, à caler par le fil scénario, sans en faire un indice].
7. **La cheminée (+50 m).** Boyau tordu, assez coudé pour qu'aucune lumière ne descende. Sortie au piolet sur le plateau, à 30 m de la rivière, en amont de la chute. Vue d'en haut dès le début : une fissure noire dans la roche, trop lisse pour descendre sans piolet. Raccourci vers le plateau et le bunker 1 (une 2e échelle s'y pose).

## Mini-boss : l'Aïeule

Très vieille Entrelacs (design validé `concept-arts/gemini/entrelacs-v3-valide.png`), 2,5 fois plus grande, peau plus sombre, ventre couvert de cocons. Aucune nouvelle créature à valider : on réutilise le modèle Entrelacs v3 à l'échelle, avec une variante de texture.

- Elle court sur les murs et la voûte et reste hors de portée. Elle est tenue par **3 amarres** (grosses racines tendues en travers du puits, à hauteurs différentes : une coupable depuis le sol, une depuis la galerie, une depuis la paroi à piolet).
- Elle lâche des nuages de spores (toux, vision floue) et envoie des petites Entrelacs : 1 / 2 / 3 / 4 selon le nombre de joueurs.
- Chaque amarre coupée la fait tomber : **sonnée 6 s** [H], fenêtre de mêlée. Après la 3e, elle se bat au sol, plus vite, charges et morsures.
- Faiblesse au feu : dégâts x2, une torche brandie la fait reculer. Flèches efficaces sur le ventre. Armes à feu utiles mais pas nécessaires.
- PV x (1 + 0,5 par joueur en plus) [H]. Elle ne sort jamais du puits, même après 15 h. Ne réapparaît pas.

## Butin de la Réserve

- **Réserve de munitions** : 3 caisses. Munitions des armes à feu du jeu [H : quantités pour ~2 combats par arme], flèches à poulies.
- **Soins** : 2 trousses de soins complètes, 6 bandages, antibiotiques [H selon le système de soins].
- **Objet unique : silencieux de pistolet.** Le tir ne s'entend plus au-delà de 15 m [H]. Utile contre les camps et les mutants qui écoutent. Le pistolet est au fond de G5 : le silencieux donne une raison d'y aller si ce n'est pas fait.
- **Hamac** : la Réserve compte comme un abri (réapparition après une mort). Base sûre, eau à 50 m en contrebas.

## Escalade au piolet (code, branche à part)

Comportement du genre, à coder comme mécanique commune (G6, G8 et autres parois).
- Surfaces marquées (composant ou matériau physique « roche à piolet », visuel commun : roche ocre veinée de fissures).
- Piolet en main, face à une surface marquée à moins de 1,2 m : E (ou saut contre la paroi) = mode escalade. ZQSD : monter 1,2 m/s, descendre 1,6 m/s, côté 1 m/s [H].
- Endurance : -6/s en mouvement, -2/s immobile. À 0 : 3 s d'alerte (tremblement, souffle) puis chute. Les paliers rendent l'endurance. Espace = se laisser tomber ou sauter de côté.
- En haut : rétablissement automatique. Descendre : au bord d'une surface marquée, E face au vide.
- Deux mains prises : pas d'arme pendant l'escalade. Piolet utilisable en mêlée faible.
- Point d'ancrage (ASelvaRopeAnchor) : un joueur au piolet pose une échelle de corde, utilisable par tous ensuite, répliquée et sauvegardée.
- Coop : position et état répliqués, serveur autoritaire. Tests sans écran comme les autres suites.

## 3D, étapes suivantes

1. Plan validé par Hugo.
2. Concept arts (Gemini, nouvelle conversation) : le Rideau vu de l'intérieur, la Fente, le Puits avec l'Aïeule, la Réserve. Image de l'Aïeule faite à partir de l'Entrelacs v3 validée.
3. 3D en sous-niveau de L_Ile (méthode des zones suivantes), seulement quand le fil de la zone de départ libère l'éditeur et que feat/zone-depart est fusionnée. Taille réelle de la cascade à relever en jeu pour caler la hauteur.
