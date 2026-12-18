// Selva - inventaire du joueur (voir l'en-tête).

#include "SelvaInventoryComponent.h"
#include "SelvaCharacter.h"
#include "SelvaSkillsComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaGameState.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "TimerManager.h"
#include "SelvaPropVisuals.h"
#include "SelvaShapes.h"
#include "SelvaSurvivalComponent.h"

USelvaInventoryComponent::USelvaInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void USelvaInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(USelvaInventoryComponent, Slots, COND_OwnerOnly);
}

void USelvaInventoryComponent::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuth())
	{
		GrantStarterGear();
		GetWorld()->GetTimerManager().SetTimer(SpoilTimer, this, &USelvaInventoryComponent::CheckSpoilage, 5.f, true);
	}
}

void USelvaInventoryComponent::GrantStarterGear()
{
	TArray<const USelvaItemDefinition*> Defs;
	SelvaItems::GetAll(Defs);
	for (const USelvaItemDefinition* Def : Defs)
	{
		if (Def->bStarterGear && CountOf(Def->ItemId) == 0)
		{
			AddItem(Def->ItemId, 1);
		}
	}
}

void USelvaInventoryComponent::RestoreFromSave(const TArray<FSelvaItemStack>& Stacks)
{
	if (!HasAuth())
	{
		return;
	}
	EndInspect();
	Slots.Reset();
	for (const FSelvaItemStack& Stack : Stacks)
	{
		AddItem(Stack.ItemId, Stack.Count, Stack.SpoilAt);
	}
	GrantStarterGear();
	ClampSelection();
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
}

void USelvaInventoryComponent::CheckSpoilage()
{
	const float Now = GetWorld()->GetTimeSeconds();
	TArray<FSelvaItemStack> Spoiled;
	for (int32 i = Slots.Num() - 1; i >= 0; --i)
	{
		if (Slots[i].SpoilAt > 0.f && Now >= Slots[i].SpoilAt)
		{
			Spoiled.Add(Slots[i]);
			Slots.RemoveAt(i);
		}
	}
	if (Spoiled.Num() == 0)
	{
		return;
	}
	for (const FSelvaItemStack& Stack : Spoiled)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
		if (Def && !Def->SpoilsInto.IsNone())
		{
			AddItem(Def->SpoilsInto, Stack.Count);
		}
	}
	ClampSelection();
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
	Client_Message(TEXT("De la viande a pourri"));
}

float USelvaInventoryComponent::GetCurrentWeight() const
{
	float Total = 0.f;
	for (const FSelvaItemStack& Stack : Slots)
	{
		if (const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId))
		{
			Total += Def->Weight * Stack.Count;
		}
	}
	return Total;
}

float USelvaInventoryComponent::GetMaxWeight() const
{
	// Le grand sac à dos ne pèse rien : il agrandit la charge (même calcul client et serveur).
	// Compétence Physique : quelques kilos de plus (PlayerState répliqué : même valeur partout).
	const USelvaSkillsComponent* Skills = USelvaSkillsComponent::Get(GetOwner());
	return MaxWeight * (CountOf(SelvaItems::Ids::BigBackpack) > 0 ? BackpackFactor : 1.f) + (Skills ? Skills->GetCarryBonus() : 0.f);
}

float USelvaInventoryComponent::GetSpeedFactor() const
{
	// Progressif : rien sous OverweightStart, puis une courbe douce jusqu'à pleine charge (même calcul
	// client et serveur : l'inventaire est répliqué au propriétaire).
	const float Load = GetMaxWeight() > 0.f ? GetCurrentWeight() / GetMaxWeight() : 0.f;
	const float T = FMath::Clamp((Load - OverweightStart) / FMath::Max(1.f - OverweightStart, 0.01f), 0.f, 1.f);
	return FMath::Lerp(1.f, OverweightSpeedFactor, FMath::SmoothStep(0.f, 1.f, T));
}

void USelvaInventoryComponent::SetSelectedSlot(int32 Index)
{
	if (Slots.IsValidIndex(Index))
	{
		if (Index != SelectedSlot)
		{
			EndInspect();
		}
		SelectedSlot = Index;
	}
}

void USelvaInventoryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndInspect();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpoilTimer);
	}
	Super::EndPlay(EndPlayReason);
}

