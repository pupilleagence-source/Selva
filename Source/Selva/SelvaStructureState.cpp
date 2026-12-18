// Selva - état d'une structure terminée (construction v2).

#include "SelvaStructureState.h"

#include "AIController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "SelvaAnimal.h"
#include "SelvaBuildSite.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaGameState.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "Serialization/Archive.h"
#include "TimerManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarRain(TEXT("selva.Construction.Rain"), 0,
		TEXT("1 : il pleut (les récupérateurs d'eau se remplissent vite), en attendant une vraie météo."));
	TAutoConsoleVariable<float> CVarDrying(TEXT("selva.Construction.DryingSeconds"), 0.f,
		TEXT("Durée de séchage au séchoir (s) ; 0 = un quart de cycle jour-nuit."));

	constexpr float ScanInterval = 0.25f;     // pieux et pièges
	constexpr float SlowInterval = 1.f;       // eau, pourrissement du coffre
	constexpr float WaterPerSecondRain = 1.f / 15.f;
	constexpr float WaterPerSecondDry = 1.f / 120.f;
	constexpr float DrinkAmount = 25.f;
	constexpr float SpikeDamage = 20.f;       // par contact, une fois par seconde et par victime
	constexpr float SpikeWear = 6.f;          // usure des pieux par blessure infligée
	constexpr float SpringDamage = 150.f;
	constexpr float CageSeconds = 10.f;
	constexpr float CageDamagePerSecond = 8.f;
	constexpr float SnareMaxPrey = 80.f;      // PV max d'un « petit gibier »
	constexpr int32 SaveVersion = 1;

	bool IsCreature(const AActor* Actor)
	{
		if (const ASelvaEnemyCharacter* Enemy = Cast<ASelvaEnemyCharacter>(Actor))
		{
			return !Enemy->IsDead();
		}
		if (const ASelvaAnimal* Animal = Cast<ASelvaAnimal>(Actor))
		{
			return !Animal->IsDead();
		}
		return false;
	}

	USelvaInventoryComponent* InventoryOf(const APawn* Pawn)
	{
		return Pawn ? Pawn->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
	}
}

USelvaStructureStateComponent::USelvaStructureStateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void USelvaStructureStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaStructureStateComponent, Health);
	DOREPLIFETIME(USelvaStructureStateComponent, ChestItems);
	DOREPLIFETIME(USelvaStructureStateComponent, Drying);
	DOREPLIFETIME(USelvaStructureStateComponent, Water);
	DOREPLIFETIME(USelvaStructureStateComponent, bTrapArmed);
}

void USelvaStructureStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScanTimer);
		World->GetTimerManager().ClearTimer(SlowTimer);
	}
	ReleaseHeld();
	Super::EndPlay(EndPlayReason);
}

ASelvaBuildSite* USelvaStructureStateComponent::GetSite() const
{
	return Cast<ASelvaBuildSite>(GetOwner());
}

const USelvaStructureRecipe* USelvaStructureStateComponent::GetRecipe() const
{
	const ASelvaBuildSite* Site = GetSite();
	return Site ? Site->GetRecipe() : nullptr;
}

float USelvaStructureStateComponent::ServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.f;
	}
	const AGameStateBase* GameState = World->GetGameState();
	return GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

void USelvaStructureStateComponent::MarkChanged()
{
	if (AActor* Owner = GetOwner())
	{
		Owner->FlushNetDormancy();
		Owner->ForceNetUpdate();
	}
	RefreshVisual();
}

void USelvaStructureStateComponent::OnRep_State()
{
	RefreshVisual();
}

float USelvaStructureStateComponent::GetMaxHealth() const
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	return Recipe ? Recipe->GetMaxHealth() : 100.f;
}

// ---------------------------------------------------------------------------------------
// Achèvement, minuteries
// ---------------------------------------------------------------------------------------

void USelvaStructureStateComponent::OnSiteCompleted()
{
	ASelvaBuildSite* Site = GetSite();
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Site || !Recipe || !Site->HasAuthority() || Site->IsPreview())
	{
		return;
	}
	Health = GetMaxHealth();
	bTrapArmed = Recipe->Function == ESelvaStructureFunction::Trap;
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	const ESelvaStructureFunction Function = Recipe->Function;
	if ((Function == ESelvaStructureFunction::Spikes || Function == ESelvaStructureFunction::Trap) && !Timers.IsTimerActive(ScanTimer))
	{
		// Décalage aléatoire : les pièges d'une base ne scrutent pas tous à la même image.
		Timers.SetTimer(ScanTimer, this, &USelvaStructureStateComponent::ServerScan, ScanInterval, true, FMath::FRandRange(0.f, ScanInterval));
	}
	if ((Function == ESelvaStructureFunction::WaterCollector || Function == ESelvaStructureFunction::Chest) && !Timers.IsTimerActive(SlowTimer))
	{
		Timers.SetTimer(SlowTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			TickWater();
			TickDrying();
		}), SlowInterval, true);
	}
	MarkChanged();
}

