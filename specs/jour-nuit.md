# Cycle jour-nuit (branche feat/day-night)

## Ce que fait le code

- **Horloge répliquée** dans `ASelvaGameState` : le serveur ne réplique qu'une ancre (heure de jeu à un instant serveur, durée du cycle, pause). Chaque machine calcule l'heure seule, tout le monde voit la même. Testé à deux processus : crépuscule, nuit, aube et passage au jour 2 arrivent en même temps chez l'hôte et l'invité.
- Cycle de 40 min par défaut (`DayNightCycleSeconds = 2400`). Phases : aube 5 h, lever 6 h, plein jour 7 h, crépuscule 19 h, coucher 20 h, nuit noire 21 h. La nuit dure 8 h de jeu (environ 13 min). La partie commence à 8 h.
- `CurrentDay` change **à l'aube** (survivre à la nuit fait passer au jour suivant). Le HUD affiche « Jour N · HH:MM » en haut à droite et « Jour N » en grand à l'aube.
- Lunaison de 8 jours : pleine lune vers le jour 3, nuits presque noires vers le jour 7.
- **`ASelvaDayNightCycle`** (pilote visuel, non répliqué, une instance par machine) : course du soleil, couleur orangée à l'horizon, coupure de l'ombre du soleil la nuit (une seule lumière directionnelle projette des ombres à la fois), **lune** (2e lumière d'atmosphère avec disque visible, lumière froide), lumière du ciel, **brouillard plus dense la nuit et brume du petit matin**, **post-traitement de nuit** (exposition bridée pour que la nuit reste vraiment sombre, couleurs froides et désaturées, vignette, grain).
- Les valeurs de **midi sont lues dans la carte au lancement** : l'orientation et l'intensité du soleil posées dans l'éditeur restent la référence.
- Si aucun `SelvaDayNightCycle` n'est posé dans la carte, le GameState en crée un automatiquement : le cycle marche déjà sur L_Jungle et L_Sandbox sans rien toucher.

## Intégration dans L_Jungle (fil de l'éditeur)

1. Fusionner `feat/day-night` dans main, éditeur fermé. Conflit possible seulement si une autre branche a touché `SelvaGameState.h`.
2. Recompiler, rouvrir l'éditeur.
3. Dans L_Jungle : poser un acteur **SelvaDayNightCycle** (n'importe où). Ses champs Sun / SkyLight / Fog peuvent rester vides (recherche automatique), ou pointer sur les acteurs de la carte s'il y en a plusieurs.
4. Vérifier que le **DirectionalLight** (soleil) et le **SkyLight** sont en **Movable**. Sinon le code les passe en Movable au lancement avec un avertissement au journal, mieux vaut le corriger dans la carte.
5. Le soleil doit avoir « Atmosphere Sun Light » coché, index 0 (la lune prend l'index 1). La carte doit avoir un **SkyAtmosphere** pour voir le ciel virer au crépuscule et le disque de la lune.
6. Le volume de post-traitement de la carte doit rester en exposition **automatique** (histogramme ou basique). En exposition manuelle, la nuit sera noire complète.
7. Si le SkyLight n'est pas en capture temps réel, le code baisse son intensité la nuit (`NightSkyLightScale`). La capture temps réel est conseillée (le ciel s'assombrit seul) ; dans ce cas le code remonte son intensité la nuit (`NightSkyRealTimeBoost`, x4 par défaut), sinon il ne reste aucune lumière ambiante sous les arbres.
8. Réglages de l'ambiance sur l'acteur, catégorie « Selva|Jour et nuit » : `NightExposureMinEV` (plus haut = nuit plus noire, -4 par défaut, réglé en jeu sur L_Jungle), `MoonFullIntensity` (1 lux, pour un soleil de midi à 9 lux), `MoonlessFraction` (0,35), `NightFogDensityScale`, `DawnMistDensityScale`, `NightSaturation`, `NightTint`, `NightVignette`, `NightFilmGrain`. Les heures et la durée du cycle sont sur le GameState (valeurs par défaut de la classe).
9. Le soleil ne bouge que par pas de 0,2° (`RotationStepDegrees`) pour ne pas invalider les ombres virtuelles à chaque image. Mesurer les i/s de nuit et de jour après intégration.

À ajouter plus tard côté contenu : étoiles (matériau de ciel), sons d'ambiance de nuit, lumière du briquet.

## Commandes de test (console, hôte)

- `Selva time` : affiche heure, phase, obscurité, lune.
- `Selva time 22` ou `Selva time 5:30` : avance jusqu'à cette heure (jamais en arrière).
- `Selva time night` / `Selva time day` / `Selva time skip` (sommeil jusqu'à 6 h 30, jour suivant).
- `Selva time len 120` : cycle complet de 120 s. `Selva daycycle 120` fait la même chose (même horloge, met aussi à jour la durée de pourrissement).
- `Selva time pause` / `Selva time play`.

## Brancher le reste du jeu

- Accès : `ASelvaGameState::Get(this)`.
- Lecture : `GetTimeOfDay()` (0 à 24), `GetDayPhase()`, `IsNight()`, `GetNightAlpha()` (0 jour, 1 nuit, transition douce), `GetMoonBrightness()`, `GetTotalGameHours()` (monotone, saute en avant au sommeil).
- Événements, émis sur chaque machine : `OnDayPhaseChanged` / `OnNewDay` (Blueprint) et `OnDayPhaseChangedNative` / `OnNewDayNative` (C++).
- **Greffés (feat/mutants-lot1)** : multiplier par `GS->GetNightAggressionMultiplier()` (1 le jour, `NightAggression` = 1,6 en pleine nuit) la portée de vue et d'ouïe, l'envie d'attaquer, la vitesse de poursuite, la taille des groupes et le nombre d'apparitions. S'abonner à `OnDayPhaseChangedNative` côté serveur pour déclencher une patrouille ou une vague à la tombée de la nuit.
- **Viande** : la pourriture utilise toujours `DayNightCycleSeconds` et le temps serveur, ce qui suit bien un cycle complet. Limite connue : dormir (`time skip`) fait avancer l'horloge mais pas la pourriture. Pour corriger plus tard, stocker l'échéance en heures de jeu (`GetTotalGameHours() + 24`) plutôt qu'en temps serveur.
