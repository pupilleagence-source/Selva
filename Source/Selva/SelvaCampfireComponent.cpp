// Selva - feu de camp : allumage, combustible et cuisson (voir l'en-tête).

#include "SelvaCampfireComponent.h"
#include "SelvaAudio.h"
#include "Components/AudioComponent.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaBuildSite.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaResources.h"
#include "SelvaShapes.h"

namespace
{
	// Places sur le feu (degrés), entre les trois bûches du tipi (0°, 120°, 240°).
	constexpr float SlotAngles[] = { 45.f, 75.f, 165.f, 195.f, 285.f, 315.f, 15.f, 105.f };
	constexpr float SlotRadius = 33.f;
	constexpr float SlotHeight = 16.f;

	const FLinearColor RawColor(0.7f, 0.15f, 0.15f);
	const FLinearColor CookedColor(0.42f, 0.2f, 0.08f);
	const FLinearColor BurntColor(0.05f, 0.04f, 0.035f);
}

USelvaCampfireComponent::USelvaCampfireComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // seulement pour le visuel d'un feu terminé
	PrimaryComponentTick.TickInterval = 0.f;
	FuelSeconds = InitialFuel;
}

void USelvaCampfireComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaCampfireComponent, bLit);
	DOREPLIFETIME(USelvaCampfireComponent, FuelSeconds);
	DOREPLIFETIME(USelvaCampfireComponent, FuelRefTime);
	DOREPLIFETIME(USelvaCampfireComponent, Slots);
}

void USelvaCampfireComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BurnOutTimer);
	}
	ClearVisual();
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------
// Lecture
// ---------------------------------------------------------------------------------------

ASelvaBuildSite* USelvaCampfireComponent::GetSite() const
{
	return Cast<ASelvaBuildSite>(GetOwner());
}

bool USelvaCampfireComponent::IsFireStructure() const
{
	const ASelvaBuildSite* Site = GetSite();
	return Site && !Site->IsPreview() && Site->GetActiveFunction() == ESelvaStructureFunction::Fire;
}

float USelvaCampfireComponent::ServerNow() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.f;
	}
	const AGameStateBase* GS = World->GetGameState();
	return GS ? GS->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

float USelvaCampfireComponent::GetFuelRemaining() const
{
	return bLit ? FMath::Max(0.f, FuelSeconds - (ServerNow() - FuelRefTime)) : FuelSeconds;
}

float USelvaCampfireComponent::GetCookSeconds(int32 Index) const
{
	if (!Slots.IsValidIndex(Index))
	{
		return 0.f;
	}
	const FSelvaCookingSlot& Slot = Slots[Index];
	if (!bLit || Slot.CookFrom < 0.f)
	{
		return Slot.CookBase;
	}
	// La cuisson s'arrête avec le feu, même si l'extinction n'est pas encore arrivée chez ce client.
	const float End = FMath::Min(ServerNow(), FuelRefTime + FuelSeconds);
	return Slot.CookBase + FMath::Max(0.f, End - Slot.CookFrom);
}

float USelvaCampfireComponent::GetCookProgress(int32 Index) const
{
	const USelvaItemDefinition* Def = Slots.IsValidIndex(Index) ? SelvaItems::Find(Slots[Index].ItemId) : nullptr;
	if (!Def)
	{
		return 0.f;
	}
	const float T = GetCookSeconds(Index);
	if (T < Def->CookSeconds)
	{
		return T / FMath::Max(1.f, Def->CookSeconds);
	}
	return 1.f + FMath::Min(1.f, (T - Def->CookSeconds) / FMath::Max(1.f, Def->BurnSeconds));
}

ESelvaCookState USelvaCampfireComponent::GetCookState(int32 Index) const
{
	const USelvaItemDefinition* Def = Slots.IsValidIndex(Index) ? SelvaItems::Find(Slots[Index].ItemId) : nullptr;
	if (!Def)
	{
		return ESelvaCookState::Raw;
	}
	const float T = GetCookSeconds(Index);
	if (!Def->BurntVersion.IsNone() && T >= Def->CookSeconds + Def->BurnSeconds)
	{
		return ESelvaCookState::Burnt;
	}
	return T >= Def->CookSeconds ? ESelvaCookState::Cooked : ESelvaCookState::Raw;
}