void USelvaStructureStateComponent::TickWater()
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Recipe || Recipe->Function != ESelvaStructureFunction::WaterCollector)
	{
		// Coffre : la viande crue continue de pourrir dedans.
		const float Now = GetWorld()->GetTimeSeconds();
		bool bChanged = false;
		for (int32 i = ChestItems.Num() - 1; i >= 0; --i)
		{
			if (ChestItems[i].SpoilAt > 0.f && Now >= ChestItems[i].SpoilAt)
			{
				const FSelvaItemStack Spoiled = ChestItems[i];
				ChestItems.RemoveAt(i);
				const USelvaItemDefinition* Def = SelvaItems::Find(Spoiled.ItemId);
				if (Def && !Def->SpoilsInto.IsNone())
				{
					ChestAdd(Def->SpoilsInto, Spoiled.Count);
				}
				bChanged = true;
			}
		}
		if (bChanged)
		{
			MarkChanged();
		}
		return;
	}
	const float Capacity = GetWaterCapacity();
	if (Water >= Capacity)
	{
		return;
	}
	const float Before = FMath::FloorToFloat(Water);
	Water = FMath::Min(Capacity, Water + SlowInterval * GetFillRate());
	// Réseau : on ne réveille la structure qu'à chaque gorgée entière.
	if (FMath::FloorToFloat(Water) != Before)
	{
		MarkChanged();
	}
}

void USelvaStructureStateComponent::TickDrying()
{
	// Le séchage se lit à l'heure serveur (DoneAt) : rien à faire ici, le visuel suit l'heure.
}

bool USelvaStructureStateComponent::IsRaining(const UWorld* World)
{
	return CVarRain.GetValueOnGameThread() != 0;
}

float USelvaStructureStateComponent::GetDryingSeconds() const
{
	const float Forced = CVarDrying.GetValueOnGameThread();
	if (Forced > 0.f)
	{
		return Forced;
	}
	const ASelvaGameState* GameState = ASelvaGameState::Get(this);
	return (GameState ? GameState->GetCycleSeconds() : 2400.f) * 0.25f;
}

float USelvaStructureStateComponent::GetWaterCapacity() const
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	return Recipe && Recipe->Function == ESelvaStructureFunction::WaterCollector ? FMath::Max(1.f, Recipe->ContainerCapacity) : 0.f;
}

int32 USelvaStructureStateComponent::GetDryingCapacity() const
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	return Recipe && Recipe->Function == ESelvaStructureFunction::DryingRack ? FMath::Max(1, FMath::RoundToInt(Recipe->ContainerCapacity)) : 0;
}

float USelvaStructureStateComponent::GetChestCapacity() const
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	return Recipe && Recipe->Function == ESelvaStructureFunction::Chest ? FMath::Max(1.f, Recipe->ContainerCapacity) : 0.f;
}

void USelvaStructureStateComponent::DebugAgeDrying(float Seconds)
{
	for (FSelvaDryingSlot& Slot : Drying)
	{
		Slot.DoneAt -= Seconds;
	}
	MarkChanged();
}

float USelvaStructureStateComponent::GetFillRate() const
{
	return IsRaining(GetWorld()) ? WaterPerSecondRain : WaterPerSecondDry;
}

void USelvaStructureStateComponent::DebugSetWater(float Units)
{
	Water = FMath::Clamp(Units, 0.f, GetWaterCapacity());
	MarkChanged();
}

// ---------------------------------------------------------------------------------------
// Dégâts, réparation
// ---------------------------------------------------------------------------------------

