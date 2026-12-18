// Selva - fabrication et usage des objets fabriqués (voir l'en-tête).

#include "SelvaCraftingComponent.h"
#include "SelvaAudio.h"
#include "SelvaSkillsComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaBuildSite.h"
#include "SelvaCampfireComponent.h"
#include "SelvaCraftRecipe.h"
#include "SelvaHUD.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaLog.h"
#include "SelvaPlayerState.h"
#include "SelvaResources.h"
#include "SelvaShapes.h"
#include "SelvaStructureRecipe.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTerrain.h"

USelvaCraftingComponent::USelvaCraftingComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // menu ouvert ou torche allumée seulement

	static ConstructorHelpers::FObjectFinder<USoundBase> Craft(TEXT("/Engine/VREditor/Sounds/UI/Foliage_Placed.Foliage_Placed"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Denied(TEXT("/Engine/VREditor/Sounds/UI/Click_on_Button.Click_on_Button"));
	CraftSound = Craft.Object;
	DeniedSound = Denied.Object;
}

void USelvaCraftingComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USelvaCraftingComponent, TorchEndTime);
}

void USelvaCraftingComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		if (USelvaInventoryComponent* Inventory = GetInventory())
		{
			Inventory->OnItemUsed.AddDynamic(this, &USelvaCraftingComponent::HandleItemUsed);
		}
	}
#if !UE_BUILD_SHIPPING
	// Test à deux processus : -SelvaClientCmds="after 4 usefire RawMeat;after 6 clientfire" lance ces
	// commandes « Selva » chez l'invité une fois son pion possédé (les -ExecCmds partent avant la connexion).
	FString ClientCmds;
	if (!GetOwner()->HasAuthority() && FParse::Value(FCommandLine::Get(), TEXT("SelvaClientCmds="), ClientCmds, false))
	{
		FTimerHandle Handle;
		GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, ClientCmds]()
		{
			const APawn* Pawn = Cast<APawn>(GetOwner());
			APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
			if (!PC || !PC->IsLocalController())
			{
				return;
			}
			TArray<FString> Commands;
			ClientCmds.TrimQuotes().ParseIntoArray(Commands, TEXT(";"));
			for (const FString& Command : Commands)
			{
				PC->ConsoleCommand(TEXT("Selva ") + Command.TrimStartAndEnd());
			}
		}), 2.f, false);
	}
#endif
}

void USelvaCraftingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bMenuOpen)
	{
		CloseMenu();
	}
	for (USceneComponent* Comp : { static_cast<USceneComponent*>(TorchLight), static_cast<USceneComponent*>(TorchFlame) })
	{
		if (Comp)
		{
			Comp->DestroyComponent();
		}
	}
	TorchLight = nullptr;
	TorchFlame = nullptr;
	Super::EndPlay(EndPlayReason);
}

USelvaInventoryComponent* USelvaCraftingComponent::GetInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USelvaInventoryComponent>() : nullptr;
}

bool USelvaCraftingComponent::IsOwnerAlive() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const USelvaSurvivalComponent* Survival = GetOwner() ? GetOwner()->FindComponentByClass<USelvaSurvivalComponent>() : nullptr;
	return Pawn && Pawn->GetController() && !(Survival && Survival->IsDead());
}

float USelvaCraftingComponent::ServerNow() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.f);
}

bool USelvaCraftingComponent::ServerRateOk()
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

void USelvaCraftingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bMenuOpen)
	{
		if (!IsOwnerAlive())
		{
			CloseMenu(); // mort pendant la fabrication
		}
		else
		{
			UpdateMenuHover();
		}
	}
	// Torche : vacille, puis s'éteint d'elle-même à l'heure serveur (aucun envoi réseau).
	if (TorchLight)
	{
		if (!IsTorchLit())
		{
			RefreshTorchVisual();
		}
		else
		{
			const float T = GetWorld()->GetTimeSeconds();
			TorchLight->SetIntensity(25.f * (0.85f + 0.1f * FMath::Sin(T * 13.f) + 0.05f * FMath::Sin(T * 31.f)));
			if (TorchFlame)
			{
				TorchFlame->SetRelativeScale3D(FVector(0.07f, 0.07f, 0.16f * (0.85f + 0.15f * FMath::Sin(T * 17.f))));
			}
		}
	}
	if (!bMenuOpen && !TorchLight)
	{
		SetComponentTickEnabled(false);
	}
}

// ---------------------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------------------

void USelvaCraftingComponent::ShowMessage(const FString& Text, bool bPositive)
{
	if (Text.IsEmpty())
	{
		return;
	}
	Message = Text;
	bMessagePositive = bPositive;
	MessageTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
}

FString USelvaCraftingComponent::GetMessage() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() - MessageTime < 2.5f ? Message : FString();
}

void USelvaCraftingComponent::Client_Message_Implementation(const FString& Text, bool bPositive, bool bCrafted)
{
	ShowMessage(Text, bPositive);
	UE_LOG(LogSelva, Verbose, TEXT("%s : %s"), *GetNameSafe(GetOwner()), *Text);
	if (bCrafted)
	{
		LastCraftTime = GetWorld()->GetTimeSeconds();
	}
	SelvaSound::Play2D(this, bCrafted ? FName(TEXT("Craft.Fabrique")) : (bPositive ? FName(TEXT("UI.Clic")) : FName(TEXT("UI.Refus"))));
}

