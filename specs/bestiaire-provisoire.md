# Bestiaire provisoire : Entrelacs et Souche

Code : deux fiches en code dans `SelvaEnemyArchetype.cpp` (« entrelacs », « souche »), le nuage
`ASelvaSporeCloud`, et des ajouts dans `ASelvaEnemyCharacter` (bras, champignons, spores) et
`ASelvaEnemyAIController` (fuite devant la lampe, course par à-coups, enracinement, saisie).
Apparence en formes simples (le mannequin est caché), comme pour le Veilleur et le Souriant.

## Entrelacs (1,50 m, 3 m d'envergure)

- Torse humain couché, tête pendante, six bras et trois jambes tressés de racines, trois
  champignons en console sur le dos.
- Court par bonds très rapides (9,5 m/s) coupés d'arrêts nets. Apparaît par deux.
- Un coup reçu libère un nuage de spores de 3,5 m pendant 8 s : la vue se brouille dans le nuage
  (flou, assombri, teinte brune) et le joueur tousse toutes les 1,2 s, un bruit que les mutants
  entendent à 15 m. On ne peut pas retenir son souffle.
- Fuit une lampe braquée sur lui à moins de 15 m : il sort du faisceau, de côté.
- La torche le fait reculer, et le feu brûle ses champignons : ils noircissent, plus de spores.

## Souche (3,20 m, impressionnante : une seule à la fois)

- Tronc de chair et d'écorce, dix bras, quatre jambes, trois visages, quatre champignons.
- Marche lentement. Quand sa cible arrive à portée, elle s'enracine et ne bouge plus.
- Ses bras saisissent tout à 4 m autour d'elle : dégâts, et le joueur est tiré vers le tronc.
- Un coup de face tombe sur un bras, qui est coupé (pas de dégâts au tronc). Les bras repoussent un
  par un toutes les 20 s. Sans bras, elle ne saisit plus. Le tronc ne se blesse que de côté ou de
  dos : en coop, l'un attire les bras, l'autre frappe le tronc.
- Ses spores (4,5 m) réveillent les mutants à 25 m et les envoient sur celui qui l'a frappée.
- Elle fuit la lampe (lentement), recule devant la torche, et le feu brûle ses champignons.

## Pas encore fait

- Entrelacs sur les parois et les plafonds (il faut un mouvement d'araignée), et le tir dans les
  bras qui le fait tomber du plafond.
- Spores qui gênent la vue en surface comme en grotte : le flou est le même partout.
- Bruit de toux et sons des créatures (aucun son pour l'instant), animations.
- Souche qui bloque une galerie et passe ses bras dans les passages voisins : à poser à la main
  dans les grottes.
- Les deux types sont réservés aux grottes (palier de sortie 3) : le directeur ne les fait pas
  encore apparaître.

## Tests (2 joueurs, sans rendu)

Option de lancement `-SelvaTestBestiary=entrelacs|souche`, ou `Selva.AI.Spawn` avec le type.

- Entrelacs : deux apparus. Coup à mains nues : nuage de spores, l'hôte tousse. Lampe braquée :
  il fuit. Coup à la torche : champignons brûlés, pas de spores.
- Souche : s'enracine à 3 m de l'hôte, le saisit et le tire à chaque coup. Trois coups de face :
  trois bras coupés, vie intacte (400). Un coup de dos : 400 vers 390. Les spores réveillent 3
  Greffés à 20 m. Un bras repousse 20 s plus tard.