float USelvaStructureStateComponent::ApplyStructureDamage(float Amount, AActor* By)
{
	ASelvaBuildSite* Site = GetSite();
	if (!Site || !Site->HasAuthority() || Site->IsRemoved() || !Site->IsComplete() || Amount <= 0.f || Health <= 0.f)
	{
		return 0.f;
	}
	const float Applied = FMath::Min(Amount, Health);
	Health -= Applied;
	UE_LOG(LogSelva, Log, TEXT("[Construction] %s (%s) frappé par %s : %.0f / %.0f PV"), *Site->GetName(), *Site->GetRecipeId().ToString(),
		*GetNameSafe(By), Health, GetMaxHealth());
	if (Health <= 0.f)
	{
		Health = 0.f;
		Site->DestroyByDamage(By);
	}
	else
	{
		MarkChanged();
	}
	return Applied;
}

float USelvaStructureStateComponent::GetRepairPerUnit() const
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Recipe)
	{
		return 0.f;
	}
	// Une unité de la ressource principale rend 1,5 fois sa part des PV (au moins 10).
	const int32 Units = FMath::Max(1, Recipe->GetTotalCost(Recipe->GetRepairResource()));
	return FMath::Max(10.f, GetMaxHealth() * 1.5f / Units);
}

ESelvaActionResult USelvaStructureStateComponent::Repair(ISelvaResourceHolder* Holder)
{
	const ASelvaBuildSite* Site = GetSite();
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Site || !Recipe || !Site->HasAuthority() || Site->IsRemoved() || !Site->IsComplete())
	{
		return ESelvaActionResult::Invalid;
	}
	if (!IsDamaged())
	{
		return ESelvaActionResult::NothingToDo;
	}
	if (!Holder || !Holder->TryConsumeResource(Recipe->GetRepairResource(), 1))
	{
		return ESelvaActionResult::NoResource;
	}
	Health = FMath::Min(GetMaxHealth(), Health + GetRepairPerUnit());
	UE_LOG(LogSelva, Log, TEXT("[Construction] %s réparé : %.0f / %.0f PV"), *Site->GetName(), Health, GetMaxHealth());
	MarkChanged();
	return ESelvaActionResult::Repaired;
}

// ---------------------------------------------------------------------------------------
// Utilisation
// ---------------------------------------------------------------------------------------

ESelvaActionResult USelvaStructureStateComponent::ServerUse(APawn* User, FName ItemId, bool bAlt)
{
	const ASelvaBuildSite* Site = GetSite();
	if (!Site || !Site->HasAuthority() || Site->IsRemoved() || !User)
	{
		return ESelvaActionResult::Invalid;
	}
	switch (Site->GetActiveFunction())
	{
	case ESelvaStructureFunction::Chest: return UseChest(User, ItemId, bAlt);
	case ESelvaStructureFunction::DryingRack: return UseDryingRack(User);
	case ESelvaStructureFunction::WaterCollector: return UseWater(User, bAlt);
	case ESelvaStructureFunction::Trap: return UseTrap(User);
	default: return ESelvaActionResult::Invalid;
	}
}

float USelvaStructureStateComponent::GetChestWeight() const
{
	float Weight = 0.f;
	for (const FSelvaItemStack& Stack : ChestItems)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
		Weight += Def ? Def->Weight * Stack.Count : 0.f;
	}
	return Weight;
}

int32 USelvaStructureStateComponent::ChestCountOf(FName ItemId) const
{
	int32 Count = 0;
	for (const FSelvaItemStack& Stack : ChestItems)
	{
		Count += Stack.ItemId == ItemId ? Stack.Count : 0;
	}
	return Count;
}

int32 USelvaStructureStateComponent::ChestAdd(FName ItemId, int32 Count, float SpoilAt)
{
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	if (!Def || Count <= 0 || GetChestCapacity() <= 0.f || Def->bCarriedInHands)
	{
		return 0;
	}
	int32 Room = Count;
	if (Def->Weight > 0.f)
	{
		Room = FMath::Min(Count, FMath::FloorToInt((GetChestCapacity() - GetChestWeight()) / Def->Weight + KINDA_SMALL_NUMBER));
	}
	if (Room <= 0)
	{
		return 0;
	}
	FSelvaItemStack* Stack = ChestItems.FindByPredicate([ItemId](const FSelvaItemStack& S) { return S.ItemId == ItemId; });
	if (!Stack)
	{
		if (ChestItems.Num() >= 48)
		{
			return 0;
		}
		Stack = &ChestItems.AddDefaulted_GetRef();
		Stack->ItemId = ItemId;
	}
	Stack->Count += Room;
	if (SpoilAt > 0.f)
	{
		Stack->SpoilAt = Stack->SpoilAt > 0.f ? FMath::Min(Stack->SpoilAt, SpoilAt) : SpoilAt;
	}
	MarkChanged();
	return Room;
}

