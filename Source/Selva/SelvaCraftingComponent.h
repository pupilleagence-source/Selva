// Selva - fabrication et usage des objets fabriqués, côté joueur.
//
// Composant du personnage (ASelvaCharacter), répliqué :
//   - Menu de fabrication (V) : liste des recettes à gauche (pastille verte = faisable), détail à
//     droite (ingrédients possédés / requis, résultat, bouton Fabriquer). Souris ou molette pour
//     choisir, clic gauche sur le bouton ou E pour fabriquer, clic droit ou V pour fermer. La
//     souris et le déplacement sont rendus au jeu à la fermeture. Dessiné par ASelvaHUD.
//   - Fabrication : le client demande (Server_Craft), le serveur revérifie la recette avec
//     l'inventaire (ingrédients, poids, objet unique), retire les ingrédients et ajoute le
//     résultat, ou annule tout si le résultat ne rentre pas.
//   - Feu de camp : E sur un feu terminé -> Server_UseFire -> USelvaCampfireComponent::ServerInteract
//     (reprendre ce qui est cuit, poser la viande crue sélectionnée, allumer, ajouter du bois).
//   - Objets « à activer » (Q) : torche (lumière 3 minutes, vue par tous), gourde vide (se
//     remplit les pieds dans l'eau). Branché sur USelvaInventoryComponent::OnItemUsed.
//
// Commandes de test (console « Selva <commande> » ou DebugCommand en PIE) : crafttest, craftkit,
// craft <RecetteId>, spawnfire, fire [Objet], cookadvance <s>, firefuel <s>, firestate ; côté
// joueur local : usefire [Objet] (vraie demande réseau), clientfire (état répliqué chez soi).
// Voir specs/fabrication-cuisson.md.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaCraftingComponent.generated.h"

class ASelvaBuildSite;
class UPointLightComponent;
class UStaticMeshComponent;
class USelvaInventoryComponent;
class USelvaItemDefinition;
class USelvaCraftRecipe;
class USoundBase;

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaCraftingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaCraftingComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- Menu de fabrication (joueur local) ----------------------------------------------------
	bool IsMenuOpen() const { return bMenuOpen; }
	void ToggleMenu();
	void OpenMenu();
	void CloseMenu();
	/** Molette : ligne précédente / suivante. */
	void MenuMove(int32 Delta);
	/** Clic gauche : ligne ou bouton sous la souris (géométrie du HUD). */
	void MenuClick();
	/** E ou bouton : fabrique la recette en surbrillance. */
	void CraftSelected();
	int32 GetSelectedIndex() const { return SelectedIndex; }
	/** Recettes dans l'ordre du menu. */
	void GetMenuRecipes(TArray<const USelvaCraftRecipe*>& Out) const;
	const USelvaCraftRecipe* GetSelectedRecipe() const;
	/** Instant (temps du monde) de la dernière fabrication réussie, pour l'effet du HUD. */
	float GetLastCraftTime() const { return LastCraftTime; }

	// --- Feu de camp ---------------------------------------------------------------------------
	/** E sur un feu de camp terminé. */
	void RequestUseFire(ASelvaBuildSite* Site);

	// --- Torche ----------------------------------------------------------------------------------
	bool IsTorchLit() const;
	/** Serveur : éteint la torche (eau). Renvoie vrai si elle était allumée. */
	bool ServerExtinguishTorch();
	/** Secondes de torche restantes. */
	float GetTorchRemaining() const;

	/** Dernier message (fabrication, feu, torche, gourde), vide si expiré. */
	FString GetMessage() const;
	bool IsMessagePositive() const { return bMessagePositive; }

	/** Serveur : commandes de test (renvoie true si la commande est connue). */
	bool ServerDebugCommand(const TArray<FString>& Parts);
	/** Joueur local : commandes de test lues de son côté (« clientfire » : état du feu tel qu'il est répliqué ici). */
	bool LocalDebugCommand(const TArray<FString>& Parts);

	/** Vrai si un point (pieds du joueur) est dans l'eau ou au bord : rivière du terrain, ou acteur tagué « Eau » / « Water ». */
	static bool IsNearWater(const UWorld* World, const FVector& FeetLocation);

	/** Durée d'une torche allumée (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Fabrication")
	float TorchDuration = 180.f;

	/** Portée pour utiliser un feu (cm, marge de latence comprise). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Fabrication")
	float FireRange = 500.f;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> CraftSound;

	UPROPERTY(EditDefaultsOnly, Category = "Selva|Son")
	TObjectPtr<USoundBase> DeniedSound;

protected:
	UFUNCTION(Server, Reliable)
	void Server_Craft(FName RecipeId);

	UFUNCTION(Server, Reliable)
	void Server_UseFire(ASelvaBuildSite* Site, FName SelectedItem);

	UFUNCTION(Client, Reliable)
	void Client_Message(const FString& Text, bool bPositive, bool bCrafted);

	/** Heure serveur de fin de la torche (0 = éteinte). Répliqué à tous : chacun voit la lumière. */
	UPROPERTY(ReplicatedUsing = OnRep_Torch)
	float TorchEndTime = 0.f;

	UFUNCTION()
	void OnRep_Torch();

public:
	/** Serveur : fabrique ; renvoie le message (vide si réussi). Public pour les tests d'autres composants. */
	FString ServerCraft(const USelvaCraftRecipe* Recipe);

private:
	/** Recette à bûches portées (traîneau) ou posée au sol : ingrédients déjà retirés (Taken). */
	FString ServerCraftWithLogs(const USelvaCraftRecipe* Recipe, const TArray<struct FSelvaItemAmount>& Taken);
	/** Serveur : Q sur un objet sans effet de survie direct. */
	UFUNCTION()
	void HandleItemUsed(const USelvaItemDefinition* Item, AActor* User);
	bool ServerRateOk();
	bool IsOwnerAlive() const;
	USelvaInventoryComponent* GetInventory() const;
	float ServerNow() const;
	void ShowMessage(const FString& Text, bool bPositive);
	void UpdateMenuHover();
	void RefreshTorchVisual();

	bool bMenuOpen = false;
	int32 SelectedIndex = 0;
	FVector2D LastMouse = FVector2D(-1.f, -1.f);
	float LastCraftTime = -100.f;

	FString Message;
	float MessageTime = -100.f;
	bool bMessagePositive = false;

	float RateTokens = 10.f;
	float RateTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> TorchLight;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> TorchFlame;
};
