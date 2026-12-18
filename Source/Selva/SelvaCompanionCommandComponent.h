// Selva - menu d'ordres aux compagnons IA (touche O), sur le PlayerController.
//
// Joueur local : O ouvre le menu pour le compagnon visé (sinon le plus proche) ; N ou la molette
// passe au suivant, puis « Tous ». 1 à 7 (ou &, é, ", ', (, -, è en AZERTY, ou le pavé numérique) donne
// l'ordre : Suivre, Attendre ici, Aller là (point visé), Ramasser (autour du point visé),
// Aider à construire (plan visé ou le plus proche), Défendre / attaquer, Libre. O ou Échap ferme.
// L'ordre part au serveur (Server_GiveOrder), qui le valide (USelvaCompanionSubsystem::IssueOrder)
// et renvoie le résultat au HUD (ASelvaCharacter::Client_ShowNotice).
//
// Dessine aussi le menu et les noms au-dessus des compagnons (appelé par ASelvaHUD).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaCompanionTypes.h"
#include "SelvaCompanionCommandComponent.generated.h"

class ASelvaCharacter;
class UCanvas;
class AHUD;
struct FKey;

UCLASS(ClassGroup = (Selva))
class SELVA_API USelvaCompanionCommandComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaCompanionCommandComponent();

	/** Joueur local : touche pressée. Vrai si le menu la prend. */
	bool HandleKey(const FKey& Key);

	bool IsMenuOpen() const { return bMenuOpen; }
	void OpenMenu();
	void CloseMenu();
	/** Donne l'ordre de la ligne Index (0 = Suivre ... 6 = Libre) au compagnon choisi. */
	void ChooseOrder(int32 Index);

	/** Dessin (ASelvaHUD::DrawHUD) : noms des compagnons, puis le menu s'il est ouvert. */
	void DrawOverlay(AHUD* HUD, UCanvas* Canvas, float UIScale) const;

	/** Serveur : ordre d'un joueur (validé par USelvaCompanionSubsystem::IssueOrder). */
	UFUNCTION(Server, Reliable)
	void Server_GiveOrder(ASelvaCharacter* Companion, uint8 Order, FVector_NetQuantize Point, AActor* Target);

private:
	/** Compagnons connus du client (pions dont le PlayerState est un robot), du plus proche au plus loin. */
	void GatherCompanions(TArray<ASelvaCharacter*>& Out) const;
	ASelvaCharacter* FindAimedCompanion() const;
	/** Point et acteur sous le réticule (jusqu'à 50 m). */
	bool TraceAim(FVector& OutPoint, AActor*& OutActor) const;
	ASelvaCharacter* GetSelected() const;

	bool bMenuOpen = false;
	/** Compagnon choisi ; nul = « Tous ». */
	TWeakObjectPtr<ASelvaCharacter> Selected;
};