bool USelvaStructureStateComponent::ChestRemove(FName ItemId, int32 Count)
{
	const int32 Index = ChestItems.IndexOfByPredicate([ItemId](const FSelvaItemStack& S) { return S.ItemId == ItemId; });
	if (Index == INDEX_NONE || Count <= 0 || ChestItems[Index].Count < Count)
	{
		return false;
	}
	ChestItems[Index].Count -= Count;
	if (ChestItems[Index].Count <= 0)
	{
		ChestItems.RemoveAt(Index);
	}
	MarkChanged();
	return true;
}

ESelvaActionResult USelvaStructureStateComponent::UseChest(APawn* User, FName ItemId, bool bAlt)
{
	USelvaInventoryComponent* Inventory = InventoryOf(User);
	if (!Inventory)
	{
		return ESelvaActionResult::Invalid;
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	const bool bCanDeposit = !bAlt && Def && !Def->bStarterGear && !Def->bCarriedInHands && Inventory->CountOf(ItemId) > 0;
	if (bCanDeposit)
	{
		float SpoilAt = 0.f;
		for (const FSelvaItemStack& Stack : Inventory->GetSlots())
		{
			if (Stack.ItemId == ItemId && Stack.SpoilAt > 0.f)
			{
				SpoilAt = SpoilAt > 0.f ? FMath::Min(SpoilAt, Stack.SpoilAt) : Stack.SpoilAt;
			}
		}
		const int32 Added = ChestAdd(ItemId, Inventory->CountOf(ItemId), SpoilAt);
		if (Added <= 0)
		{
			return ESelvaActionResult::StorageFull;
		}
		Inventory->RemoveItem(ItemId, Added);
		UE_LOG(LogSelva, Log, TEXT("[Construction] %s range %d %s dans %s"), *GetNameSafe(User), Added, *ItemId.ToString(), *GetOwner()->GetName());
		return ESelvaActionResult::Ok;
	}
	// Tout reprendre, dans la limite du sac.
	if (ChestItems.Num() == 0)
	{
		return ESelvaActionResult::StorageEmpty;
	}
	int32 Taken = 0;
	const TArray<FSelvaItemStack> Copy = ChestItems;
	for (const FSelvaItemStack& Stack : Copy)
	{
		const int32 Want = FMath::Min(Stack.Count, Inventory->RoomFor(Stack.ItemId));
		if (Want <= 0)
		{
			continue;
		}
		const int32 Added = Inventory->AddItem(Stack.ItemId, Want, Stack.SpoilAt > 0.f ? Stack.SpoilAt : -1.f);
		if (Added > 0)
		{
			ChestRemove(Stack.ItemId, Added);
			Taken += Added;
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Construction] %s reprend %d objet(s) de %s"), *GetNameSafe(User), Taken, *GetOwner()->GetName());
	return Taken > 0 ? ESelvaActionResult::Ok : ESelvaActionResult::NoRoom;
}

int32 USelvaStructureStateComponent::CountDried() const
{
	const float Now = ServerNow();
	int32 Count = 0;
	for (const FSelvaDryingSlot& Slot : Drying)
	{
		Count += Now >= Slot.DoneAt ? 1 : 0;
	}
	return Count;
}

ESelvaActionResult USelvaStructureStateComponent::HangToDry(FName RawItemId)
{
	if (Drying.Num() >= GetDryingCapacity())
	{
		return ESelvaActionResult::StorageFull;
	}
	if (RawItemId != SelvaItems::Ids::RawMeat && RawItemId != SelvaItems::Ids::RawFish)
	{
		return ESelvaActionResult::Invalid;
	}
	FSelvaDryingSlot& Slot = Drying.AddDefaulted_GetRef();
	Slot.ItemId = RawItemId;
	Slot.DoneAt = ServerNow() + GetDryingSeconds();
	MarkChanged();
	return ESelvaActionResult::Ok;
}

ESelvaActionResult USelvaStructureStateComponent::UseDryingRack(APawn* User)
{
	USelvaInventoryComponent* Inventory = InventoryOf(User);
	if (!Inventory)
	{
		return ESelvaActionResult::Invalid;
	}
	// 1. Reprendre ce qui est sec.
	if (CountDried() > 0)
	{
		const float Now = ServerNow();
		int32 Taken = 0;
		for (int32 i = Drying.Num() - 1; i >= 0; --i)
		{
			if (Now >= Drying[i].DoneAt && Inventory->AddItem(SelvaItems::Ids::DriedMeat, 1) == 1)
			{
				Drying.RemoveAt(i);
				++Taken;
			}
		}
		MarkChanged();
		return Taken > 0 ? ESelvaActionResult::Ok : ESelvaActionResult::NoRoom;
	}
	// 2. Suspendre la viande et le poisson crus portés.
	int32 Hung = 0;
	for (const FName Raw : { SelvaItems::Ids::RawMeat, SelvaItems::Ids::RawFish })
	{
		while (Drying.Num() < GetDryingCapacity() && Inventory->CountOf(Raw) > 0 && Inventory->RemoveItem(Raw, 1))
		{
			HangToDry(Raw);
			++Hung;
		}
	}
	if (Hung > 0)
	{
		UE_LOG(LogSelva, Log, TEXT("[Construction] %s suspend %d morceau(x) au séchoir %s"), *GetNameSafe(User), Hung, *GetOwner()->GetName());
		return ESelvaActionResult::Ok;
	}
	return Drying.Num() >= GetDryingCapacity() ? ESelvaActionResult::StorageFull : ESelvaActionResult::NothingToDo;
}

ESelvaActionResult USelvaStructureStateComponent::UseWater(APawn* User, bool bAlt)
{
	if (Water < 1.f)
	{
		return ESelvaActionResult::StorageEmpty;
	}
	USelvaInventoryComponent* Inventory = InventoryOf(User);
	if (!bAlt && Inventory && Inventory->CountOf(SelvaItems::Ids::Canteen) > 0)
	{
		if (Inventory->RemoveItem(SelvaItems::Ids::Canteen, 1))
		{
			if (Inventory->AddItem(SelvaItems::Ids::CanteenFull, 1) < 1)
			{
				Inventory->AddItem(SelvaItems::Ids::Canteen, 1);
				return ESelvaActionResult::NoRoom;
			}
			Water -= 1.f;
			MarkChanged();
			return ESelvaActionResult::Ok;
		}
	}
	USelvaSurvivalComponent* Survival = User->FindComponentByClass<USelvaSurvivalComponent>();
	if (!Survival)
	{
		return ESelvaActionResult::Invalid;
	}
	Survival->Drink(DrinkAmount);
	Water -= 1.f;
	MarkChanged();
	return ESelvaActionResult::Ok;
}

ESelvaActionResult USelvaStructureStateComponent::UseTrap(APawn* User)
{
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Recipe)
	{
		return ESelvaActionResult::Invalid;
	}
	if (bTrapArmed)
	{
		return ESelvaActionResult::NothingToDo;
	}
	const ESelvaResource Cost = Recipe->TrapKind == ESelvaTrapKind::MutantCage ? ESelvaResource::Rope : ESelvaResource::Stick;
	ISelvaResourceHolder* Holder = Cast<ISelvaResourceHolder>(User->GetPlayerState());
	if (!Holder || !Holder->TryConsumeResource(Cost, 1))
	{
		return ESelvaActionResult::NoResource;
	}
	ReleaseHeld();
	SetTrapArmed(true);
	return ESelvaActionResult::Ok;
}

void USelvaStructureStateComponent::SetTrapArmed(bool bArmed)
{
	if (bTrapArmed != bArmed)
	{
		bTrapArmed = bArmed;
		MarkChanged();
	}
}

void USelvaStructureStateComponent::DropContents()
{
	ASelvaBuildSite* Site = GetSite();
	if (!Site || !Site->HasAuthority())
	{
		return;
	}
	UWorld* World = GetWorld();
	int32 Index = 0;
	const int32 Total = ChestItems.Num() + Drying.Num();
	auto SpotFor = [&](int32 i)
	{
		const float Angle = 2.f * PI * i / FMath::Max(1, Total);
		FVector Spot = Site->GetActorLocation() + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 80.f + FVector(0.f, 0.f, 200.f);
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaStructureDrop), false, Site);
		if (World->LineTraceSingleByChannel(Hit, Spot, Spot - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, Params))
		{
			Spot = Hit.ImpactPoint;
		}
		return Spot;
	};
	for (const FSelvaItemStack& Stack : ChestItems)
	{
		ASelvaItemPickup::SpawnPickup(World, Stack.ItemId, Stack.Count, SpotFor(Index++), 0.f);
	}
	const float Now = ServerNow();
	for (const FSelvaDryingSlot& Slot : Drying)
	{
		ASelvaItemPickup::SpawnPickup(World, Now >= Slot.DoneAt ? SelvaItems::Ids::DriedMeat : Slot.ItemId, 1, SpotFor(Index++), 0.f);
	}
	ChestItems.Reset();
	Drying.Reset();
	ReleaseHeld();
}