bool USelvaInventoryComponent::HasAuth() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

bool USelvaInventoryComponent::ServerRateOk()
{
	const float Now = GetWorld()->GetTimeSeconds();
	RateTokens = FMath::Min(10.f, RateTokens + (Now - RateTime) * 10.f);
	RateTime = Now;
	if (RateTokens < 1.f)
	{
		return false;
	}
	RateTokens -= 1.f;
	return true;
}

// ---------------------------------------------------------------------------------------
// Contenu
// ---------------------------------------------------------------------------------------

int32 USelvaInventoryComponent::CountOf(FName ItemId) const
{
	int32 Total = 0;
	for (const FSelvaItemStack& Stack : Slots)
	{
		if (Stack.ItemId == ItemId)
		{
			Total += Stack.Count;
		}
	}
	return Total;
}

int32 USelvaInventoryComponent::RoomFor(FName ItemId) const
{
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	if (!Def || Def->bCarriedInHands)
	{
		return 0;
	}
	const bool bHasStack = CountOf(ItemId) > 0;
	if (!bHasStack && Slots.Num() >= MaxSlots)
	{
		return 0;
	}
	if (Def->bUnique)
	{
		return bHasStack ? 0 : 1;
	}
	const int32 StackRoom = FMath::Max(0, FMath::Max(1, Def->MaxStack) - CountOf(ItemId));
	if (Def->Weight <= KINDA_SMALL_NUMBER)
	{
		return StackRoom;
	}
	const int32 WeightRoom = FMath::FloorToInt((GetMaxWeight() - GetCurrentWeight()) / Def->Weight + KINDA_SMALL_NUMBER);
	return FMath::Clamp(WeightRoom, 0, StackRoom);
}

int32 USelvaInventoryComponent::AddItem(FName ItemId, int32 Count, float SpoilAt)
{
	if (!HasAuth() || Count <= 0)
	{
		return 0;
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	const int32 Added = FMath::Min(Count, RoomFor(ItemId));
	if (!Def || Added <= 0)
	{
		return 0;
	}
	// Pourrissement : un cycle jour-nuit après l'obtention, sauf si l'objet porte déjà une échéance.
	float NewSpoilAt = 0.f;
	if (Def->bSpoils)
	{
		const ASelvaGameState* GS = GetWorld()->GetGameState<ASelvaGameState>();
		NewSpoilAt = SpoilAt > 0.f ? SpoilAt : GetWorld()->GetTimeSeconds() + (GS ? GS->DayNightCycleSeconds : 2400.f);
	}
	// Une seule pile par objet ; l'échéance retenue est la plus proche (on ne rajeunit pas la viande).
	FSelvaItemStack* Stack = Slots.FindByPredicate([ItemId](const FSelvaItemStack& S) { return S.ItemId == ItemId; });
	if (Stack)
	{
		Stack->Count += Added;
		if (NewSpoilAt > 0.f)
		{
			Stack->SpoilAt = Stack->SpoilAt > 0.f ? FMath::Min(Stack->SpoilAt, NewSpoilAt) : NewSpoilAt;
		}
	}
	else
	{
		FSelvaItemStack NewStack;
		NewStack.ItemId = ItemId;
		NewStack.Count = Added;
		NewStack.SpoilAt = NewSpoilAt;
		Slots.Add(NewStack);
	}
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
	return Added;
}

bool USelvaInventoryComponent::RemoveItem(FName ItemId, int32 Count)
{
	if (!HasAuth() || Count <= 0 || CountOf(ItemId) < Count)
	{
		return false;
	}
	// Retire d'abord des dernières piles (les plus récentes).
	for (int32 i = Slots.Num() - 1; i >= 0 && Count > 0; --i)
	{
		if (Slots[i].ItemId == ItemId)
		{
			const int32 Take = FMath::Min(Count, Slots[i].Count);
			Slots[i].Count -= Take;
			Count -= Take;
			if (Slots[i].Count <= 0)
			{
				Slots.RemoveAt(i);
			}
		}
	}
	ClampSelection();
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
	return true;
}

void USelvaInventoryComponent::DropAll()
{
	if (!HasAuth())
	{
		return;
	}
	const FVector Base = GetOwner()->GetActorLocation();
	int32 i = 0;
	for (int32 Index = Slots.Num() - 1; Index >= 0; --Index)
	{
		const FSelvaItemStack Stack = Slots[Index];
		const USelvaItemDefinition* Def = SelvaItems::Find(Stack.ItemId);
		if (Def && Def->bStarterGear)
		{
			continue;
		}
		const float Angle = i++ * 2.f * PI / FMath::Max(1, Slots.Num());
		if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(GetWorld(), Stack.ItemId, Stack.Count,
			Base + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 80.f, FMath::RadiansToDegrees(Angle)))
		{
			Pickup->SpoilAt = Stack.SpoilAt;
		}
		Slots.RemoveAt(Index);
	}
	ClampSelection();
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
}

