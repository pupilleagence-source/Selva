// Selva - PlayerState.

#include "SelvaPlayerState.h"

#include "Net/UnrealNetwork.h"
#include "SelvaCharacter.h"
#include "SelvaInventoryComponent.h"
#include "SelvaSkillsComponent.h"

ASelvaPlayerState::ASelvaPlayerState()
{
	Skills = CreateDefaultSubobject<USelvaSkillsComponent>(TEXT("Skills"));
}

void ASelvaPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaPlayerState, bIsHost);
	DOREPLIFETIME(ASelvaPlayerState, LogCount);
	DOREPLIFETIME(ASelvaPlayerState, HeldRocks);
	DOREPLIFETIME(ASelvaPlayerState, CharacterIndex);
	DOREPLIFETIME(ASelvaPlayerState, RespawnServerTime);
	DOREPLIFETIME(ASelvaPlayerState, RespawnWhere);
	DOREPLIFETIME(ASelvaPlayerState, DeathBagLocation);
	DOREPLIFETIME(ASelvaPlayerState, bHasDeathBag);
	DOREPLIFETIME(ASelvaPlayerState, CompanionOrder);
	DOREPLIFETIME(ASelvaPlayerState, CompanionActivity);
}

int32 ASelvaPlayerState::AddLogs(int32 Amount)
{
	// Mains prises par des roches : pas de bûche.
	const int32 Added = HeldRocks.Num() > 0 ? 0 : FMath::Clamp(Amount, 0, MaxCarriedLogs - LogCount);
	if (HasAuthority() && Added > 0)
	{
		LogCount += Added;
		ForceNetUpdate();
		return Added;
	}
	return 0;
}

bool ASelvaPlayerState::TrySpendLogs(int32 Amount)
{
	if (!HasAuthority() || Amount < 0 || LogCount < Amount)
	{
		return false;
	}
	LogCount -= Amount;
	ForceNetUpdate();
	return true;
}

bool ASelvaPlayerState::AddRock(const FSelvaHeldRock& Rock)
{
	if (!HasAuthority() || LogCount > 0 || HeldRocks.Num() >= MaxCarriedRocks)
	{
		return false;
	}
	HeldRocks.Add(Rock);
	ForceNetUpdate();
	return true;
}

bool ASelvaPlayerState::PopRock(FSelvaHeldRock& OutRock)
{
	if (!HasAuthority() || HeldRocks.IsEmpty())
	{
		return false;
	}
	OutRock = HeldRocks.Pop();
	ForceNetUpdate();
	return true;
}

USelvaInventoryComponent* ASelvaPlayerState::GetPawnInventory() const
{
	const ASelvaCharacter* SelvaPawn = GetPawn<ASelvaCharacter>();
	return SelvaPawn ? SelvaPawn->GetInventory() : nullptr;
}

int32 ASelvaPlayerState::GetResourceCount(ESelvaResource Resource) const
{
	if (Resource == ESelvaResource::Log)
	{
		return LogCount;
	}
	if (Resource == ESelvaResource::Rock)
	{
		return HeldRocks.Num();
	}
	// Bâtons, pierres... : dans l'inventaire du pion (répliqué au propriétaire et connu du serveur).
	const USelvaInventoryComponent* Inventory = GetPawnInventory();
	const FName ItemId = SelvaResources::GetItemId(Resource);
	return Inventory && !ItemId.IsNone() ? Inventory->CountOf(ItemId) : 0;
}

bool ASelvaPlayerState::TryConsumeResource(ESelvaResource Resource, int32 Count)
{
	if (Resource == ESelvaResource::Log)
	{
		return TrySpendLogs(Count);
	}
	if (Resource == ESelvaResource::Rock)
	{
		if (!HasAuthority() || Count < 0 || HeldRocks.Num() < Count)
		{
			return false;
		}
		for (int32 Unit = 0; Unit < Count; ++Unit)
		{
			SpentRocks.Add(HeldRocks.Pop());
		}
		if (SpentRocks.Num() > 4)
		{
			SpentRocks.RemoveAt(0, SpentRocks.Num() - 4);
		}
		ForceNetUpdate();
		return true;
	}
	USelvaInventoryComponent* Inventory = GetPawnInventory();
	const FName ItemId = SelvaResources::GetItemId(Resource);
	return HasAuthority() && Inventory && !ItemId.IsNone() && Count >= 0 && Inventory->RemoveItem(ItemId, Count);
}

