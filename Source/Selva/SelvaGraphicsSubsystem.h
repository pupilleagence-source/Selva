// Selva - qualité graphique choisie par le joueur : trois profils, Bas (PC léger), Moyen et Haut.
//
// Un profil règle les groupes de qualité du moteur (sg.*, voir Config/DefaultScalability.ini),
// l'échelle de rendu (TSR remonte l'image à la résolution de l'écran) et la limite d'images/s.
// Le choix est enregistré dans GameUserSettings.ini (section [SelvaGraphics], Preset=0..2), avec
// les réglages du moteur, et rechargé à chaque lancement du jeu.
//
// Premier lancement (rien d'enregistré) : le profil est choisi d'après la mémoire vidéo de la carte
// graphique. Moins de 7 Go (GTX 1660 Ti 6 Go, RTX 2060 6 Go...) : Bas (PC léger). Sinon : Haut.
//
// Profil Bas « PC léger » (cible : GTX 1660 Ti 6 Go, 16 Go de RAM, 30 à 60 images/s en 1080p) :
//   - éclairage global Lumen en mode économique (volume d'irradiance), sans réflexions Lumen :
//     on garde l'ambiance jour-nuit (lumière du ciel) sans le coût du Lumen complet ;
//   - ombres virtuelles allégées, sans brouillard volumétrique ;
//   - herbe et feuillage à 40 % de densité, distance d'affichage réduite ;
//   - rendu à 75 % de la résolution, remonté par le TSR ; limite à 60 images/s.
// Moyen : tous les groupes en qualité moyenne (1) sauf les textures (2), rendu à 100 %.
// Haut : qualité « Élevé » (2) partout, rendu à 100 % (réglage de référence du projet).
//
// En jeu : menu pause (Échap), ligne « Qualité graphique » (Entrée ou Gauche/Droite pour changer).
// Tests : commande « Selva graphics bas|moyen|haut|auto|state ».
//
// Rien n'est appliqué dans l'éditeur (PIE) : seulement en jeu autonome (-game ou jeu empaqueté).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SelvaGraphicsSubsystem.generated.h"

UENUM()
enum class ESelvaGraphicsPreset : uint8
{
	Light = 0,  // Bas (PC léger)
	Medium = 1, // Moyen
	High = 2,   // Haut
};

UCLASS()
class SELVA_API USelvaGraphicsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	static USelvaGraphicsSubsystem* Get(const UObject* WorldContext);

	/** Applique un profil, l'enregistre (GameUserSettings.ini) et le garde comme choix du joueur. */
	void ApplyPreset(ESelvaGraphicsPreset Preset);

	/** Profil suivant (ou précédent), en boucle : menu pause. */
	void CyclePreset(int32 Direction);

	/** Profil conseillé pour cette carte graphique (mémoire vidéo). */
	static ESelvaGraphicsPreset DetectPreset();

	ESelvaGraphicsPreset GetPreset() const { return Current; }
	bool WasAutoDetected() const { return bAutoDetected; }

	/** Nom affiché (« Bas (PC léger) ») et courte description. */
	static FString GetPresetName(ESelvaGraphicsPreset Preset);
	static FString GetPresetDescription(ESelvaGraphicsPreset Preset);

	/** Mémoire vidéo dédiée de la carte graphique (Go), 0 si inconnue (ex. -nullrhi). */
	static float GetVideoMemoryGB();

	/** Une ligne pour le journal : profil, groupes, échelle de rendu, limite d'images/s, carte. */
	FString DescribeState() const;

private:
	ESelvaGraphicsPreset Current = ESelvaGraphicsPreset::High;
	bool bAutoDetected = false;
};