FName USelvaCampfireComponent::ResultFor(int32 Index) const
{
	const USelvaItemDefinition* Def = Slots.IsValidIndex(Index) ? SelvaItems::Find(Slots[Index].ItemId) : nullptr;
	if (!Def)
	{
		return NAME_None;
	}
	switch (GetCookState(Index))
	{
	case ESelvaCookState::Burnt: return Def->BurntVersion;
	case ESelvaCookState::Cooked: return Def->CookedVersion;
	default: return Def->ItemId;
	}
}

FVector USelvaCampfireComponent::SlotLocation(int32 Index) const
{
	const float A = FMath::DegreesToRadians(SlotAngles[Index % UE_ARRAY_COUNT(SlotAngles)]);
	return FVector(FMath::Cos(A) * SlotRadius, FMath::Sin(A) * SlotRadius, SlotHeight);
}

FString USelvaCampfireComponent::DescribeInteraction(const USelvaInventoryComponent* Inventory, const ISelvaResourceHolder* Holder) const
{
	// Même ordre que ServerInteract.
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const ESelvaCookState State = GetCookState(i);
		if (State != ESelvaCookState::Raw)
		{
			return State == ESelvaCookState::Burnt ? TEXT("E : reprendre (brûlé)") : TEXT("E : reprendre (cuit)");
		}
	}
	const FSelvaItemStack* Selected = Inventory ? Inventory->GetSelectedStack() : nullptr;
	const USelvaItemDefinition* SelectedDef = Selected ? SelvaItems::Find(Selected->ItemId) : nullptr;
	if (SelectedDef && SelectedDef->IsCookable())
	{
		return Slots.Num() < MaxSlots ? FString::Printf(TEXT("E : poser %s sur le feu"), *SelectedDef->DisplayName.ToString().ToLower()) : TEXT("Plus de place sur le feu");
	}
	const float Fuel = GetFuelRemaining();
	if (!bLit && Fuel > 0.f)
	{
		return TEXT("E : allumer (briquet)");
	}
	if (Holder && Holder->GetResourceCount(ESelvaResource::Log) > 0)
	{
		return TEXT("E : mettre une bûche");
	}
	if (SelectedDef && SelectedDef->ItemId == SelvaItems::Ids::Stick)
	{
		return TEXT("E : mettre un bâton");
	}
	if (!bLit && Slots.Num() > 0)
	{
		return TEXT("E : reprendre (cru)");
	}
	if (!bLit)
	{
		return TEXT("Plus de bois : porte une bûche ou choisis un bâton (Tab)");
	}
	return TEXT("Choisis de la viande crue (Tab) pour la cuire");
}

// ---------------------------------------------------------------------------------------
// Serveur
// ---------------------------------------------------------------------------------------

void USelvaCampfireComponent::MarkChanged()
{
	if (AActor* Owner = GetOwner())
	{
		Owner->FlushNetDormancy();
		Owner->ForceNetUpdate();
	}
	RefreshVisual(); // hôte (listen server) : pas d'OnRep chez lui
}

