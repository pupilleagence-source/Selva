# Vie, endurance, sommeil et compétences

Demande de Hugo (5 déc. 2026) : barres de vie et d'endurance, régénération naturelle de toute la vie
en une minute environ quand on a mangé, bu et dormi, ralentie par chaque besoin qui manque, arbre de
compétences simple (vitesse, robustesse, force, physique, santé, chance), gilet à plaques gardé
comme réduction de dégâts (pas d'armure façon Sons of the Forest).

## Besoins et régénération (USelvaSurvivalComponent)

| Besoin | Se vide en | Se remplit |
|---|---|---|
| Faim | ~40 min (x2 en sprint) | manger |
| Soif | ~25 min (x2 en sprint) | boire |
| Sommeil (nouveau) | ~60 min (un cycle jour-nuit et demi) | dormir sur un couchage (E) |

- Régénération : toute la barre de vie en 60 s quand les trois besoins sont à 50 % ou plus.
- Chaque besoin compte pour un tiers. Entre 50 % et 15 % sa part baisse, sous 15 % elle est nulle.
  Trois besoins bas : la vie ne remonte plus.
- Pas de régénération pendant 5 s après un coup, ni à terre, ni si la faim ou la soif est à 0
  (on perd alors de la vie, comme avant).
- Sommeil à 0 : l'endurance revient deux fois moins vite (barre grisée).
- Les compagnons IA n'ont pas de besoin de sommeil.

## Expérience et niveaux (USelvaSkillsComponent, sur le PlayerState)

- Paliers : 100 XP pour le niveau 2, puis +50 à chaque niveau (100, 150, 200...). Niveau 31 =
  24 750 XP, 30 points, tout au maximum.
- 1 point par niveau. 6 compétences x 5 rangs.
- Gains : ennemi tué = la moitié de sa vie max (15 à 150), animal = un quart (5 à 40), arbre
  abattu 6, fabrication 4, construction 1 par ressource posée et +10 à la dernière, lieu découvert
  25 pour tout le groupe.
- Par personnage : chaque joueur et chaque compagnon a les siens. Gardés à la mort, dans la
  sauvegarde et au passage de grotte. Les compagnons dépensent seuls (Santé, Force, Robustesse,
  Physique, Vitesse, Chance, à tour de rôle).

| Compétence | Par rang | Au rang 5 |
|---|---|---|
| Vitesse | +3 % de vitesse de déplacement | +15 % |
| Robustesse | -5 % de dégâts subis (après le gilet) | -25 % |
| Force | +8 % de dégâts de mêlée et de coupe du bois | +40 % |
| Physique | +10 % d'endurance max et de récupération, +3 kg | +50 %, +15 kg |
| Santé | +10 PV max, +10 % de régénération | 150 PV, +50 % |
| Chance | 6 % : un objet de plus (cueillette, dépeçage), munition gardée (flèche, harpon, cartouche) | 30 % |

## Armure

Le gilet à plaques de l'équipement reste la seule armure : -10 % de dégâts, chaque plaque absorbe
70 % du coup jusqu'à se briser, pas contre le feu. La Robustesse s'applique ensuite.

## Interface

- En bas à gauche : barre de vie (rouge, PV écrits), barre d'endurance (jaune, grise si le sommeil
  manque), au-dessus le niveau, l'expérience, les points à placer (K) et l'état de la récupération
  (« récupère », « récupère lentement (faim, sommeil) », « pas de récupération »).
- Faim, soif et sommeil en anneaux à droite des barres (apparaissent quand ils bougent ou sont bas).
- K : panneau des compétences. Clic sur une ligne ou touches 1 à 6 pour placer un point.

## Commandes de test

`Selva skills`, `Selva xp N`, `Selva skill vitesse|robustesse|force|physique|sante|chance`,
`Selva skillreset`, `Selva needs vie faim soif sommeil`, `Selva ui skills`, `Selva skilltest`
(L_Sandbox, sans écran : 27 vérifications).