// ---------------------------------------------------------------------------------------
// Menu (joueur local)
// ---------------------------------------------------------------------------------------

void USelvaCraftingComponent::GetMenuRecipes(TArray<const USelvaCraftRecipe*>& Out) const
{
	SelvaCrafting::GetAll(Out);
}

const USelvaCraftRecipe* USelvaCraftingComponent::GetSelectedRecipe() const
{
	TArray<const USelvaCraftRecipe*> Recipes;
	GetMenuRecipes(Recipes);
	return Recipes.IsValidIndex(SelectedIndex) ? Recipes[SelectedIndex] : nullptr;
}

void USelvaCraftingComponent::ToggleMenu()
{
	if (bMenuOpen)
	{
		CloseMenu();
	}
	else
	{
		OpenMenu();
	}
}

void USelvaCraftingComponent::OpenMenu()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !PC->IsLocalController() || !IsOwnerAlive())
	{
		return;
	}
	bMenuOpen = true;
	TArray<const USelvaCraftRecipe*> Recipes;
	GetMenuRecipes(Recipes);
	SelectedIndex = Recipes.Num() > 0 ? FMath::Clamp(SelectedIndex, 0, Recipes.Num() - 1) : 0;
	PC->SetShowMouseCursor(true);
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	PC->SetInputMode(Mode);
	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	PC->SetMouseLocation(SizeX / 2, SizeY / 2);
	LastMouse = FVector2D(-1.f, -1.f);
	SetComponentTickEnabled(true);
}

void USelvaCraftingComponent::CloseMenu()
{
	bMenuOpen = false;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr; PC && PC->IsLocalController())
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
	}
}

void USelvaCraftingComponent::MenuMove(int32 Delta)
{
	TArray<const USelvaCraftRecipe*> Recipes;
	GetMenuRecipes(Recipes);
	if (Recipes.Num() > 0)
	{
		SelectedIndex = ((SelectedIndex + Delta) % Recipes.Num() + Recipes.Num()) % Recipes.Num();
	}
}

void USelvaCraftingComponent::UpdateMenuHover()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	const ASelvaHUD* HUD = PC ? PC->GetHUD<ASelvaHUD>() : nullptr;
	float MouseX = 0.f, MouseY = 0.f;
	if (!HUD || !PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}
	// Seulement quand la souris bouge : la molette reste maîtresse sinon.
	const FVector2D Mouse(MouseX, MouseY);
	if (Mouse.Equals(LastMouse, 0.5f))
	{
		return;
	}
	LastMouse = Mouse;
	int32 Row = INDEX_NONE;
	bool bButton = false;
	HUD->HitTestCraft(Mouse, Row, bButton);
	if (Row != INDEX_NONE)
	{
		SelectedIndex = Row;
	}
}

void USelvaCraftingComponent::MenuClick()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	const ASelvaHUD* HUD = PC ? PC->GetHUD<ASelvaHUD>() : nullptr;
	float MouseX = 0.f, MouseY = 0.f;
	if (!HUD || !PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}
	int32 Row = INDEX_NONE;
	bool bButton = false;
	HUD->HitTestCraft(FVector2D(MouseX, MouseY), Row, bButton);
	if (Row != INDEX_NONE)
	{
		SelectedIndex = Row;
	}
	else if (bButton)
	{
		CraftSelected();
	}
}

void USelvaCraftingComponent::CraftSelected()
{
	const USelvaCraftRecipe* Recipe = GetSelectedRecipe();
	if (!Recipe)
	{
		return;
	}
	// Refus prévisible affiché tout de suite ; le serveur revérifie de toute façon.
	switch (SelvaCrafting::Check(Recipe, GetInventory()))
	{
	case ESelvaCraftCheck::MissingIngredients:
		Client_Message_Implementation(TEXT("Il manque des ingrédients"), false, false);
		return;
	case ESelvaCraftCheck::TooHeavy:
		Client_Message_Implementation(TEXT("Trop lourd : allège ton sac"), false, false);
		return;
	case ESelvaCraftCheck::Invalid:
		return;
	default:
		break;
	}
	Server_Craft(Recipe->RecipeId);
}

// ---------------------------------------------------------------------------------------
// Fabrication (serveur)
// ---------------------------------------------------------------------------------------

void USelvaCraftingComponent::Server_Craft_Implementation(FName RecipeId)
{
	if (!ServerRateOk())
	{
		return;
	}
	const USelvaCraftRecipe* Recipe = SelvaCrafting::Find(RecipeId);
	const FString Error = ServerCraft(Recipe);
	if (!Error.IsEmpty())
	{
		Client_Message(Error, false, false);
		return;
	}
	Client_Message(FString::Printf(TEXT("Fabriqué : %s"), *Recipe->GetName()), true, true);
}

