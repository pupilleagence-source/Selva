// Selva - traîneau tiré à la main (équipement de début de partie, specs/equipement-objets.md).
//
// Fabriqué au menu V (4 bûches portées ou posées aux pieds, une corde) : il apparaît au sol devant
// le joueur. Le serveur décide de tout, le mouvement est répliqué.
//   - F en le visant : le prendre par la corde (il suit derrière, glisse au sol) ; F de nouveau : le lâcher.
//   - E en le visant, bûches dans les bras : en charger une (8 au plus).
//   - E en le visant, mains libres : reprendre une bûche ; s'il porte un gibier, le décharger à côté.
//   - E en le visant près d'une carcasse entière (4 m) : la charger (un gros gibier, sans bûches).
// Tirer ralentit (x0,85 vide, x0,75 chargé, x0,6 en montée raide). Inutilisable en grotte : le
// traîneau se lâche tout seul quand on y entre. Forme provisoire : planches et patins du moteur.
//
// Gardé par la sauvegarde (place et bûches ; un gibier chargé ne l'est pas, comme les animaux).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaSled.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class ASelvaAnimal;

UCLASS()
class SELVA_API ASelvaSled : public AActor
{
	GENERATED_BODY()

public:
	ASelvaSled();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	static constexpr int32 MaxLogs = 8;

	int32 GetLogCount() const { return LogCount; }
	APawn* GetPuller() const { return Puller; }
	ASelvaAnimal* GetCarcass() const { return Carcass; }
	bool IsLoaded() const { return LogCount > 0 || Carcass != nullptr; }
	/** Ce que le viseur affiche (« Traîneau  3 / 8 bûches   F : tirer ... »). */
	FString GetAimText(const APawn* Viewer) const;

	// --- Serveur (appelé par USelvaEquipmentComponent après ses vérifications) -------------------
	/** Prend ou lâche la corde. Renvoie le message pour le joueur. */
	FString ServerTogglePull(APawn* By);
	/** Lâche la corde (mort, grotte, autre traîneau pris). */
	void ServerRelease(const TCHAR* Reason = nullptr);
	/** E : charger une bûche portée, reprendre une bûche, charger ou décharger un gibier. */
	FString ServerUse(APawn* By);
	/** Tests : ajoute des bûches directement. */
	void ServerSetLogs(int32 Count);
	/** Charge une carcasse (gros gibier entier, traîneau sans bûches). */
	bool ServerLoadCarcass(ASelvaAnimal* Animal);
	void ServerUnloadCarcass();

	/** Distance tenue derrière le joueur (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|Traîneau")
	float RopeLength = 230.f;

	/** Ralentissement de celui qui tire : vide, chargé, et en montée raide. */
	UPROPERTY(EditAnywhere, Category = "Selva|Traîneau")
	float EmptySpeedFactor = 0.85f;

	UPROPERTY(EditAnywhere, Category = "Selva|Traîneau")
	float LoadedSpeedFactor = 0.75f;

	UPROPERTY(EditAnywhere, Category = "Selva|Traîneau")
	float UphillSpeedFactor = 0.6f;

	/** Portée des actions F et E (cm, marge de latence comprise). */
	UPROPERTY(EditAnywhere, Category = "Selva|Traîneau")
	float UseRange = 450.f;

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Traîneau")
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY(ReplicatedUsing = OnRep_Load)
	int32 LogCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Load)
	TObjectPtr<ASelvaAnimal> Carcass;

	UPROPERTY(Replicated)
	TObjectPtr<APawn> Puller;

	UFUNCTION()
	void OnRep_Load();

private:
	void BuildVisual();
	void RefreshLoadVisual();
	void UpdateRopeVisual();
	void ServerFollow(float DeltaSeconds);
	void SetPuller(APawn* NewPuller);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> LogMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> RopeMesh;

	bool bVisualBuilt = false;
};
