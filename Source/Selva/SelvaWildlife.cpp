// Selva - faune sauvage : réglages de la carte (voir l'en-tête).

#include "SelvaWildlife.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "SelvaWildlifeSubsystem.h"

ASelvaWildlife::ASelvaWildlife()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // seuls les animaux sont répliqués
}

void ASelvaWildlife::EnsureInWorld(UWorld* World)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	if (TActorIterator<ASelvaWildlife>(World))
	{
		return; // déjà placé dans la carte
	}
	FActorSpawnParameters Params;
	Params.Name = TEXT("SelvaWildlife_Auto");
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	World->SpawnActor<ASelvaWildlife>(ASelvaWildlife::StaticClass(), FTransform::Identity, Params);
}

int32 ASelvaWildlife::Refill()
{
	USelvaWildlifeSubsystem* Wildlife = USelvaWildlifeSubsystem::Get(this);
	if (!Wildlife || !HasAuthority() || !Wildlife->IsSpawningEnabled())
	{
		return 0;
	}
	int32 Spawned = 0;
	for (int32 i = 0; i < 8; ++i)
	{
		Spawned += Wildlife->SpawnPass();
	}
	return Spawned;
}