FString USelvaCraftingComponent::ServerCraft(const USelvaCraftRecipe* Recipe)
{
	USelvaInventoryComponent* Inventory = GetInventory();
	if (!Recipe || !Inventory || !IsOwnerAlive())
	{
		return TEXT("Fabrication impossible");
	}
	switch (SelvaCrafting::Check(Recipe, Inventory))
	{
	case ESelvaCraftCheck::Ok: break;
	case ESelvaCraftCheck::MissingIngredients: return TEXT("Il manque des ingrédients");
	case ESelvaCraftCheck::TooHeavy: return TEXT("Trop lourd : allège ton sac");
	default: return TEXT("Fabrication impossible");
	}
	// Retire les ingrédients ; si le résultat ne rentre pas (nombre de piles), tout est rendu.
	TArray<FSelvaItemAmount> Taken;
	for (const FSelvaItemAmount& Ingredient : Recipe->Ingredients)
	{
		if (!Inventory->RemoveItem(Ingredient.ItemId, Ingredient.Count))
		{
			for (const FSelvaItemAmount& Back : Taken)
			{
				Inventory->AddItem(Back.ItemId, Back.Count);
			}
			return TEXT("Il manque des ingrédients");
		}
		Taken.Add(Ingredient);
	}
	if (Recipe->LogCost > 0 || Recipe->PlacedActorClass)
	{
		return ServerCraftWithLogs(Recipe, Taken);
	}
	const int32 Added = Inventory->AddItem(Recipe->ResultId, Recipe->ResultCount);
	if (Added < Recipe->ResultCount)
	{
		if (Added > 0)
		{
			Inventory->RemoveItem(Recipe->ResultId, Added);
		}
		for (const FSelvaItemAmount& Back : Taken)
		{
			Inventory->AddItem(Back.ItemId, Back.Count);
		}
		return TEXT("Plus de place dans le sac");
	}
	UE_LOG(LogSelva, Log, TEXT("%s fabrique %s"), *GetNameSafe(GetOwner()), *Recipe->RecipeId.ToString());
	USelvaSkillsComponent::GrantXp(GetOwner(), 4, TEXT("fabrication"));
	return FString();
}

FString USelvaCraftingComponent::ServerCraftWithLogs(const USelvaCraftRecipe* Recipe, const TArray<FSelvaItemAmount>& Taken)
{
	USelvaInventoryComponent* Inventory = GetInventory();
	APawn* Pawn = Cast<APawn>(GetOwner());
	ISelvaResourceHolder* Holder = Pawn ? Cast<ISelvaResourceHolder>(Pawn->GetPlayerState()) : nullptr;
	auto GiveBack = [Inventory, &Taken]()
	{
		for (const FSelvaItemAmount& Back : Taken)
		{
			Inventory->AddItem(Back.ItemId, Back.Count);
		}
	};
	// Bûches : d'abord celles portées à bras, puis celles posées aux pieds du joueur.
	TArray<ASelvaLog*> Ground;
	SelvaCrafting::CountNearbyLogs(Pawn, &Ground);
	const int32 Carried = Holder ? Holder->GetResourceCount(ESelvaResource::Log) : 0;
	if (Carried + Ground.Num() < Recipe->LogCost)
	{
		GiveBack();
		return FString::Printf(TEXT("Il faut %d bûches (portées ou posées à tes pieds)"), Recipe->LogCost);
	}
	const int32 FromHands = FMath::Min(Carried, Recipe->LogCost);
	if (FromHands > 0 && !(Holder && Holder->TryConsumeResource(ESelvaResource::Log, FromHands)))
	{
		GiveBack();
		return TEXT("Fabrication impossible");
	}
	int32 FromGround = Recipe->LogCost - FromHands;
	for (ASelvaLog* Log : Ground)
	{
		if (FromGround <= 0)
		{
			break;
		}
		FromGround -= Log->TryConsume() ? 1 : 0;
	}
	if (Recipe->PlacedActorClass)
	{
		// Posé au sol, 2 m devant le joueur, dans l'axe de son regard.
		const FRotator Yaw(0.f, Pawn->GetActorRotation().Yaw, 0.f);
		FVector Spot = Pawn->GetActorLocation() + Yaw.Vector() * 200.f;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCraftPlace), false, Pawn);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Spot + FVector(0.f, 0.f, 200.f), Spot - FVector(0.f, 0.f, 600.f), ECC_WorldStatic, Params))
		{
			Spot = Hit.ImpactPoint;
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Placed = GetWorld()->SpawnActor<AActor>(Recipe->PlacedActorClass, Spot, Yaw, SpawnParams);
		UE_LOG(LogSelva, Log, TEXT("%s fabrique %s : %s posé en %s"), *GetNameSafe(Pawn), *Recipe->RecipeId.ToString(), *GetNameSafe(Placed), *Spot.ToCompactString());
		return Placed ? FString() : TEXT("Fabrication impossible");
	}
	const int32 Added = Inventory->AddItem(Recipe->ResultId, Recipe->ResultCount);
	UE_LOG(LogSelva, Log, TEXT("%s fabrique %s (%d bûches)"), *GetNameSafe(Pawn), *Recipe->RecipeId.ToString(), Recipe->LogCost);
	return Added > 0 ? FString() : TEXT("Plus de place dans le sac");
}