// ---------------------------------------------------------------------------------------
// Pieux et pièges
// ---------------------------------------------------------------------------------------

void USelvaStructureStateComponent::ReleaseHeld()
{
	if (ACharacter* Character = Cast<ACharacter>(Held.Get()))
	{
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
		{
			Move->SetMovementMode(MOVE_Walking);
		}
		UE_LOG(LogSelva, Log, TEXT("[Construction] %s libéré du piège %s"), *Character->GetName(), *GetNameSafe(GetOwner()));
	}
	Held.Reset();
}

void USelvaStructureStateComponent::ServerScan()
{
	ASelvaBuildSite* Site = GetSite();
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Site || !Recipe || !Site->HasAuthority() || Site->IsRemoved() || !Site->IsComplete())
	{
		return;
	}
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();

	// Piège à mutant : la prise reste immobile, et souffre.
	if (APawn* Prisoner = Held.Get())
	{
		if (Now >= HeldUntil || !IsCreature(Prisoner))
		{
			ReleaseHeld();
		}
		else
		{
			if (ACharacter* Character = Cast<ACharacter>(Prisoner))
			{
				Character->GetCharacterMovement()->DisableMovement();
			}
			if (AAIController* AI = Cast<AAIController>(Prisoner->GetController()))
			{
				AI->StopMovement();
			}
			UGameplayStatics::ApplyDamage(Prisoner, CageDamagePerSecond * ScanInterval, nullptr, Site, UDamageType::StaticClass());
		}
	}

	const bool bTrap = Recipe->Function == ESelvaStructureFunction::Trap;
	if (bTrap && !bTrapArmed)
	{
		return;
	}
	// Victimes : créatures (Greffés, animaux) dans l'emprise agrandie. Jamais les joueurs ni les compagnons.
	const FQuat Rotation = Site->GetActorQuat();
	const FVector Center = Site->GetActorLocation() + Rotation.RotateVector(FVector(Recipe->FootprintOffset.X, Recipe->FootprintOffset.Y, 0.f))
		+ FVector(0.f, 0.f, Recipe->FootprintExtent.Z);
	const FVector Extent = Recipe->FootprintExtent + FVector(50.f, 50.f, 60.f);
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaStructureScan), false, Site);
	World->OverlapMultiByObjectType(Overlaps, Center, Rotation, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(Extent), Params);
	TSet<AActor*> Seen;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Victim = Overlap.GetActor();
		if (!Victim || Seen.Contains(Victim) || !IsCreature(Victim))
		{
			continue;
		}
		Seen.Add(Victim);
		if (!bTrap)
		{
			// Pieux : une blessure par seconde et par créature ; les pieux s'usent à chaque fois.
			float& Last = LastHit.FindOrAdd(Victim, -100.f);
			if (Now - Last < 1.f)
			{
				continue;
			}
			Last = Now;
			UGameplayStatics::ApplyDamage(Victim, SpikeDamage, nullptr, Site, UDamageType::StaticClass());
			UE_LOG(LogSelva, Log, TEXT("[Construction] pieux %s : %s blessé"), *Site->GetName(), *Victim->GetName());
			if (ApplyStructureDamage(SpikeWear, Victim) > 0.f && Health <= 0.f)
			{
				return; // détruits
			}
			continue;
		}
		// Pièges : un seul déclenchement, sur la bonne proie.
		const ASelvaAnimal* Animal = Cast<ASelvaAnimal>(Victim);
		switch (Recipe->TrapKind)
		{
		case ESelvaTrapKind::Snare:
			if (!Animal || Animal->GetSpeciesData().MaxHealth > SnareMaxPrey)
			{
				continue;
			}
			UGameplayStatics::ApplyDamage(Victim, 1000.f, nullptr, Site, UDamageType::StaticClass());
			break;
		case ESelvaTrapKind::SpringSpike:
			UGameplayStatics::ApplyDamage(Victim, SpringDamage, nullptr, Site, UDamageType::StaticClass());
			break;
		case ESelvaTrapKind::MutantCage:
		{
			APawn* Pawn = Cast<APawn>(Victim);
			if (!Cast<ASelvaEnemyCharacter>(Victim) || !Pawn)
			{
				continue;
			}
			Held = Pawn;
			HeldUntil = Now + CageSeconds;
			if (ACharacter* Character = Cast<ACharacter>(Pawn))
			{
				Character->GetCharacterMovement()->DisableMovement();
			}
			break;
		}
		}
		UE_LOG(LogSelva, Log, TEXT("[Construction] piège %s (%d) déclenché par %s"), *Site->GetName(), static_cast<int32>(Recipe->TrapKind), *Victim->GetName());
		SetTrapArmed(false);
		return;
	}
}