FString USelvaCampfireComponent::ServerInteract(USelvaInventoryComponent* Inventory, ISelvaResourceHolder* Holder, FName SelectedItem, bool& bOutPositive)
{
	bOutPositive = false;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Inventory || !IsFireStructure())
	{
		return TEXT("Action impossible");
	}
	// 1. Reprendre ce qui est cuit ou brûlé (le plus avancé d'abord).
	int32 Best = INDEX_NONE;
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		if (GetCookState(i) != ESelvaCookState::Raw && (Best == INDEX_NONE || GetCookSeconds(i) > GetCookSeconds(Best)))
		{
			Best = i;
		}
	}
	if (Best != INDEX_NONE)
	{
		const FName Got = ServerTakeSlot(Best, Inventory);
		if (Got.IsNone())
		{
			return TEXT("Trop lourd");
		}
		bOutPositive = true;
		const USelvaItemDefinition* Def = SelvaItems::Find(Got);
		return FString::Printf(TEXT("%s récupérée"), Def ? *Def->DisplayName.ToString() : *Got.ToString());
	}

	// 2. Poser l'objet cuisable sélectionné (s'il est vraiment dans l'inventaire).
	const USelvaItemDefinition* SelectedDef = !SelectedItem.IsNone() && Inventory->CountOf(SelectedItem) > 0 ? SelvaItems::Find(SelectedItem) : nullptr;
	if (SelectedDef && SelectedDef->IsCookable())
	{
		if (Slots.Num() >= MaxSlots)
		{
			return TEXT("Plus de place sur le feu");
		}
		if (!Inventory->RemoveItem(SelectedDef->ItemId, 1))
		{
			return TEXT("Action impossible");
		}
		ServerPlaceItem(SelectedDef->ItemId);
		bOutPositive = true;
		return bLit ? TEXT("Sur le feu : reprends-la cuite, avant qu'elle brûle") : TEXT("Posée sur le feu éteint : allume-le (E)");
	}

	// 3. Allumer.
	if (!bLit && GetFuelRemaining() > 0.f)
	{
		if (Inventory->CountOf(SelvaItems::Ids::Lighter) <= 0)
		{
			return TEXT("Il faut un briquet");
		}
		ServerLight();
		bOutPositive = true;
		return TEXT("Feu allumé");
	}

	// 4. Combustible : bûche portée, puis bâton sélectionné.
	if (Holder && Holder->GetResourceCount(ESelvaResource::Log) > 0)
	{
		if (GetFuelRemaining() >= MaxFuel - 1.f)
		{
			return TEXT("Le feu a assez de bois");
		}
		if (!Holder->TryConsumeResource(ESelvaResource::Log, 1))
		{
			return TEXT("Action impossible");
		}
		ServerAddFuel(LogFuel);
		bOutPositive = true;
		return bLit ? TEXT("Bûche ajoutée au feu") : TEXT("Bûche ajoutée : E pour allumer");
	}
	if (SelectedDef && SelectedDef->ItemId == SelvaItems::Ids::Stick)
	{
		if (GetFuelRemaining() >= MaxFuel - 1.f)
		{
			return TEXT("Le feu a assez de bois");
		}
		if (!Inventory->RemoveItem(SelvaItems::Ids::Stick, 1))
		{
			return TEXT("Action impossible");
		}
		ServerAddFuel(StickFuel);
		bOutPositive = true;
		return bLit ? TEXT("Bâton ajouté au feu") : TEXT("Bâton ajouté : E pour allumer");
	}

	// 5. Feu éteint : reprendre ce qui est resté cru.
	if (!bLit && Slots.Num() > 0)
	{
		const FName Got = ServerTakeSlot(Slots.Num() - 1, Inventory);
		if (Got.IsNone())
		{
			return TEXT("Trop lourd");
		}
		bOutPositive = true;
		return TEXT("Repris cru");
	}
	return !bLit ? TEXT("Plus de bois : porte une bûche ou choisis un bâton (Tab)") : TEXT("Choisis de la viande crue (Tab) pour la cuire");
}