// ---------------------------------------------------------------------------------------
// Feu de camp
// ---------------------------------------------------------------------------------------

void USelvaCraftingComponent::RequestUseFire(ASelvaBuildSite* Site)
{
	if (!IsValid(Site))
	{
		return;
	}
	// La sélection de l'inventaire est locale : on l'envoie avec la demande.
	const USelvaInventoryComponent* Inventory = GetInventory();
	const FSelvaItemStack* Selected = Inventory ? Inventory->GetSelectedStack() : nullptr;
	Server_UseFire(Site, Selected ? Selected->ItemId : NAME_None);
}

void USelvaCraftingComponent::Server_UseFire_Implementation(ASelvaBuildSite* Site, FName SelectedItem)
{
	if (!ServerRateOk() || !IsOwnerAlive())
	{
		return;
	}
	USelvaCampfireComponent* Fire = IsValid(Site) && !Site->IsRemoved() ? Site->GetCampfire() : nullptr;
	if (!Fire || !Fire->IsFireStructure())
	{
		Client_Message(TEXT("Action impossible"), false, false);
		return;
	}
	if (FVector::Dist2D(GetOwner()->GetActorLocation(), Site->GetActorLocation()) > FireRange)
	{
		Client_Message(TEXT("Hors de portée"), false, false);
		return;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	ISelvaResourceHolder* Holder = Pawn ? Cast<ISelvaResourceHolder>(Pawn->GetPlayerState()) : nullptr;
	bool bPositive = false;
	const FString Text = Fire->ServerInteract(GetInventory(), Holder, SelectedItem, bPositive);
	if (!Text.IsEmpty())
	{
		Client_Message(Text, bPositive, false);
	}
}

// ---------------------------------------------------------------------------------------
// Objets à activer : torche, gourde (serveur)
// ---------------------------------------------------------------------------------------

bool USelvaCraftingComponent::IsNearWater(const UWorld* World, const FVector& FeetLocation)
{
	if (!World)
	{
		return false;
	}
	// Rivière et bassin du terrain : un sol sous le niveau de l'eau tout près, et les pieds pas plus haut que la berge.
	for (TActorIterator<ASelvaTerrain> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const ASelvaTerrain* Terrain = *It;
		if (!Terrain->HasWater())
		{
			continue;
		}
		const FVector Local = Terrain->GetActorTransform().InverseTransformPosition(FeetLocation);
		if (Local.Z > Terrain->GetWaterLevel() + 80.f)
		{
			continue;
		}
		static const FVector2D Offsets[] = { { 0.f, 0.f }, { 120.f, 0.f }, { -120.f, 0.f }, { 0.f, 120.f }, { 0.f, -120.f } };
		for (const FVector2D& Offset : Offsets)
		{
			if (Terrain->GetMeshHeightAt(Local.X + Offset.X, Local.Y + Offset.Y) < Terrain->GetWaterLevel() - 5.f)
			{
				return true;
			}
		}
	}
	// Eau posée dans la carte (lac, flaque...) : acteur tagué « Eau » ou « Water ».
	for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (It->ActorHasTag(TEXT("Eau")) || It->ActorHasTag(TEXT("Water")))
		{
			FVector Origin, Extent;
			It->GetActorBounds(false, Origin, Extent);
			if (FBox(Origin - Extent, Origin + Extent).ExpandBy(150.f).IsInside(FeetLocation))
			{
				return true;
			}
		}
	}
	return false;
}

void USelvaCraftingComponent::HandleItemUsed(const USelvaItemDefinition* Item, AActor* User)
{
	USelvaInventoryComponent* Inventory = GetInventory();
	if (!Item || !Inventory || User != GetOwner())
	{
		return;
	}
	if (Item->ItemId == SelvaItems::Ids::Torch)
	{
		if (IsTorchLit())
		{
			Client_Message(TEXT("Ta torche brûle déjà"), false, false);
			return;
		}
		if (Inventory->CountOf(SelvaItems::Ids::Lighter) <= 0)
		{
			Client_Message(TEXT("Il faut un briquet"), false, false);
			return;
		}
		if (Inventory->RemoveItem(SelvaItems::Ids::Torch, 1))
		{
			TorchEndTime = ServerNow() + TorchDuration;
			GetOwner()->ForceNetUpdate();
			RefreshTorchVisual();
			Client_Message(TEXT("Torche allumée"), true, false);
		}
	}
	else if (Item->ItemId == SelvaItems::Ids::Canteen)
	{
		const APawn* Pawn = Cast<APawn>(GetOwner());
		const FVector Feet = Pawn->GetActorLocation() - FVector(0.f, 0.f, Pawn->GetDefaultHalfHeight());
		if (!IsNearWater(GetWorld(), Feet))
		{
			Client_Message(TEXT("Va au bord de l'eau pour remplir la gourde"), false, false);
			return;
		}
		if (Inventory->RemoveItem(SelvaItems::Ids::Canteen, 1))
		{
			if (Inventory->AddItem(SelvaItems::Ids::CanteenFull, 1) == 1)
			{
				Client_Message(TEXT("Gourde remplie"), true, false);
			}
			else
			{
				Inventory->AddItem(SelvaItems::Ids::Canteen, 1);
				Client_Message(TEXT("Trop lourd"), false, false);
			}
		}
	}
}