// ---------------------------------------------------------------------------------------
// Visuel (contenu du séchoir, niveau d'eau, piège armé)
// ---------------------------------------------------------------------------------------

void USelvaStructureStateComponent::RefreshVisual()
{
	ASelvaBuildSite* Site = GetSite();
	const USelvaStructureRecipe* Recipe = GetRecipe();
	if (!Site || !Recipe || Site->IsPreview() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const ESelvaStructureFunction Function = Site->GetActiveFunction();
	struct FWanted { const TCHAR* Shape; FTransform Xf; FLinearColor Color; };
	TArray<FWanted> Wanted;
	if (Function == ESelvaStructureFunction::DryingRack)
	{
		const float Now = ServerNow();
		for (int32 i = 0; i < Drying.Num(); ++i)
		{
			const bool bDry = Now >= Drying[i].DoneAt;
			Wanted.Add({ SelvaShapes::CubePath, FTransform(FRotator::ZeroRotator, FVector(0.f, -75.f + 30.f * i, 115.f), FVector(0.12f, 0.06f, 0.22f)),
				bDry ? FLinearColor(0.3f, 0.12f, 0.06f) : FLinearColor(0.7f, 0.15f, 0.15f) });
		}
	}
	else if (Function == ESelvaStructureFunction::WaterCollector)
	{
		const float Fill = GetWaterCapacity() > 0.f ? Water / GetWaterCapacity() : 0.f;
		if (Fill > 0.01f)
		{
			Wanted.Add({ SelvaShapes::CylinderPath, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 12.f + 30.f * Fill), FVector(0.85f, 0.85f, 0.6f * Fill)),
				FLinearColor(0.15f, 0.35f, 0.55f) });
		}
	}
	else if (Function == ESelvaStructureFunction::Trap)
	{
		// Repère : vert armé, rouge déclenché.
		Wanted.Add({ SelvaShapes::SpherePath, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 8.f), FVector(0.12f)),
			bTrapArmed ? FLinearColor(0.2f, 0.6f, 0.2f) : FLinearColor(0.7f, 0.1f, 0.1f) });
	}
	while (ContentMeshes.Num() > Wanted.Num())
	{
		if (UStaticMeshComponent* Mesh = ContentMeshes.Pop())
		{
			Mesh->DestroyComponent();
		}
	}
	for (int32 i = 0; i < Wanted.Num(); ++i)
	{
		if (!ContentMeshes.IsValidIndex(i))
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Site);
			Mesh->SetupAttachment(Site->GetRootComponent());
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->RegisterComponent();
			ContentMeshes.Add(Mesh);
		}
		UStaticMeshComponent* Mesh = ContentMeshes[i];
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Wanted[i].Shape));
		Mesh->SetRelativeTransform(Wanted[i].Xf);
		SelvaShapes::ApplyColor(Mesh, Wanted[i].Color, 0.6f);
	}
}