void USelvaCampfireComponent::SerializeForSave(FArchive& Ar)
{
	bool bWasLit = bLit;
	float Fuel = GetFuelRemaining();
	int32 Num = Slots.Num();
	Ar << bWasLit << Fuel << Num;
	Num = FMath::Clamp(Num, 0, 32);
	TArray<FName> Ids;
	TArray<float> Cooked;
	Ids.SetNum(Num);
	Cooked.SetNum(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		if (Ar.IsSaving())
		{
			Ids[i] = Slots[i].ItemId;
			Cooked[i] = GetCookSeconds(i);
		}
		Ar << Ids[i] << Cooked[i];
	}
	if (!Ar.IsLoading() || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	// Chargement : la cuisson acquise est figée, puis le feu repart de maintenant s'il brûlait.
	GetWorld()->GetTimerManager().ClearTimer(BurnOutTimer);
	bLit = false;
	Slots.Reset();
	for (int32 i = 0; i < Num; ++i)
	{
		FSelvaCookingSlot& Slot = Slots.AddDefaulted_GetRef();
		Slot.ItemId = Ids[i];
		Slot.CookBase = FMath::Max(0.f, Cooked[i]);
		Slot.CookFrom = -1.f;
	}
	FuelSeconds = FMath::Clamp(Fuel, 0.f, MaxFuel);
	FuelRefTime = ServerNow();
	if (!(bWasLit && ServerLight()))
	{
		MarkChanged();
	}
	RefreshVisual();
}

bool USelvaCampfireComponent::ServerLight()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bLit || FuelSeconds <= 0.f)
	{
		return false;
	}
	const float Now = ServerNow();
	bLit = true;
	FuelRefTime = Now;
	for (FSelvaCookingSlot& Slot : Slots)
	{
		Slot.CookFrom = Now;
	}
	ScheduleBurnOut();
	UE_LOG(LogSelva, Log, TEXT("%s : feu allumé (%.0f s de bois)"), *GetNameSafe(GetOwner()), FuelSeconds);
	MarkChanged();
	return true;
}

void USelvaCampfireComponent::ServerExtinguish()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !bLit)
	{
		return;
	}
	// Fige la cuisson à l'instant où le bois est épuisé.
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		Slots[i].CookBase = GetCookSeconds(i);
		Slots[i].CookFrom = -1.f;
	}
	FuelSeconds = GetFuelRemaining();
	FuelRefTime = ServerNow();
	bLit = false;
	GetWorld()->GetTimerManager().ClearTimer(BurnOutTimer);
	UE_LOG(LogSelva, Log, TEXT("%s : le feu s'est éteint"), *GetNameSafe(GetOwner()));
	MarkChanged();
}

void USelvaCampfireComponent::ScheduleBurnOut()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(BurnOutTimer);
	if (bLit)
	{
		Timers.SetTimer(BurnOutTimer, this, &USelvaCampfireComponent::ServerExtinguish, FMath::Max(0.05f, GetFuelRemaining()), false);
	}
}

bool USelvaCampfireComponent::ServerAddFuel(float Seconds)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}
	const float Remaining = GetFuelRemaining();
	if (Remaining >= MaxFuel - 1.f)
	{
		return false;
	}
	// Recale la référence : la cuisson des morceaux n'en dépend pas (CookFrom reste valable).
	FuelSeconds = FMath::Min(MaxFuel, Remaining + Seconds);
	FuelRefTime = ServerNow();
	ScheduleBurnOut();
	MarkChanged();
	return true;
}

bool USelvaCampfireComponent::ServerPlaceItem(FName ItemId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Slots.Num() >= MaxSlots)
	{
		return false;
	}
	FSelvaCookingSlot Slot;
	Slot.ItemId = ItemId;
	Slot.CookBase = 0.f;
	Slot.CookFrom = bLit ? ServerNow() : -1.f;
	Slots.Add(Slot);
	MarkChanged();
	return true;
}

FName USelvaCampfireComponent::ServerTakeSlot(int32 Index, USelvaInventoryComponent* Inventory)
{
	const FName Result = ResultFor(Index);
	if (Result.IsNone() || !Inventory || Inventory->AddItem(Result, 1) != 1)
	{
		return NAME_None;
	}
	Slots.RemoveAt(Index);
	MarkChanged();
	return Result;
}

void USelvaCampfireComponent::ServerDropContents()
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const FName Result = ResultFor(i);
		if (!Result.IsNone())
		{
			const FVector Where = Owner->GetActorTransform().TransformPosition(SlotLocation(i) * 2.2f);
			ASelvaItemPickup::SpawnPickup(GetWorld(), Result, 1, Where + FVector(0.f, 0.f, 50.f), SlotAngles[i % UE_ARRAY_COUNT(SlotAngles)]);
		}
	}
	Slots.Reset();
	bLit = false;
	GetWorld()->GetTimerManager().ClearTimer(BurnOutTimer);
	MarkChanged();
}