ASelvaItemBag* USelvaInventoryComponent::DropIntoBag(const FVector& Where, const FString& OwnerName)
{
	if (!HasAuth())
	{
		return nullptr;
	}
	TArray<FSelvaItemStack> Contents;
	for (int32 Index = Slots.Num() - 1; Index >= 0; --Index)
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Slots[Index].ItemId);
		if (!(Def && (Def->bStarterGear || Def->bKeptOnDeath)))
		{
			Contents.Add(Slots[Index]);
			Slots.RemoveAt(Index);
		}
	}
	ASelvaItemBag* Bag = nullptr;
	if (Contents.Num() > 0)
	{
		Bag = ASelvaItemBag::SpawnBag(GetWorld(), MoveTemp(Contents), Where, OwnerName);
	}
	ClampSelection();
	GetOwner()->ForceNetUpdate();
	OnInventoryChanged.Broadcast();
	return Bag;
}

void USelvaInventoryComponent::OnRep_Slots()
{
	ClampSelection();
	OnInventoryChanged.Broadcast();
}

void USelvaInventoryComponent::ClampSelection()
{
	SelectedSlot = Slots.Num() > 0 ? FMath::Clamp(SelectedSlot, 0, Slots.Num() - 1) : 0;
	// L'objet examiné a quitté l'inventaire : fermer l'inspection.
	if ((IsInspecting() || IsReading()) && !GetSelectedStack())
	{
		EndInspect();
	}
}

void USelvaInventoryComponent::SelectNext()
{
	if (Slots.Num() > 0)
	{
		SelectedSlot = (SelectedSlot + 1) % Slots.Num();
	}
	EndInspect();
}

// ---------------------------------------------------------------------------------------
// Demandes du client
// ---------------------------------------------------------------------------------------

void USelvaInventoryComponent::RequestPickup(ASelvaItemPickup* Pickup)
{
	if (!IsValid(Pickup))
	{
		return;
	}
	if (!Pickup->IsBag() && RoomFor(Pickup->GetItemId()) <= 0)
	{
		const USelvaItemDefinition* Def = Pickup->GetDefinition();
		ShowMessage(Def && Def->bUnique && CountOf(Def->ItemId) > 0 ? TEXT("Déjà en ta possession") : TEXT("Trop lourd"));
		return;
	}
	Server_PickupItem(Pickup);
}

void USelvaInventoryComponent::RequestUseSelected()
{
	const FSelvaItemStack* Stack = GetSelectedStack();
	const USelvaItemDefinition* Def = Stack ? SelvaItems::Find(Stack->ItemId) : nullptr;
	if (!Def)
	{
		return;
	}
	if (Def->bInspectable)
	{
		ToggleInspect();
		return;
	}
	if (!Def->ReadImage.IsNull())
	{
		ToggleRead();
		return;
	}
	Server_UseItem(Stack->ItemId);
}

void USelvaInventoryComponent::RequestDropSelected()
{
	if (const FSelvaItemStack* Stack = GetSelectedStack())
	{
		const USelvaItemDefinition* Def = SelvaItems::Find(Stack->ItemId);
		if (Def && Def->bStarterGear)
		{
			ShowMessage(TEXT("Équipement de départ : il reste avec toi"));
			return;
		}
		EndInspect();
		Server_DropItem(Stack->ItemId, 1);
	}
}

// ---------------------------------------------------------------------------------------
// RPC serveur
// ---------------------------------------------------------------------------------------

