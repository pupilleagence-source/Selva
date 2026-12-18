# Selva (nom de code)

Jeu de survie coop 1-4 joueurs, Unreal Engine 5.8, C++.

## Structure

- `Source/Selva/` : module de jeu C++
  - `SelvaGameMode` : règles de la partie, serveur uniquement (max 4 joueurs, hôte = listen server)
  - `SelvaGameState` : état de partie répliqué (ex. jour en cours)
  - `SelvaPlayerState` : données joueur répliquées (ex. hôte ou non)
  - `SelvaPlayerController` : commandes console `HostGame` et `JoinGame <ip>`
  - `SelvaCharacter` : personnage première personne répliqué, Enhanced Input
- `Config/` : réglages (rendu, scalability, réseau, MCP, PIE)

## Entrées par défaut

ZQSD (AZERTY) / WASD (QWERTY) pour se déplacer, souris pour regarder, Espace pour sauter.
Manette : stick gauche, stick droit, bouton A.

## Multijoueur

- Dans l'éditeur : Play avec 2 joueurs en listen server (préréglé).
- En LAN : un joueur tape `HostGame`, l'autre `JoinGame <ip de l'hôte>` dans la console.
- Réseau via OnlineSubsystemNull pour l'instant ; Steam/EOS plus tard.

## Claude Code / MCP

L'éditeur démarre le serveur Unreal MCP sur `http://localhost:8001/mcp`.
Déclaration (portée locale, dans ce dossier) :

```
claude mcp add --transport http --scope local unreal-mcp http://localhost:8001/mcp
```

## Compilation

Visual Studio 2022 (MSVC 14.44.35211+) et Windows SDK 10.0.22621 requis.

```
"C:\Users\huglg\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" SelvaEditor Win64 Development -Project="%CD%\Selva.uproject" -WaitMutex
```