void USelvaCampfireComponent::ServerDebugAdvance(float Seconds)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	// Simule le temps qui passe : la cuisson n'avance que sur un feu allumé.
	if (!bLit)
	{
		return;
	}
	const float Now = ServerNow();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		Slots[i].CookBase = GetCookSeconds(i) + Seconds;
		Slots[i].CookFrom = Now;
	}
	MarkChanged();
}

void USelvaCampfireComponent::ServerDebugSetFuel(float Seconds)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	// Fige d'abord la cuisson acquise, puis repart de maintenant avec le nouveau combustible.
	const float Now = ServerNow();
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		Slots[i].CookBase = GetCookSeconds(i);
		Slots[i].CookFrom = bLit ? Now : -1.f;
	}
	FuelSeconds = FMath::Max(0.f, Seconds);
	FuelRefTime = Now;
	ScheduleBurnOut();
	MarkChanged();
}

// ---------------------------------------------------------------------------------------
// Visuel (clients et hôte)
// ---------------------------------------------------------------------------------------

void USelvaCampfireComponent::OnRep_State()
{
	RefreshVisual();
}

void USelvaCampfireComponent::ClearVisual()
{
	if (Light)
	{
		Light->DestroyComponent();
		Light = nullptr;
	}
	for (TArray<TObjectPtr<UStaticMeshComponent>>* List : { &Flames, &FoodMeshes, &Smoke })
	{
		for (UStaticMeshComponent* Mesh : *List)
		{
			if (Mesh)
			{
				Mesh->DestroyComponent();
			}
		}
		List->Reset();
	}
	SmokeAge.Reset();
	bVisualActive = false;
}

void USelvaCampfireComponent::UpdateFireAudio()
{
	const bool bBurning = bLit && IsFireStructure();
	const bool bCooking = bBurning && Slots.Num() > 0;
	USceneComponent* Root = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
	if (!Root)
	{
		return;
	}
	if (bBurning && !bAudioLit && GetOwner()->HasActorBegunPlay())
	{
		SelvaSound::PlayAt(this, TEXT("Feu.Allume"), Root->GetComponentLocation());
	}
	bAudioLit = bBurning;
	if (bBurning && !FireAudio.IsValid())
	{
		FireAudio = SelvaSound::Attach(Root, TEXT("Amb.Feu"), 1.f, false);
	}
	else if (!bBurning && FireAudio.IsValid())
	{
		FireAudio->FadeOut(1.f, 0.f);
		FireAudio = nullptr;
	}
	if (bCooking && !CookAudio.IsValid())
	{
		CookAudio = SelvaSound::Attach(Root, TEXT("Cuisson"), 1.f, false);
	}
	else if (!bCooking && CookAudio.IsValid())
	{
		CookAudio->FadeOut(0.5f, 0.f);
		CookAudio = nullptr;
	}
}