void USelvaInventoryComponent::Server_PickupItem_Implementation(ASelvaItemPickup* Pickup)
{
	if (!ServerRateOk() || !IsValid(Pickup) || Pickup->IsEmpty())
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const USelvaSurvivalComponent* Survival = GetOwner()->FindComponentByClass<USelvaSurvivalComponent>();
	if (!Pawn || !Pawn->GetController() || (Survival && Survival->IsDead()))
	{
		return;
	}
	if (FVector::Dist(Pawn->GetActorLocation(), Pickup->GetActorLocation()) > PickupRange)
	{
		Client_Message(TEXT("Hors de portée"));
		return;
	}
	// Cueillette de la carte (pas un objet lâché) : la compétence Chance peut en donner un de plus, une fois.
	const FName ForagedId = Pickup->Tags.Contains(TEXT("SelvaForage")) && !Pickup->Tags.Contains(TEXT("SelvaLuckRolled")) ? Pickup->GetItemId() : NAME_None;
	// Le reste demeure au sol (objet partiel ou sac non vidé).
	if (Pickup->TransferTo(this) <= 0)
	{
		Client_Message(TEXT("Trop lourd"));
		return;
	}
	if (ASelvaCharacter* Me = Cast<ASelvaCharacter>(GetOwner()))
	{
		Me->PlayBodyGesture(ESelvaBodyGesture::Gather); // ramasser, cueillir (vu par les autres)
	}
	if (!ForagedId.IsNone())
	{
		if (IsValid(Pickup))
		{
			Pickup->Tags.Add(TEXT("SelvaLuckRolled"));
		}
		if (USelvaSkillsComponent::RollLuckFor(Pawn) && AddItem(ForagedId, 1) > 0)
		{
			Client_Message(TEXT("Chance : un de plus"));
		}
	}
}

void USelvaInventoryComponent::Server_UseItem_Implementation(FName ItemId)
{
	if (!ServerRateOk() || CountOf(ItemId) <= 0)
	{
		return;
	}
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	USelvaSurvivalComponent* Survival = GetOwner()->FindComponentByClass<USelvaSurvivalComponent>();
	if (!Def || (Survival && Survival->IsDead()))
	{
		return;
	}
	const bool bSurvivalEffect = Def->FoodValue > 0.f || Def->WaterValue > 0.f || Def->HealValue > 0.f;
	if (bSurvivalEffect)
	{
		if (!Survival)
		{
			return;
		}
		// Refuse de gaspiller : rien à combler.
		const bool bUseful = (Def->FoodValue > 0.f && Survival->GetHungerPct() < 0.99f)
			|| (Def->WaterValue > 0.f && Survival->GetThirstPct() < 0.99f)
			|| (Def->HealValue > 0.f && Survival->GetHealthPct() < 0.99f);
		if (!bUseful)
		{
			Client_Message(TEXT("Inutile pour l'instant"));
			return;
		}
		if (Def->FoodValue > 0.f) Survival->Eat(Def->FoodValue);
		if (Def->WaterValue > 0.f) Survival->Drink(Def->WaterValue);
		if (Def->HealValue > 0.f) Survival->Heal(Def->HealValue);
	}
	else
	{
		OnItemUsed.Broadcast(Def, GetOwner());
	}
	if (Def->bConsumedOnUse)
	{
		RemoveItem(ItemId, 1);
		// Contenant rendu après usage (gourde pleine -> gourde vide).
		if (!Def->UseLeaves.IsNone())
		{
			AddItem(Def->UseLeaves, 1);
		}
	}
}

void USelvaInventoryComponent::Server_DropItem_Implementation(FName ItemId, int32 Count)
{
	if (!ServerRateOk() || Count <= 0)
	{
		return;
	}
	Count = FMath::Min(Count, CountOf(ItemId));
	const USelvaItemDefinition* Def = SelvaItems::Find(ItemId);
	const FSelvaItemStack* Stack = Slots.FindByPredicate([ItemId](const FSelvaItemStack& S) { return S.ItemId == ItemId; });
	const float SpoilAt = Stack ? Stack->SpoilAt : 0.f;
	if (Count <= 0 || !Def || Def->bStarterGear || !RemoveItem(ItemId, Count))
	{
		return;
	}
	const AActor* Owner = GetOwner();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	if (ASelvaItemPickup* Pickup = ASelvaItemPickup::SpawnPickup(GetWorld(), ItemId, Count, Owner->GetActorLocation() + Forward * 90.f, Owner->GetActorRotation().Yaw))
	{
		Pickup->SpoilAt = SpoilAt;
	}
}