bool USelvaCraftingComponent::IsTorchLit() const
{
	return TorchEndTime > 0.f && ServerNow() < TorchEndTime;
}

float USelvaCraftingComponent::GetTorchRemaining() const
{
	return IsTorchLit() ? TorchEndTime - ServerNow() : 0.f;
}

bool USelvaCraftingComponent::ServerExtinguishTorch()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsTorchLit())
	{
		return false;
	}
	TorchEndTime = 0.f;
	GetOwner()->ForceNetUpdate();
	RefreshTorchVisual();
	return true;
}

void USelvaCraftingComponent::OnRep_Torch()
{
	RefreshTorchVisual();
}

void USelvaCraftingComponent::RefreshTorchVisual()
{
	AActor* Owner = GetOwner();
	if (!Owner || Owner->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const bool bWant = IsTorchLit();
	if (bWant && !TorchLight)
	{
		// Tenue dans la main gauche : devant la caméra pour son porteur, à hauteur d'épaule pour les autres.
		const APawn* Pawn = Cast<APawn>(Owner);
		USceneComponent* Parent = Owner->GetRootComponent();
		FVector Offset(45.f, -35.f, 55.f);
		if (Pawn && Pawn->IsLocallyControlled())
		{
			if (UCameraComponent* Camera = Owner->FindComponentByClass<UCameraComponent>())
			{
				Parent = Camera;
				Offset = FVector(55.f, -32.f, -18.f);
			}
		}
		TorchLight = NewObject<UPointLightComponent>(Owner);
		TorchLight->SetupAttachment(Parent);
		TorchLight->SetRelativeLocation(Offset + FVector(0.f, 0.f, 12.f));
		TorchLight->SetLightColor(FLinearColor(1.f, 0.6f, 0.25f));
		TorchLight->SetIntensityUnits(ELightUnits::Candelas);
		TorchLight->SetIntensity(25.f);
		TorchLight->SetAttenuationRadius(1400.f);
		TorchLight->SetCastShadows(false);
		TorchLight->RegisterComponent();

		TorchFlame = NewObject<UStaticMeshComponent>(Owner);
		TorchFlame->SetupAttachment(Parent);
		TorchFlame->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::ConePath));
		TorchFlame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		TorchFlame->SetCastShadow(false);
		TorchFlame->SetRelativeLocation(Offset);
		TorchFlame->SetRelativeScale3D(FVector(0.07f, 0.07f, 0.16f));
		TorchFlame->RegisterComponent();
		SelvaShapes::ApplyGhost(TorchFlame, FLinearColor(1.f, 0.55f, 0.1f), 0.75f);
		SetComponentTickEnabled(true);
	}
	else if (!bWant && TorchLight)
	{
		TorchLight->DestroyComponent();
		TorchLight = nullptr;
		if (TorchFlame)
		{
			TorchFlame->DestroyComponent();
			TorchFlame = nullptr;
		}
	}
}

// ---------------------------------------------------------------------------------------
// Commandes de test
// ---------------------------------------------------------------------------------------

bool USelvaCraftingComponent::LocalDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.IsEmpty())
	{
		return false;
	}
	if (Parts[0] == TEXT("usefire"))
	{
		// « usefire [Objet] » : la vraie demande réseau (comme E), sur le feu le plus proche.
		ASelvaBuildSite* Best = nullptr;
		for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
		{
			if (It->GetCampfire() && It->GetCampfire()->IsFireStructure()
				&& (!Best || FVector::Dist(It->GetActorLocation(), GetOwner()->GetActorLocation()) < FVector::Dist(Best->GetActorLocation(), GetOwner()->GetActorLocation())))
			{
				Best = *It;
			}
		}
		if (Best)
		{
			Server_UseFire(Best, Parts.Num() >= 2 ? FName(*Parts[1]) : NAME_None);
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] usefire -> %s"), *GetNameSafe(Best));
		return true;
	}
	if (Parts[0] != TEXT("clientfire"))
	{
		return false;
	}
	for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
	{
		const USelvaCampfireComponent* Fire = It->GetCampfire();
		if (Fire && Fire->IsFireStructure())
		{
			FString Text = FString::Printf(TEXT("[Test] (%s) %s : %s, bois %.0f s"), GetOwner()->HasAuthority() ? TEXT("serveur") : TEXT("client"),
				*It->GetName(), Fire->IsLit() ? TEXT("allumé") : TEXT("éteint"), Fire->GetFuelRemaining());
			for (int32 i = 0; i < Fire->GetSlots().Num(); ++i)
			{
				Text += FString::Printf(TEXT(", %s %.1f s (%d)"), *Fire->GetSlots()[i].ItemId.ToString(), Fire->GetCookSeconds(i), static_cast<int32>(Fire->GetCookState(i)));
			}
			UE_LOG(LogSelva, Log, TEXT("%s"), *Text);
		}
	}
	return true;