void USelvaCampfireComponent::RefreshVisual()
{
	AActor* Owner = GetOwner();
	if (!Owner || Owner->GetNetMode() == NM_DedicatedServer || !(Owner->HasActorBegunPlay() || Owner->IsActorBeginningPlay()))
	{
		return;
	}
	UpdateFireAudio();
	if (!IsFireStructure())
	{
		if (bVisualActive)
		{
			ClearVisual();
		}
		SetComponentTickEnabled(false);
		return;
	}
	bVisualActive = true;
	USceneComponent* Root = Owner->GetRootComponent();

	auto MakeMesh = [Owner, Root](UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Owner);
		Comp->SetupAttachment(Root);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->RegisterComponent();
		return Comp;
	};

	// Lumière chaude, sans ombres (peu coûteuse) ; éteinte avec le feu.
	if (!Light)
	{
		Light = NewObject<UPointLightComponent>(Owner);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(FVector(0.f, 0.f, 45.f));
		Light->SetLightColor(FLinearColor(1.f, 0.55f, 0.22f));
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(60.f);
		Light->SetAttenuationRadius(1100.f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
	}
	Light->SetVisibility(bLit);

	// Flammes : cônes translucides non éclairés, qui vacillent (Tick).
	if (bLit && Flames.IsEmpty())
	{
		UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, SelvaShapes::ConePath);
		const struct { FVector Offset; FVector Scale; FLinearColor Color; float Opacity; } Defs[] = {
			{ FVector(0.f, 0.f, 26.f), FVector(0.34f, 0.34f, 0.5f), FLinearColor(1.f, 0.35f, 0.05f), 0.55f },
			{ FVector(6.f, -4.f, 22.f), FVector(0.22f, 0.22f, 0.42f), FLinearColor(1.f, 0.6f, 0.1f), 0.7f },
			{ FVector(-5.f, 5.f, 20.f), FVector(0.16f, 0.16f, 0.34f), FLinearColor(1.f, 0.85f, 0.35f), 0.8f },
		};
		for (const auto& D : Defs)
		{
			UStaticMeshComponent* Flame = MakeMesh(Cone);
			Flame->SetRelativeLocation(D.Offset);
			Flame->SetRelativeScale3D(D.Scale);
			SelvaShapes::ApplyGhost(Flame, D.Color, D.Opacity);
			Flames.Add(Flame);
		}
	}
	else if (!bLit && !Flames.IsEmpty())
	{
		for (UStaticMeshComponent* Flame : Flames)
		{
			if (Flame)
			{
				Flame->DestroyComponent();
			}
		}
		Flames.Reset();
	}

	// Un maillage par morceau sur le feu.
	while (FoodMeshes.Num() > Slots.Num())
	{
		if (UStaticMeshComponent* Mesh = FoodMeshes.Pop())
		{
			Mesh->DestroyComponent();
		}
	}
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Slots[i].ItemId);
		if (!FoodMeshes.IsValidIndex(i))
		{
			FoodMeshes.Add(MakeMesh(nullptr));
		}
		UStaticMeshComponent* Mesh = FoodMeshes[i];
		UStaticMesh* Wanted = Def ? Def->LoadMesh() : nullptr;
		if (Mesh->GetStaticMesh() != Wanted)
		{
			Mesh->SetStaticMesh(Wanted);
		}
		Mesh->SetRelativeLocation(SlotLocation(i));
		// Penché vers le centre, comme posé contre les pierres.
		Mesh->SetRelativeRotation(FRotator(-20.f, SlotAngles[i % UE_ARRAY_COUNT(SlotAngles)] + 180.f, 0.f));
		Mesh->SetRelativeScale3D(Def ? Def->WorldScale : FVector(0.15f, 0.1f, 0.05f));
	}

	UpdateVisualTick(0.f);
	SetComponentTickEnabled(bLit || Slots.Num() > 0 || Smoke.Num() > 0);
}

void USelvaCampfireComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bVisualActive)
	{
		SetComponentTickEnabled(false);
		return;
	}
	UpdateVisualTick(DeltaTime);
	// Côté client, le feu peut s'éteindre avant la réplication : rien de plus à faire, la cuisson
	// est déjà bornée par le combustible dans GetCookSeconds.
	if (!bLit && Slots.IsEmpty() && Smoke.IsEmpty())
	{
		SetComponentTickEnabled(false);
	}
}

