// Selva - GameMode coop.
//
// Le GameMode n'existe que sur le serveur (l'hôte en listen server) : il a l'autorité
// sur les règles de la partie. Les clients n'en ont jamais de copie.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SelvaGameMode.generated.h"

UCLASS(Config = Game)
class SELVA_API ASelvaGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASelvaGameMode();

	/** Nombre maximum de joueurs dans une partie (hôte compris). */
	UPROPERTY(Config, EditDefaultsOnly, BlueprintReadOnly, Category = "Selva|Coop", meta = (ClampMin = "1", ClampMax = "4"))
	int32 MaxPlayers = 4;

	//~ Begin AGameModeBase
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void BeginPlay() override;
	virtual void SetPlayerDefaults(APawn* PlayerPawn) override;
	virtual void FinishRestartPlayer(AController* NewPlayer, const FRotator& StartRotation) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	//~ End AGameModeBase

	/** Délai entre la mort et la réapparition (s). */
	UPROPERTY(EditDefaultsOnly, Category = "Selva|Mort")
	float RespawnDelay = 6.f;

	/** Test du lot 4 des mutants (-SelvaTestCapture=revive|camp). */
	void StartCaptureTest(const FString& Mode);
	/** Test du bestiaire provisoire : -SelvaTestBestiary=entrelacs|souche. */
	void StartBestiaryTest(const FString& Type);
	FTimerHandle CaptureTestHandle;

	/** Nombre de joueurs connectés (hôte compris). */
	UFUNCTION(BlueprintCallable, Category = "Selva|Coop")
	int32 GetConnectedPlayerCount();

protected:
	/**
	 * Mort d'un joueur : son inventaire (sauf l'équipement de départ) part dans un sac, posé là où
	 * il est tombé, ou à côté du point de passage s'il est mort dans une grotte ; ses bûches tombent.
	 * Il réapparaît après RespawnDelay : point de passage (grotte), sinon dernier couchage, sinon départ.
	 */
	UFUNCTION()
	void HandlePawnDeath(AActor* DeadActor);

	void RespawnPlayer(TWeakObjectPtr<AController> Controller);
};