// ---------------------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------------------

void USelvaStructureStateComponent::DescribeState(TArray<FString>& OutLines) const
{
	const ASelvaBuildSite* Site = GetSite();
	if (!Site || !Site->IsComplete())
	{
		return;
	}
	if (IsDamaged())
	{
		OutLines.Add(FString::Printf(TEXT("Solidité %d / %d"), FMath::CeilToInt(Health), FMath::RoundToInt(GetMaxHealth())));
	}
	switch (Site->GetActiveFunction())
	{
	case ESelvaStructureFunction::Chest:
		OutLines.Add(FString::Printf(TEXT("Coffre : %d objet(s), %.1f / %.0f kg"), ChestItems.Num(), GetChestWeight(), GetChestCapacity()));
		for (int32 i = 0; i < FMath::Min(4, ChestItems.Num()); ++i)
		{
			const USelvaItemDefinition* Def = SelvaItems::Find(ChestItems[i].ItemId);
			OutLines.Add(FString::Printf(TEXT("  %s x%d"), Def ? *Def->DisplayName.ToString() : *ChestItems[i].ItemId.ToString(), ChestItems[i].Count));
		}
		break;
	case ESelvaStructureFunction::DryingRack:
		OutLines.Add(FString::Printf(TEXT("Séchoir : %d / %d, %d sec(s)"), Drying.Num(), GetDryingCapacity(), CountDried()));
		break;
	case ESelvaStructureFunction::WaterCollector:
		OutLines.Add(FString::Printf(TEXT("Eau : %d / %d gorgées%s"), FMath::FloorToInt(Water), FMath::RoundToInt(GetWaterCapacity()), IsRaining(GetWorld()) ? TEXT(" (il pleut)") : TEXT("")));
		break;
	case ESelvaStructureFunction::Trap:
		OutLines.Add(bTrapArmed ? TEXT("Armé") : TEXT("Déclenché"));
		break;
	default:
		break;
	}
}