void USelvaCampfireComponent::UpdateVisualTick(float DeltaTime)
{
	FlickerTime += DeltaTime;
	const bool bBurning = bLit && GetFuelRemaining() > 0.f;

	// Flammes et lumière qui vacillent ; plus faibles quand il reste peu de bois.
	const float FuelFactor = FMath::Clamp(GetFuelRemaining() / 60.f, 0.35f, 1.f);
	for (int32 i = 0; i < Flames.Num(); ++i)
	{
		if (UStaticMeshComponent* Flame = Flames[i])
		{
			const float Wave = 0.85f + 0.15f * FMath::Sin(FlickerTime * (9.f + 3.7f * i) + i * 1.9f) + 0.06f * FMath::Sin(FlickerTime * 23.f + i);
			const FVector Base = i == 0 ? FVector(0.34f, 0.34f, 0.5f) : (i == 1 ? FVector(0.22f, 0.22f, 0.42f) : FVector(0.16f, 0.16f, 0.34f));
			Flame->SetRelativeScale3D(FVector(Base.X * (0.95f + 0.05f * Wave), Base.Y * (0.95f + 0.05f * Wave), Base.Z * Wave * FuelFactor));
			Flame->SetVisibility(bBurning);
		}
	}
	if (Light)
	{
		Light->SetVisibility(bBurning);
		Light->SetIntensity(60.f * FuelFactor * (0.85f + 0.1f * FMath::Sin(FlickerTime * 11.f) + 0.05f * FMath::Sin(FlickerTime * 29.f)));
	}

	// Couleur de chaque morceau : cru (rouge), cuit (brun), brûlé (noir).
	bool bAnyCooking = false;
	bool bAnyBurning = false;
	for (int32 i = 0; i < FoodMeshes.Num() && i < Slots.Num(); ++i)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Slots[i].ItemId);
		const float P = GetCookProgress(i);
		const FLinearColor Color = P < 1.f ? FLinearColor::LerpUsingHSV(RawColor, CookedColor, P) : FLinearColor::LerpUsingHSV(CookedColor, BurntColor, P - 1.f);
		if (FoodMeshes[i] && (!Def || Def->WorldMesh.IsNull()))
		{
			SelvaShapes::ApplyColor(FoodMeshes[i], Color, 0.6f);
		}
		bAnyCooking |= bBurning;
		bAnyBurning |= bBurning && P >= 1.6f;
	}

	// Fumée : bouffées grises qui montent, plus noires quand ça brûle.
	if (DeltaTime > 0.f)
	{
		SmokeSpawnTimer -= DeltaTime;
		if (bAnyCooking && SmokeSpawnTimer <= 0.f && Smoke.Num() < 10)
		{
			SmokeSpawnTimer = bAnyBurning ? 0.25f : 0.5f;
			UStaticMeshComponent* Puff = NewObject<UStaticMeshComponent>(GetOwner());
			Puff->SetupAttachment(GetOwner()->GetRootComponent());
			Puff->SetMobility(EComponentMobility::Movable);
			Puff->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::SpherePath));
			Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Puff->SetCastShadow(false);
			Puff->RegisterComponent();
			const int32 From = FMath::RandRange(0, FMath::Max(0, Slots.Num() - 1));
			Puff->SetRelativeLocation(SlotLocation(From) * 0.6f + FVector(0.f, 0.f, 25.f));
			Puff->SetRelativeScale3D(FVector(0.12f));
			Puff->ComponentTags.Add(bAnyBurning ? TEXT("Dark") : TEXT("Light"));
			Smoke.Add(Puff);
			SmokeAge.Add(0.f);
		}
		for (int32 i = Smoke.Num() - 1; i >= 0; --i)
		{
			SmokeAge[i] += DeltaTime;
			const float Age = SmokeAge[i];
			UStaticMeshComponent* Puff = Smoke[i];
			if (!Puff || Age > 3.f)
			{
				if (Puff)
				{
					Puff->DestroyComponent();
				}
				Smoke.RemoveAt(i);
				SmokeAge.RemoveAt(i);
				continue;
			}
			const bool bDark = Puff->ComponentHasTag(TEXT("Dark"));
			Puff->AddRelativeLocation(FVector(FMath::Sin(Age * 2.f + i) * 6.f, 4.f, 55.f) * DeltaTime);
			Puff->SetRelativeScale3D(FVector(0.12f + Age * 0.18f));
			SelvaShapes::ApplyGhost(Puff, bDark ? FLinearColor(0.08f, 0.08f, 0.08f) : FLinearColor(0.6f, 0.6f, 0.6f),
				(bDark ? 0.45f : 0.25f) * (1.f - Age / 3.f));
		}
	}
}
