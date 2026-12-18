// Selva - camp de capture des Brûlés, provisoire en blocs gris (lot 4).
//
// Posé par le code (USelvaCaptureSubsystem) quand aucun camp n'est placé dans la carte : une cage de
// tôle (trois murs, un toit, une porte côté feu), un feu, deux tentes, trois caisses où le sac peut
// être caché, des postes de garde. Rayon du camp : 25 m ; on s'évade en sortant de ce rayon.
//
// Le camp apprend : après chaque évasion, le sac change de cachette et un poste de garde s'ajoute
// (les gardes eux-mêmes viendront avec les clans).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaCaptureCamp.generated.h"

class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaCaptureCamp : public AActor
{
	GENERATED_BODY()

public:
	ASelvaCaptureCamp();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Où réveiller le Nième prisonnier (dans la cage). */
	FTransform GetCageSpot(int32 Index) const;
	FVector GetDoorLocation() const;
	bool IsInsideCage(const FVector& Point) const;
	bool IsInsideCamp(const FVector& Point) const;
	bool IsDoorOpen() const { return bDoorOpen; }

	/** Serveur. */
	void SetDoorOpen(bool bOpen);
	/** Serveur : cachette du sac pour la prochaine capture. */
	FVector GetStashLocation() const;
	/** Serveur : un prisonnier est sorti du camp. Le camp apprend. */
	void OnEscaped(const AActor* Who, float Seconds);

	int32 GetEscapeCount() const { return EscapeCount; }
	int32 GetGuardPosts() const { return GuardPosts; }

	UPROPERTY(EditAnywhere, Category = "Selva|Camp") float CampRadius = 2500.f;

private:
	UStaticMeshComponent* MakeBlock(const TCHAR* Name, const FVector& Location, const FVector& Size, bool bCollide);
	UFUNCTION() void OnRep_Door();
	UFUNCTION() void OnRep_Guards();
	void ApplyLook();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Door;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Fire;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Blocks;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Crates;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Posts;

	UPROPERTY(ReplicatedUsing = OnRep_Door) bool bDoorOpen = false;
	UPROPERTY(ReplicatedUsing = OnRep_Guards) int32 GuardPosts = 1;
	int32 EscapeCount = 0;
	int32 StashIndex = 0;
};