FString USelvaStructureStateComponent::DescribeUse(const APawn* Viewer) const
{
	const ASelvaBuildSite* Site = GetSite();
	if (!Site || !Site->IsComplete())
	{
		return FString();
	}
	switch (Site->GetActiveFunction())
	{
	case ESelvaStructureFunction::Chest: return TEXT("E : ranger l'objet choisi   Ctrl+E : tout reprendre");
	case ESelvaStructureFunction::DryingRack: return CountDried() > 0 ? TEXT("E : prendre la viande séchée") : TEXT("E : suspendre la viande crue");
	case ESelvaStructureFunction::WaterCollector: return TEXT("E : remplir la gourde   Ctrl+E : boire");
	case ESelvaStructureFunction::Trap:
	{
		const USelvaStructureRecipe* Recipe = GetRecipe();
		return bTrapArmed ? FString() : (Recipe && Recipe->TrapKind == ESelvaTrapKind::MutantCage ? TEXT("E : réarmer (1 corde)") : TEXT("E : réarmer (1 bâton)"));
	}
	default: return FString();
	}
}

// ---------------------------------------------------------------------------------------
// Sauvegarde (durées restantes, pas d'heures serveur)
// ---------------------------------------------------------------------------------------

void USelvaStructureStateComponent::SerializeForSave(FArchive& Ar)
{
	int32 Version = SaveVersion;
	Ar << Version;
	Ar << Health;
	Ar << Water;
	bool bArmed = bTrapArmed;
	Ar << bArmed;
	const float WorldNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const float Now = ServerNow();

	int32 NumChest = ChestItems.Num();
	Ar << NumChest;
	if (Ar.IsLoading())
	{
		ChestItems.Reset();
	}
	for (int32 i = 0; i < NumChest; ++i)
	{
		FSelvaItemStack Stack = Ar.IsLoading() ? FSelvaItemStack() : ChestItems[i];
		FString Id = Stack.ItemId.ToString();
		float SpoilIn = Stack.SpoilAt > 0.f ? FMath::Max(1.f, Stack.SpoilAt - WorldNow) : 0.f;
		Ar << Id << Stack.Count << SpoilIn;
		if (Ar.IsLoading() && Stack.Count > 0)
		{
			Stack.ItemId = FName(*Id);
			Stack.SpoilAt = SpoilIn > 0.f ? WorldNow + SpoilIn : 0.f;
			ChestItems.Add(Stack);
		}
	}

	int32 NumDrying = Drying.Num();
	Ar << NumDrying;
	if (Ar.IsLoading())
	{
		Drying.Reset();
	}
	for (int32 i = 0; i < NumDrying; ++i)
	{
		FSelvaDryingSlot Slot = Ar.IsLoading() ? FSelvaDryingSlot() : Drying[i];
		FString Id = Slot.ItemId.ToString();
		float Remaining = FMath::Max(0.f, Slot.DoneAt - Now);
		Ar << Id << Remaining;
		if (Ar.IsLoading())
		{
			Slot.ItemId = FName(*Id);
			Slot.DoneAt = Now + Remaining;
			Drying.Add(Slot);
		}
	}

	if (Ar.IsLoading())
	{
		const ASelvaBuildSite* Site = GetSite();
		if (Site && Site->IsComplete())
		{
			Health = FMath::Clamp(Health, 1.f, GetMaxHealth());
		}
		bTrapArmed = bArmed;
		Water = FMath::Clamp(Water, 0.f, FMath::Max(0.f, GetWaterCapacity()));
		MarkChanged();
	}
}