int32 ASelvaPlayerState::GetResourceCapacity(ESelvaResource Resource) const
{
	// Une seule sorte de charge à bras : porter des roches ferme les mains aux bûches, et inversement.
	if (Resource == ESelvaResource::Log)
	{
		return HeldRocks.Num() > 0 ? 0 : MaxCarriedLogs;
	}
	if (Resource == ESelvaResource::Rock)
	{
		return LogCount > 0 ? 0 : MaxCarriedRocks;
	}
	const USelvaInventoryComponent* Inventory = GetPawnInventory();
	const FName ItemId = SelvaResources::GetItemId(Resource);
	return Inventory && !ItemId.IsNone() ? GetResourceCount(Resource) + Inventory->RoomFor(ItemId) : 0;
}

void ASelvaPlayerState::GiveResource(ESelvaResource Resource, int32 Count)
{
	if (Resource == ESelvaResource::Log)
	{
		AddLogs(Count);
		return;
	}
	if (Resource == ESelvaResource::Rock)
	{
		// Rendue (dépôt refusé, reprise) : dans les mains si possible, sinon au sol.
		int32 Dropped = 0;
		for (int32 Unit = 0; Unit < Count; ++Unit)
		{
			const FSelvaHeldRock Look = SpentRocks.Num() > 0 ? SpentRocks.Pop() : FSelvaHeldRock();
			Dropped += AddRock(Look) ? 0 : 1;
		}
		if (const APawn* OwnerPawn = GetPawn(); OwnerPawn && Dropped > 0 && HasAuthority())
		{
			SelvaResources::SpawnOnGround(GetWorld(), Resource, Dropped, OwnerPawn->GetActorLocation() + OwnerPawn->GetActorForwardVector() * 90.f, OwnerPawn->GetActorRotation().Yaw);
		}
		return;
	}
	USelvaInventoryComponent* Inventory = GetPawnInventory();
	const FName ItemId = SelvaResources::GetItemId(Resource);
	if (!HasAuthority() || ItemId.IsNone() || Count <= 0)
	{
		return;
	}
	const int32 Added = Inventory ? Inventory->AddItem(ItemId, Count) : 0;
	if (Added < Count)
	{
		// Inventaire plein (ou pas de pion) : le reste tombe au sol, rien n'est perdu.
		const APawn* OwnerPawn = GetPawn();
		if (OwnerPawn)
		{
			SelvaResources::SpawnOnGround(GetWorld(), Resource, Count - Added, OwnerPawn->GetActorLocation() + OwnerPawn->GetActorForwardVector() * 80.f, OwnerPawn->GetActorRotation().Yaw);
		}
	}
}

// --- Personnage ----------------------------------------------------------------------------

FString ASelvaPlayerState::GetCharacterNameAt(int32 Index)
{
	static const TCHAR* Names[] = { TEXT("Elio"), TEXT("Allan"), TEXT("Leny"), TEXT("Ronnie") };
	return Index >= 0 && Index < UE_ARRAY_COUNT(Names) ? Names[Index] : FString();
}

FLinearColor ASelvaPlayerState::GetCharacterColorAt(int32 Index)
{
	// Couleurs franches et distinctes, lisibles sur la carte comme sur la jungle.
	static const FLinearColor Colors[] = {
		FLinearColor(0.98f, 0.70f, 0.20f), // Elio : ambre
		FLinearColor(0.35f, 0.75f, 1.00f), // Allan : bleu ciel
		FLinearColor(0.95f, 0.40f, 0.55f), // Leny : rose
		FLinearColor(0.55f, 0.92f, 0.45f), // Ronnie : vert clair
	};
	return Index >= 0 && Index < UE_ARRAY_COUNT(Colors) ? Colors[Index] : FLinearColor(0.85f, 0.85f, 0.85f);
}

FString ASelvaPlayerState::GetCharacterName() const
{
	const FString Name = GetCharacterNameAt(CharacterIndex);
	return Name.IsEmpty() ? GetPlayerName() : Name;
}

FLinearColor ASelvaPlayerState::GetCharacterColor() const
{
	return GetCharacterColorAt(CharacterIndex);
}

// --- Compagnons IA ----------------------------------------------------------------------

FName ASelvaPlayerState::GetSurvivorId() const
{
	const FString Name = GetCharacterNameAt(CharacterIndex);
	return Name.IsEmpty() ? NAME_None : FName(*Name);
}

void ASelvaPlayerState::SetSurvivorId(FName Id)
{
	int32 Index = -1;
	for (int32 Candidate = 0; Candidate < 4; ++Candidate)
	{
		if (FName(*GetCharacterNameAt(Candidate)) == Id)
		{
			Index = Candidate;
		}
	}
	if (HasAuthority() && Index != CharacterIndex)
	{
		CharacterIndex = Index;
		ForceNetUpdate();
	}
}