void USelvaInventoryComponent::Client_Message_Implementation(const FString& Text)
{
	ShowMessage(Text);
}

void USelvaInventoryComponent::ShowMessage(const FString& Text)
{
	Message = Text;
	MessageTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
}

FString USelvaInventoryComponent::GetMessage() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() - MessageTime < 2.5f ? Message : FString();
}

// ---------------------------------------------------------------------------------------
// Inspection (joueur local)
// ---------------------------------------------------------------------------------------

void USelvaInventoryComponent::ToggleInspect()
{
	if (IsInspecting())
	{
		EndInspect();
		return;
	}
	const FSelvaItemStack* Stack = GetSelectedStack();
	const USelvaItemDefinition* Def = Stack ? SelvaItems::Find(Stack->ItemId) : nullptr;
	AActor* Owner = GetOwner();
	UCameraComponent* Camera = Owner ? Owner->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Def || !Def->bInspectable || !Camera)
	{
		ShowMessage(TEXT("Rien à examiner"));
		return;
	}
	// Maillage visible seulement par ce joueur, devant la caméra, agrandi pour bien le voir.
	InspectMesh = NewObject<UStaticMeshComponent>(Owner);
	InspectMesh->SetStaticMesh(Def->LoadMesh());
	InspectMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InspectMesh->SetCastShadow(false);
	InspectMesh->SetOnlyOwnerSee(true);
	InspectMesh->SetupAttachment(Camera);
	InspectMesh->RegisterComponent();
	const float Size = FMath::Max(0.01f, Def->WorldScale.GetMax());
	InspectMesh->SetRelativeScale3D(Def->WorldScale * (0.15f / Size)); // ~15 cm de large
	InspectMesh->SetRelativeLocation(FVector(30.f, 0.f, 0.f));
	InspectMesh->SetRelativeRotation(FRotator(0.f, 0.f, 90.f)); // face vers le joueur
	if (Def->WorldMesh.IsNull())
	{
		SelvaShapes::ApplyColor(InspectMesh, Def->WorldColor, 0.3f);
	}
	else
	{
		SelvaPropVisuals::ApplyTint(InspectMesh, Def->ItemId);
	}
}

void USelvaInventoryComponent::AddInspectRotation(const FVector2D& Delta)
{
	if (InspectMesh)
	{
		// Rotation autour des axes de la caméra (pas de blocage de cardan).
		const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(Delta.X * 2.f));
		const FQuat Pitch(FVector::RightVector, FMath::DegreesToRadians(Delta.Y * 2.f));
		InspectMesh->SetRelativeRotation(Yaw * Pitch * InspectMesh->GetRelativeRotation().Quaternion());
	}
}

void USelvaInventoryComponent::DebugPickup(ASelvaItemPickup* Pickup)
{
	Server_PickupItem_Implementation(Pickup);
}

void USelvaInventoryComponent::ToggleRead()
{
	if (IsReading())
	{
		CloseRead();
		return;
	}
	const FSelvaItemStack* Stack = GetSelectedStack();
	const USelvaItemDefinition* Def = Stack ? SelvaItems::Find(Stack->ItemId) : nullptr;
	if (!Def || Def->ReadImage.IsNull())
	{
		return;
	}
	EndInspect();
	ReadTexture = Def->ReadImage.LoadSynchronous();
	if (!ReadTexture)
	{
		ShowMessage(TEXT("Illisible (image absente)"));
	}
	UE_LOG(LogSelva, Log, TEXT("[Objets] %s lit « %s » : %s"), *GetNameSafe(GetOwner()), *Def->DisplayName.ToString(), *GetNameSafe(ReadTexture));
}

void USelvaInventoryComponent::EndInspect()
{
	ReadTexture = nullptr;
	if (InspectMesh)
	{
		InspectMesh->DestroyComponent();
		InspectMesh = nullptr;
	}
}