#endif
}

// ---------------------------------------------------------------------------------------
// Commandes de test (serveur)
// ---------------------------------------------------------------------------------------

bool USelvaCraftingComponent::ServerDebugCommand(const TArray<FString>& Parts)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (Parts.IsEmpty())
	{
		return false;
	}
	UWorld* World = GetWorld();
	APawn* Pawn = Cast<APawn>(GetOwner());
	USelvaInventoryComponent* Inventory = GetInventory();
	ASelvaPlayerState* PS = Pawn ? Pawn->GetPlayerState<ASelvaPlayerState>() : nullptr;
	if (!World || !Pawn || !Inventory)
	{
		return false;
	}
	using namespace SelvaItems;
	const FString& Cmd = Parts[0];

	auto NearestFire = [World, Pawn]() -> ASelvaBuildSite*
	{
		ASelvaBuildSite* Best = nullptr;
		float BestDist = MAX_flt;
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (!It->IsRemoved() && It->GetCampfire() && It->GetCampfire()->IsFireStructure())
			{
				const float Dist = FVector::Dist(It->GetActorLocation(), Pawn->GetActorLocation());
				if (Dist < BestDist)
				{
					BestDist = Dist;
					Best = *It;
				}
			}
		}
		return Best;
	};
	auto SpawnFire = [World, Pawn]() -> ASelvaBuildSite*
	{
		USelvaStructureRecipe* Recipe = SelvaBuild::Find(TEXT("FeuDeCamp"));
		if (!Recipe)
		{
			return nullptr;
		}
		FVector Point = Pawn->GetActorLocation() + FRotator(0.f, Pawn->GetActorRotation().Yaw, 0.f).Vector() * 180.f;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaFireTest), false, Pawn);
		if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 300.f), Point - FVector(0.f, 0.f, 600.f), ECC_WorldStatic, Params))
		{
			Point = Hit.ImpactPoint;
		}
		ASelvaBuildSite* Site = ASelvaBuildSite::SpawnSite(World, Recipe, Point, Pawn->GetActorRotation().Yaw, Pawn);
		if (Site)
		{
			Site->Tags.Add(TEXT("SelvaDebug"));
			Site->DebugDeposit(-1);
		}
		return Site;
	};
	auto GiveKit = [Inventory]()
	{
		const struct { FName Id; int32 Count; } Kit[] = { { Ids::Stick, 10 }, { Ids::Stone, 5 }, { Ids::Vine, 8 }, { Ids::Bone, 5 },
			{ Ids::Cloth, 4 }, { Ids::Coconut, 2 }, { Ids::RawMeat, 4 } };
		for (const auto& Entry : Kit)
		{
			Inventory->AddItem(Entry.Id, Entry.Count);
		}
	};

	if (Cmd == TEXT("craftkit"))
	{
		GiveKit();
		UE_LOG(LogSelva, Log, TEXT("[Test] %s reçoit le nécessaire de fabrication"), *GetNameSafe(Pawn));
		return true;
	}
	if (Cmd == TEXT("craft") && Parts.Num() >= 2)
	{
		const FString Error = ServerCraft(SelvaCrafting::Find(FName(*Parts[1])));
		UE_LOG(LogSelva, Log, TEXT("[Test] craft %s : %s"), *Parts[1], Error.IsEmpty() ? TEXT("OK") : *Error);
		return true;
	}
	if (Cmd == TEXT("spawnfire"))
	{
		ASelvaBuildSite* Site = SpawnFire();
		UE_LOG(LogSelva, Log, TEXT("[Test] feu de camp terminé posé : %s"), *GetNameSafe(Site));
		return true;
	}
	if (Cmd == TEXT("fire"))
	{
		// « fire [Objet] » : comme E sur le feu le plus proche, avec cet objet sélectionné.
		ASelvaBuildSite* Site = NearestFire();
		bool bOk = false;
		const FString Text = Site ? Site->GetCampfire()->ServerInteract(Inventory, PS, Parts.Num() >= 2 ? FName(*Parts[1]) : NAME_None, bOk) : TEXT("aucun feu");
		UE_LOG(LogSelva, Log, TEXT("[Test] fire : %s"), *Text);
		return true;
	}
	if (Cmd == TEXT("cookadvance"))
	{
		const float Seconds = Parts.Num() >= 2 ? FCString::Atof(*Parts[1]) : 30.f;
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (It->GetCampfire() && It->GetCampfire()->IsFireStructure())
			{
				It->GetCampfire()->ServerDebugAdvance(Seconds);
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Test] cuisson avancée de %.0f s"), Seconds);
		return true;
	}
	if (Cmd == TEXT("firefuel") && Parts.Num() >= 2)
	{
		if (ASelvaBuildSite* Site = NearestFire())
		{
			Site->GetCampfire()->ServerDebugSetFuel(FCString::Atof(*Parts[1]));
		}
		return true;
	}
	if (Cmd == TEXT("firestate"))
	{
		if (ASelvaBuildSite* Site = NearestFire())
		{
			const USelvaCampfireComponent* Fire = Site->GetCampfire();
			FString Text = FString::Printf(TEXT("[Test] %s : %s, bois %.0f s"), *Site->GetName(), Fire->IsLit() ? TEXT("allumé") : TEXT("éteint"), Fire->GetFuelRemaining());
			for (int32 i = 0; i < Fire->GetSlots().Num(); ++i)
			{
				Text += FString::Printf(TEXT(", %s %.0f s (%d)"), *Fire->GetSlots()[i].ItemId.ToString(), Fire->GetCookSeconds(i), static_cast<int32>(Fire->GetCookState(i)));
			}
			UE_LOG(LogSelva, Log, TEXT("%s"), *Text);
		}
		return true;
	}
	if (Cmd != TEXT("crafttest"))
	{
		return false;
	}

	// --- Test complet : catalogue, fabrication, poids, cuisson, torche ---------------------------
	int32 Passed = 0, Failed = 0;
	auto Check = [&Passed, &Failed](bool bOk, const FString& What)
	{
		(bOk ? Passed : Failed)++;
		UE_LOG(LogSelva, Log, TEXT("[Test] %s %s"), bOk ? TEXT("OK    ") : TEXT("ÉCHEC "), *What);
	};

	// 1. Catalogue : chaque recette renvoie à des objets connus.
	TArray<const USelvaCraftRecipe*> Recipes;
	SelvaCrafting::GetAll(Recipes);
	Check(Recipes.Num() >= 10, FString::Printf(TEXT("%d recettes"), Recipes.Num()));
	for (const USelvaCraftRecipe* Recipe : Recipes)
	{
		bool bKnown = SelvaItems::Find(Recipe->ResultId) != nullptr && Recipe->Ingredients.Num() > 0;
		for (const FSelvaItemAmount& Ingredient : Recipe->Ingredients)
		{
			bKnown &= SelvaItems::Find(Ingredient.ItemId) != nullptr;
		}
		Check(bKnown, FString::Printf(TEXT("recette %s : objets connus"), *Recipe->RecipeId.ToString()));
	}

	// 2. Fabrication : ingrédients retirés, résultat ajouté.
	GiveKit();
	const int32 Vines = Inventory->CountOf(Ids::Vine), Ropes = Inventory->CountOf(Ids::Rope);
	Check(ServerCraft(SelvaCrafting::Find(TEXT("Rope"))).IsEmpty() && Inventory->CountOf(Ids::Vine) == Vines - 3 && Inventory->CountOf(Ids::Rope) == Ropes + 1,
		TEXT("corde : 3 lianes -> 1 corde"));
	const int32 Sticks = Inventory->CountOf(Ids::Stick), Bows = Inventory->CountOf(Ids::Bow);
	Check(ServerCraft(SelvaCrafting::Find(TEXT("Bow"))).IsEmpty() && Inventory->CountOf(Ids::Stick) == Sticks - 2 && Inventory->CountOf(Ids::Bow) == Bows + 1
		&& Inventory->CountOf(Ids::Rope) == Ropes, TEXT("arc : 2 bâtons + 1 corde"));
	const int32 Arrows = Inventory->CountOf(Ids::Arrow);
	Check(ServerCraft(SelvaCrafting::Find(TEXT("Arrows"))).IsEmpty() && Inventory->CountOf(Ids::Arrow) == Arrows + 5, TEXT("flèches : 5 d'un coup"));
	Check(ServerCraft(SelvaCrafting::Find(TEXT("Torch"))).IsEmpty() && Inventory->CountOf(Ids::Torch) >= 1, TEXT("torche"));

	// 3. Refus : ingrédient manquant, sans rien retirer.
	Inventory->RemoveItem(Ids::Cloth, Inventory->CountOf(Ids::Cloth));
	const float WeightBefore = Inventory->GetCurrentWeight();
	Check(!ServerCraft(SelvaCrafting::Find(TEXT("Bandage"))).IsEmpty() && FMath::IsNearlyEqual(Inventory->GetCurrentWeight(), WeightBefore),
		TEXT("bandage refusé sans tissu, inventaire intact"));

	// 4. Refus : trop lourd (massue 2 kg pour 1,4 kg d'ingrédients, sac rempli de pierres).
	Inventory->AddItem(Ids::Bone, 3);
	Inventory->AddItem(Ids::Vine, 1);
	const int32 StonesBefore = Inventory->CountOf(Ids::Stone);
	Inventory->AddItem(Ids::Stone, 999);
	const int32 ExtraStones = Inventory->CountOf(Ids::Stone) - StonesBefore;
	const int32 SticksBefore = Inventory->CountOf(Ids::Stick);
	Inventory->AddItem(Ids::Stick, 999); // complète au plus près du maximum (reste < 0,3 kg)
	const int32 ExtraSticks = Inventory->CountOf(Ids::Stick) - SticksBefore;
	Check(SelvaCrafting::Check(SelvaCrafting::Find(TEXT("BoneClub")), Inventory) == ESelvaCraftCheck::TooHeavy
		&& !ServerCraft(SelvaCrafting::Find(TEXT("BoneClub"))).IsEmpty(), TEXT("massue refusée : sac plein"));
	Inventory->RemoveItem(Ids::Stone, ExtraStones);
	Inventory->RemoveItem(Ids::Stick, ExtraSticks);
	Check(ServerCraft(SelvaCrafting::Find(TEXT("BoneClub"))).IsEmpty(), TEXT("massue fabriquée une fois allégé"));

	// 5. Cuisson : feu éteint, viande posée, allumage, cuit, brûlé, bois, démontage.
	ASelvaBuildSite* Site = SpawnFire();
	USelvaCampfireComponent* Fire = Site ? Site->GetCampfire() : nullptr;
	Check(Fire && Fire->IsFireStructure() && !Fire->IsLit() && Fire->GetFuelRemaining() > 0.f, TEXT("feu terminé : éteint, avec du bois"));
	if (Fire)
	{
		bool bOk = false;
		Inventory->AddItem(Ids::RawMeat, 2);
		const int32 Raw = Inventory->CountOf(Ids::RawMeat);
		Fire->ServerInteract(Inventory, PS, Ids::RawMeat, bOk);
		Check(bOk && Fire->GetSlots().Num() == 1 && Inventory->CountOf(Ids::RawMeat) == Raw - 1, TEXT("viande crue posée sur le feu"));
		Fire->ServerDebugAdvance(100.f);
		Check(Fire->GetCookState(0) == ESelvaCookState::Raw, TEXT("feu éteint : la viande ne cuit pas"));
		Fire->ServerInteract(Inventory, PS, NAME_None, bOk);
		Check(bOk && Fire->IsLit(), TEXT("allumé au briquet"));
		Fire->ServerDebugAdvance(45.f);
		Check(Fire->GetCookState(0) == ESelvaCookState::Cooked, TEXT("cuite après 45 s"));
		const int32 Cooked = Inventory->CountOf(Ids::Meat);
		Fire->ServerInteract(Inventory, PS, NAME_None, bOk);
		Check(bOk && Fire->GetSlots().Num() == 0 && Inventory->CountOf(Ids::Meat) == Cooked + 1, TEXT("viande cuite reprise"));
		const FSelvaItemStack* CookedStack = Inventory->GetSlots().FindByPredicate([](const FSelvaItemStack& S) { return S.ItemId == Ids::Meat; });
		Check(CookedStack && CookedStack->SpoilAt <= 0.f, TEXT("la viande cuite ne pourrit pas"));
		Fire->ServerInteract(Inventory, PS, Ids::RawMeat, bOk);
		Fire->ServerDebugAdvance(90.f);
		Check(Fire->GetCookState(0) == ESelvaCookState::Burnt, TEXT("brûlée si on l'oublie"));
		const int32 Burnt = Inventory->CountOf(Ids::BurntMeat);
		Fire->ServerInteract(Inventory, PS, NAME_None, bOk);
		Check(Inventory->CountOf(Ids::BurntMeat) == Burnt + 1, TEXT("viande brûlée reprise"));
		const float FuelBefore = Fire->GetFuelRemaining();
		Inventory->AddItem(Ids::Stick, 1);
		Fire->ServerInteract(Inventory, PS, Ids::Stick, bOk);
		Check(Fire->GetFuelRemaining() > FuelBefore + 30.f, TEXT("bâton ajouté au feu"));
		if (PS)
		{
			PS->AddLogs(1);
			const float FuelLog = Fire->GetFuelRemaining();
			Fire->ServerInteract(Inventory, PS, NAME_None, bOk);
			Check(Fire->GetFuelRemaining() > FuelLog + 200.f && PS->GetLogCount() == 0, TEXT("bûche portée ajoutée au feu"));
		}
		Inventory->AddItem(Ids::RawMeat, 1);
		Fire->ServerInteract(Inventory, PS, Ids::RawMeat, bOk);
		int32 MeatOnGroundBefore = 0, MeatOnGroundAfter = 0;
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It) { MeatOnGroundBefore += It->GetItemId() == Ids::RawMeat ? 1 : 0; }
		Site->Dismantle();
		for (TActorIterator<ASelvaItemPickup> It(World); It; ++It) { MeatOnGroundAfter += IsValid(*It) && It->GetItemId() == Ids::RawMeat ? 1 : 0; }
		Check(MeatOnGroundAfter == MeatOnGroundBefore + 1, TEXT("démontage : la viande tombe au sol"));
	}

	// 6. Torche : allumée par Q (OnItemUsed), consommée.
	const int32 Torches = Inventory->CountOf(Ids::Torch);
	HandleItemUsed(SelvaItems::Find(Ids::Torch), Pawn);
	Check(IsTorchLit() && Inventory->CountOf(Ids::Torch) == Torches - 1, TEXT("torche allumée"));
	TorchEndTime = 0.f;
	RefreshTorchVisual();

	UE_LOG(LogSelva, Log, TEXT("[Test] crafttest terminé : %d OK, %d échec(s)"), Passed, Failed);
	return true;
#endif
}
