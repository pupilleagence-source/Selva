// Selva - chantier de construction répliqué.

#include "SelvaBuildSite.h"
#include "SelvaAudio.h"

#include "EngineUtils.h"
#include "SelvaCaveActors.h"

#include "Components/PointLightComponent.h"
#include "SelvaCampfireComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "LandscapeProxy.h"
#include "Net/UnrealNetwork.h"
#include "Selva.h"
#include "SelvaBuildCatalog.h"
#include "SelvaLog.h"
#include "SelvaRock.h"
#include "SelvaShapes.h"
#include "SelvaStructureState.h"
#include "SelvaItemDefinition.h"
#include "GameFramework/PlayerController.h"
#include "SelvaStructureRecipe.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FLinearColor PlanColor(0.55f, 0.8f, 1.f);      // pièces à construire
	const FLinearColor NextPieceColor(1.f, 0.85f, 0.4f); // prochaine pièce attendue
	const FLinearColor ValidColor(0.3f, 1.f, 0.4f);      // aperçu : emplacement valide
	const FLinearColor InvalidColor(1.f, 0.2f, 0.15f);   // aperçu : emplacement refusé
	constexpr float PopDuration = 0.3f;
	constexpr float SolidifyRetry = 0.25f;               // s entre deux essais quand un joueur gêne
	constexpr float RelevancyDistance = 8000.f;          // cm : chantiers répliqués à moins de 80 m
}

ASelvaBuildSite::ASelvaBuildSite()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // tick seulement pendant l'effet « pop »
	bReplicates = true;
	bAlwaysRelevant = false;
	SetReplicatingMovement(false); // un chantier ne bouge pas : la position initiale suffit

	// Coût réseau : dormant entre deux changements (MarkStateChanged le réveille une fois),
	// fréquence basse, et répliqué seulement aux joueurs proches.
	NetDormancy = DORM_DormantAll;
	SetNetUpdateFrequency(2.f);
	SetMinNetUpdateFrequency(0.5f);
	SetNetCullDistanceSquared(FMath::Square(RelevancyDistance));

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Campfire = CreateDefaultSubobject<USelvaCampfireComponent>(TEXT("Campfire"));
	State = CreateDefaultSubobject<USelvaStructureStateComponent>(TEXT("State"));

	static ConstructorHelpers::FObjectFinder<USoundBase> Deposit(TEXT("/Engine/VREditor/Sounds/UI/Object_PickUp.Object_PickUp"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Complete(TEXT("/Engine/VREditor/Sounds/UI/Foliage_Placed.Foliage_Placed"));
	DepositSound = Deposit.Object;
	CompleteSound = Complete.Object;
}

void ASelvaBuildSite::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaBuildSite, RecipeId);
	DOREPLIFETIME(ASelvaBuildSite, StoredUnits);
	DOREPLIFETIME(ASelvaBuildSite, bDoorOpen);
	DOREPLIFETIME(ASelvaBuildSite, PiecesBuilt);
	DOREPLIFETIME(ASelvaBuildSite, UnitsInCurrentPiece);
	DOREPLIFETIME(ASelvaBuildSite, SolidPieces);
	DOREPLIFETIME(ASelvaBuildSite, LastProgressServerTime);
}

// ---------------------------------------------------------------------------------------
// Création
// ---------------------------------------------------------------------------------------

ASelvaBuildSite* ASelvaBuildSite::SpawnPreview(UWorld* World, USelvaStructureRecipe* InRecipe, const FTransform& Transform)
{
	if (!World || !InRecipe)
	{
		return nullptr;
	}
	ASelvaBuildSite* Site = World->SpawnActorDeferred<ASelvaBuildSite>(StaticClass(), Transform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Site)
	{
		// Non répliqué AVANT la fin de l'apparition : l'hôte (listen server) ne l'envoie jamais.
		Site->bPreview = true;
		Site->SetReplicates(false);
		Site->Recipe = InRecipe;
		Site->RecipeId = InRecipe->GetRecipeId();
		Site->FinishSpawning(Transform);
		Site->SetActorEnableCollision(false);
	}
	return Site;
}

ASelvaBuildSite* ASelvaBuildSite::SpawnSite(UWorld* World, USelvaStructureRecipe* InRecipe, const FVector& Location, float Yaw, APawn* Builder)
{
	if (World && InRecipe)
	{
		SelvaSound::PlayAtAll(World, TEXT("Constr.Plan"), Location + FVector(0.f, 0.f, 50.f));
	}
	if (!World || !InRecipe)
	{
		return nullptr;
	}
	const FTransform Transform(FRotator(0.f, Yaw, 0.f), Location);
	ASelvaBuildSite* Site = World->SpawnActorDeferred<ASelvaBuildSite>(StaticClass(), Transform, nullptr, Builder,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Site)
	{
		Site->Recipe = InRecipe;
		Site->RecipeId = InRecipe->GetRecipeId();
		Site->SkipFreePieces();
		Site->FinishSpawning(Transform);
		Site->TrySolidify(); // pièces gratuites (ex. cercle de pierres)
	}
	return Site;
}

int32 ASelvaBuildSite::CountPlansInProgress(const UWorld* World)
{
	int32 Count = 0;
	if (World)
	{
		for (TActorIterator<ASelvaBuildSite> It(const_cast<UWorld*>(World)); It; ++It)
		{
			if (!It->bPreview && !It->bRemoved && !It->IsComplete())
			{
				++Count;
			}
		}
	}
	return Count;
}

void ASelvaBuildSite::BeginPlay()
{
	Super::BeginPlay();
	ResolveRecipe();
	BuildMeshes();
	RefreshVisual(false);
	RefreshFunctionVisual();
	if (!bPreview && !HasAuthority())
	{
		UE_LOG(LogSelva, Log, TEXT("Chantier reçu : %s %s pièces %d/%d solides %d unités %d"), *GetName(), *GetNameSafe(Recipe),
			PiecesBuilt, Recipe ? Recipe->Pieces.Num() : 0, SolidPieces, UnitsInCurrentPiece);
	}
}

void ASelvaBuildSite::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(SolidifyTimer);
	if (EndPlayReason == EEndPlayReason::Destroyed && IsComplete())
	{
		MarkBarricadeSocket(false);
	}
	Super::EndPlay(EndPlayReason);
}

void ASelvaBuildSite::MarkBarricadeSocket(bool bBuilt)
{
	// Une barricade terminée (ou démontée) le dit à son emplacement d'entrée de grotte.
	if (!HasAuthority() || bPreview || !Recipe || Recipe->GetRecipeId() != TEXT("Barricade"))
	{
		return;
	}
	for (TActorIterator<ASelvaBarricadeSocket> It(GetWorld()); It; ++It)
	{
		if (FVector::Dist(It->GetActorLocation() - FVector(0.f, 0.f, It->Height / 2.f), GetActorLocation()) < 150.f)
		{
			It->SetBuilt(bBuilt, /*bMadeOfLogs*/ true);
		}
	}
}

void ASelvaBuildSite::BuildMeshes()
{
	if (BuiltRecipe.Get() == Recipe && Meshes.Num() > 0)
	{
		return;
	}
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		if (Mesh)
		{
			Mesh->DestroyComponent();
		}
	}
	Meshes.Reset();
	MeshPiece.Reset();
	MeshDef.Reset();
	MeshBaseScale.Reset();
	MeshPopAmount.Reset();
	BuiltRecipe = Recipe;
	ShownPiecesBuilt = -1;
	ShownUnits = -1;
	if (!Recipe)
	{
		return;
	}

	for (int32 PieceIndex = 0; PieceIndex < Recipe->Pieces.Num(); ++PieceIndex)
	{
		const TArray<FSelvaPieceMesh>& PieceMeshes = Recipe->Pieces[PieceIndex].Meshes;
		for (int32 DefIndex = 0; DefIndex < PieceMeshes.Num(); ++DefIndex)
		{
			const FSelvaPieceMesh& Def = PieceMeshes[DefIndex];
			if (!Def.Mesh)
			{
				continue;
			}
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this);
			Mesh->SetupAttachment(GetRootComponent());
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(Def.Mesh);
			Mesh->SetRelativeTransform(Def.Transform);
			Mesh->RegisterComponent();
			Meshes.Add(Mesh);
			MeshPiece.Add(PieceIndex);
			MeshDef.Add(DefIndex);
			MeshBaseScale.Add(Def.Transform.GetScale3D());
			MeshPopAmount.Add(-1.f);
		}
	}
}

// ---------------------------------------------------------------------------------------
// État
// ---------------------------------------------------------------------------------------

bool ASelvaBuildSite::IsComplete() const
{
	return Recipe && PiecesBuilt >= Recipe->Pieces.Num();
}

bool ASelvaBuildSite::GetNeededResource(ESelvaResource& OutResource) const
{
	if (!Recipe || IsComplete())
	{
		return false;
	}
	OutResource = Recipe->Pieces[PiecesBuilt].Resource;
	return true;
}

int32 ASelvaBuildSite::GetDelivered(ESelvaResource Resource) const
{
	if (!Recipe)
	{
		return 0;
	}
	int32 Total = 0;
	for (int32 Index = 0; Index < FMath::Min(PiecesBuilt, Recipe->Pieces.Num()); ++Index)
	{
		if (Recipe->Pieces[Index].Resource == Resource)
		{
			Total += FMath::Max(0, Recipe->Pieces[Index].Amount);
		}
	}
	if (Recipe->Pieces.IsValidIndex(PiecesBuilt) && Recipe->Pieces[PiecesBuilt].Resource == Resource)
	{
		Total += UnitsInCurrentPiece;
	}
	return Total;
}

int32 ASelvaBuildSite::GetRequired(ESelvaResource Resource) const
{
	return Recipe ? Recipe->GetTotalCost(Resource) : 0;
}

bool ASelvaBuildSite::IsInsideFootprint(const FVector& Point, float Margin) const
{
	if (!Recipe)
	{
		return false;
	}
	const FVector Local = GetActorTransform().InverseTransformPositionNoScale(Point) - FVector(Recipe->FootprintOffset.X, Recipe->FootprintOffset.Y, 0.f);
	const FVector Extent = Recipe->FootprintExtent;
	return FMath::Abs(Local.X) <= Extent.X + Margin && FMath::Abs(Local.Y) <= Extent.Y + Margin
		&& Local.Z >= -100.f && Local.Z <= Extent.Z * 2.f + 150.f;
}

bool ASelvaBuildSite::IsPassThroughComponent(const UPrimitiveComponent* Component) const
{
	const int32 Index = Meshes.IndexOfByKey(Component);
	return Index != INDEX_NONE && MeshPiece[Index] >= SolidPieces;
}

void ASelvaBuildSite::SkipFreePieces()
{
	while (Recipe && Recipe->Pieces.IsValidIndex(PiecesBuilt) && UnitsInCurrentPiece >= Recipe->Pieces[PiecesBuilt].Amount)
	{
		++PiecesBuilt;
		UnitsInCurrentPiece = 0;
	}
}

void ASelvaBuildSite::MarkStateChanged()
{
	FlushNetDormancy();
	ForceNetUpdate();
}

ESelvaActionResult ASelvaBuildSite::DepositResource(ESelvaResource Resource)
{
	if (!HasAuthority() || bPreview || bRemoved || !IsValid(this))
	{
		return ESelvaActionResult::Invalid;
	}
	ESelvaResource Needed;
	if (!GetNeededResource(Needed) || Needed != Resource)
	{
		return ESelvaActionResult::NoResource; // terminé, ou cette ressource n'est plus attendue
	}
	++UnitsInCurrentPiece;
	SkipFreePieces();
	if (const AGameStateBase* GameState = GetWorld()->GetGameState())
	{
		LastProgressServerTime = GameState->GetServerWorldTimeSeconds();
	}
	RefreshVisual(true); // OnRep n'est pas appelé sur le serveur ; avant TrySolidify (qui rafraîchit sans son)
	TrySolidify();
	MarkStateChanged();
	if (IsComplete())
	{
		UE_LOG(LogSelva, Log, TEXT("%s terminé (%s)"), *GetNameSafe(Recipe), *GetName());
		OnCompleted();
	}
	return ESelvaActionResult::Ok;
}

void ASelvaBuildSite::DebugDeposit(int32 Units)
{
	if (!HasAuthority() || bPreview || bRemoved)
	{
		return;
	}
	for (int32 Step = 0; (Units < 0 || Step < Units) && !IsComplete(); ++Step)
	{
		++UnitsInCurrentPiece;
		SkipFreePieces();
	}
	TrySolidify();
	MarkStateChanged();
	RefreshVisual(false);
	if (IsComplete())
	{
		OnCompleted();
	}
	else
	{
		RefreshFunctionVisual();
	}
}

void ASelvaBuildSite::OnCompleted()
{
	RefreshFunctionVisual();
	MarkBarricadeSocket(true);
	if (State)
	{
		State->OnSiteCompleted();
	}
}

void ASelvaBuildSite::RestoreFromSave(int32 InPiecesBuilt, int32 InUnitsInCurrentPiece, int32 InStoredUnits, bool bInDoorOpen)
{
	if (!HasAuthority() || bPreview || bRemoved || !Recipe)
	{
		return;
	}
	PiecesBuilt = FMath::Clamp(InPiecesBuilt, 0, Recipe->Pieces.Num());
	UnitsInCurrentPiece = Recipe->Pieces.IsValidIndex(PiecesBuilt) ? FMath::Clamp(InUnitsInCurrentPiece, 0, Recipe->Pieces[PiecesBuilt].Amount) : 0;
	SkipFreePieces();
	StoredUnits = FMath::Clamp(InStoredUnits, 0, GetStorageCapacity());
	bDoorOpen = bInDoorOpen && Recipe->Function == ESelvaStructureFunction::Door;
	SolidPieces = FMath::Min(SolidPieces, PiecesBuilt);
	TrySolidify(); // un joueur debout dedans : la pièce attend qu'il s'écarte, comme en jeu
	MarkStateChanged();
	RefreshVisual(false);
	RefreshFunctionVisual();
	if (IsComplete() && State)
	{
		State->OnSiteCompleted(); // PV pleins ; la sauvegarde du composant les remet ensuite
	}
}

void ASelvaBuildSite::TrySolidify()
{
	if (!HasAuthority() || bPreview || bRemoved)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(SolidifyTimer);
	const int32 Before = SolidPieces;
	while (SolidPieces < PiecesBuilt)
	{
		if (PieceOverlapsPawn(SolidPieces))
		{
			// Quelqu'un se tient dans la pièce : on réessaie bientôt (le HUD dit « Écartez-vous »).
			GetWorldTimerManager().SetTimer(SolidifyTimer, this, &ASelvaBuildSite::TrySolidify, SolidifyRetry, false);
			break;
		}
		PushLogsOutOfPiece(SolidPieces);
		++SolidPieces;
	}
	if (SolidPieces != Before)
	{
		MarkStateChanged();
		RefreshVisual(false);
	}
}

namespace
{
	/** Boîte orientée englobant un maillage de pièce (dans le monde). */
	bool GetMeshBox(const UStaticMeshComponent* Mesh, FVector& OutCenter, FQuat& OutRotation, FVector& OutExtent)
	{
		if (!Mesh || !Mesh->GetStaticMesh())
		{
			return false;
		}
		const FBox Local = Mesh->GetStaticMesh()->GetBoundingBox();
		const FTransform& Xf = Mesh->GetComponentTransform();
		OutCenter = Xf.TransformPosition(Local.GetCenter());
		OutRotation = Xf.GetRotation();
		OutExtent = (Local.GetExtent() * Xf.GetScale3D().GetAbs()).ComponentMax(FVector(1.f));
		return true;
	}
}

bool ASelvaBuildSite::PieceOverlapsPawn(int32 PieceIndex) const
{
	UWorld* World = GetWorld();
	for (int32 Index = 0; Index < Meshes.Num(); ++Index)
	{
		FVector Center, Extent;
		FQuat Rotation;
		if (MeshPiece[Index] != PieceIndex || !GetMeshBox(Meshes[Index], Center, Rotation, Extent))
		{
			continue;
		}
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaSolidify), false, this);
		World->OverlapMultiByObjectType(Overlaps, Center, Rotation, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(Extent), Params);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (Cast<APawn>(Overlap.GetActor()))
			{
				return true;
			}
		}
	}
	return false;
}

void ASelvaBuildSite::PushLogsOutOfPiece(int32 PieceIndex)
{
	UWorld* World = GetWorld();
	const float Radius = Recipe ? FMath::Max(Recipe->FootprintExtent.X, Recipe->FootprintExtent.Y) + 80.f : 200.f;
	for (int32 Index = 0; Index < Meshes.Num(); ++Index)
	{
		FVector Center, Extent;
		FQuat Rotation;
		if (MeshPiece[Index] != PieceIndex || !GetMeshBox(Meshes[Index], Center, Rotation, Extent))
		{
			continue;
		}
		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPushLogs), false, this);
		World->OverlapMultiByObjectType(Overlaps, Center, Rotation, Objects, FCollisionShape::MakeBox(Extent), Params);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			// Bûches et roches posées là : poussées au bord (jamais détruites).
			AActor* Log = Overlap.GetActor();
			if (!Log || !(Log->IsA<ASelvaLog>() || Log->IsA<ASelvaRock>()))
			{
				continue;
			}
			FVector Direction = Log->GetActorLocation() - GetActorLocation();
			Direction.Z = 0.f;
			Direction = Direction.IsNearlyZero() ? GetActorForwardVector() : Direction.GetSafeNormal();
			FVector Spot = GetActorLocation() + Direction * Radius;
			FHitResult Hit;
			FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(SelvaPushLogsGround), false, this);
			TraceParams.AddIgnoredActor(Log);
			if (World->LineTraceSingleByChannel(Hit, Spot + FVector(0.f, 0.f, 400.f), Spot - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, TraceParams))
			{
				Spot = Hit.ImpactPoint;
			}
			Log->SetActorLocation(Spot + FVector(0.f, 0.f, 16.f));
			UE_LOG(LogSelva, Log, TEXT("%s : %s poussée hors de la construction"), *GetName(), *Log->GetName());
		}
	}
}

ESelvaActionResult ASelvaBuildSite::CancelAndRefund()
{
	if (!HasAuthority() || bPreview || bRemoved || !Recipe)
	{
		return ESelvaActionResult::Invalid; // déjà annulé (double annulation : un seul remboursement)
	}
	if (IsComplete())
	{
		return ESelvaActionResult::Invalid;
	}
	// Marqué supprimé AVANT tout : un dépôt traité ensuite (même image) est refusé et rendu au joueur.
	bRemoved = true;
	GetWorldTimerManager().ClearTimer(SolidifyTimer);

	// Une unité au sol par ressource apportée, en cercle autour du chantier.
	TArray<TPair<ESelvaResource, int32>> Refund;
	for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
	{
		const int32 Delivered = GetDelivered(Cost.Resource);
		if (Delivered > 0)
		{
			Refund.Emplace(Cost.Resource, Delivered);
		}
	}
	int32 Total = 0;
	for (const TPair<ESelvaResource, int32>& Entry : Refund)
	{
		Total += Entry.Value;
	}

	SpawnRefund(Refund);
	UE_LOG(LogSelva, Log, TEXT("Chantier %s annulé : %d unité(s) rendue(s)"), *GetName(), Total);
	FlushNetDormancy();
	Destroy();
	return ESelvaActionResult::Ok;
}

// ---------------------------------------------------------------------------------------
// Visuel
// ---------------------------------------------------------------------------------------

void ASelvaBuildSite::OnRep_Recipe()
{
	ResolveRecipe();
	BuildMeshes();
	RefreshVisual(false);
	RefreshFunctionVisual();
}

void ASelvaBuildSite::OnRep_Progress()
{
	// Avant BeginPlay (état initial d'un joueur qui arrive) : BeginPlay affichera sans son.
	if (HasActorBegunPlay())
	{
		const AGameStateBase* GameState = GetWorld()->GetGameState();
		const bool bFresh = !GameState || GameState->GetServerWorldTimeSeconds() - LastProgressServerTime < 1.f;
		RefreshVisual(bFresh);
		RefreshFunctionVisual();
	}
}

void ASelvaBuildSite::SetPreviewValid(bool bValid)
{
	if (bPreviewValid != bValid || ShownPiecesBuilt < 0)
	{
		bPreviewValid = bValid;
		RefreshVisual(false);
	}
}

void ASelvaBuildSite::RefreshVisual(bool bAnimate)
{
	BuildMeshes();
	if (!Recipe)
	{
		return;
	}

	// Première présentation (apparition, ou joueur qui rejoint) : pas d'animation ni de son.
	// Ensuite, sons et « pop » ne dépendent que de la DIFFÉRENCE avec l'état déjà affiché.
	const bool bFirst = ShownPiecesBuilt < 0;
	const bool bAnim = bAnimate && !bFirst && !bPreview;
	const bool bComplete = IsComplete();

	for (int32 Index = 0; Index < Meshes.Num(); ++Index)
	{
		UStaticMeshComponent* Mesh = Meshes[Index];
		const int32 Piece = MeshPiece[Index];
		const TArray<FSelvaPieceMesh>& PieceMeshes = Recipe->Pieces[Piece].Meshes;
		const FSelvaPieceMesh* Def = PieceMeshes.IsValidIndex(MeshDef[Index]) ? &PieceMeshes[MeshDef[Index]] : nullptr;

		if (bPreview)
		{
			SelvaShapes::ApplyGhost(Mesh, bPreviewValid ? ValidColor : InvalidColor, 0.3f);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCastShadow(false);
			continue;
		}

		const bool bBuilt = Piece < PiecesBuilt;
		const bool bSolid = Piece < SolidPieces;
		if (bBuilt)
		{
			// Vrai modèle (hors formes de base du moteur) : il garde ses propres matériaux.
			if (Def && Def->Mesh && !Def->Mesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
			{
				Mesh->EmptyOverrideMaterials();
			}
			else
			{
				SelvaShapes::ApplyColor(Mesh, Def ? Def->Color : FLinearColor::Gray, Def ? Def->Roughness : 0.9f);
			}
			Mesh->SetCastShadow(true);
			if (bAnim && Piece >= ShownPiecesBuilt)
			{
				Pop(Index, 0.18f);
			}
			else if (bAnim && bComplete && ShownPiecesBuilt < Recipe->Pieces.Num())
			{
				Pop(Index, 0.06f); // achèvement : toute la structure « respire »
			}
		}
		else
		{
			const bool bNext = Piece == PiecesBuilt;
			SelvaShapes::ApplyGhost(Mesh, bNext ? NextPieceColor : PlanColor, bNext ? 0.32f : 0.16f);
			Mesh->SetCastShadow(false);
		}

		if (bSolid && Recipe->bWalkThrough)
		{
			// Piège : visible et visable, mais les personnages (proies comprises) passent dedans.
			Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
		}
		else if (bSolid)
		{
			Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		}
		else
		{
			// Traversable (à construire, ou construite mais un joueur est dedans), visable pour y déposer.
			Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap); // détecté par le test de pose
		}
	}

	if (bAnim)
	{
		const bool bJustCompleted = bComplete && ShownPiecesBuilt < Recipe->Pieces.Num();
		const bool bProgressed = PiecesBuilt != ShownPiecesBuilt || UnitsInCurrentPiece != ShownUnits;
		const FVector SoundAt = GetActorLocation() + FVector(0.f, 0.f, 80.f);
		if (bJustCompleted)
		{
			SelvaSound::PlayAt(this, TEXT("Constr.Fini"), SoundAt);
			// Petite musique pour les joueurs tout près.
			if (USelvaAudioSubsystem* Audio = USelvaAudioSubsystem::Get(this))
			{
				const APlayerController* PC = GetWorld()->GetFirstPlayerController();
				if (PC && PC->GetPawn() && FVector::Dist(PC->GetPawn()->GetActorLocation(), SoundAt) < 2000.f)
				{
					Audio->PlayStinger(TEXT("Mus.Construit"), 10.f);
				}
			}
		}
		else if (bProgressed)
		{
			// Une pièce de plus : coups de maillet ; sinon une ressource posée.
			SelvaSound::PlayAt(this, PiecesBuilt != ShownPiecesBuilt && ShownPiecesBuilt >= 0 ? FName(TEXT("Constr.Piece")) : FName(TEXT("Constr.Depot")), SoundAt);
		}
		if (bJustCompleted || bProgressed)
		{
			UE_LOG(LogSelva, Log, TEXT("%s : son %s"), *GetName(), bJustCompleted ? TEXT("Constr.Fini") : TEXT("Constr.Depot/Piece"));
		}
	}
	ShownPiecesBuilt = PiecesBuilt;
	ShownUnits = UnitsInCurrentPiece;
}

void ASelvaBuildSite::Pop(int32 MeshIndex, float Strength)
{
	if (MeshPopAmount.IsValidIndex(MeshIndex))
	{
		MeshPopAmount[MeshIndex] = Strength;
		Meshes[MeshIndex]->SetRelativeScale3D(MeshBaseScale[MeshIndex] * (1.f + Strength));
		SetActorTickEnabled(true);
	}
}

void ASelvaBuildSite::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Retour progressif à l'échelle d'origine après un « pop ».
	bool bAnyActive = false;
	for (int32 Index = 0; Index < Meshes.Num(); ++Index)
	{
		float& Amplitude = MeshPopAmount[Index];
		if (Amplitude <= 0.f)
		{
			continue;
		}
		Amplitude = FMath::Max(0.f, Amplitude - DeltaSeconds * (0.2f / PopDuration));
		Meshes[Index]->SetRelativeScale3D(MeshBaseScale[Index] * (1.f + Amplitude));
		bAnyActive |= Amplitude > 0.f;
	}
	if (!bAnyActive)
	{
		SetActorTickEnabled(false);
	}
}

// ---------------------------------------------------------------------------------------
// Test de pose
// ---------------------------------------------------------------------------------------

FVector ASelvaBuildSite::QuantizePoint(const FVector& Point)
{
	return FVector(FMath::RoundToDouble(Point.X), FMath::RoundToDouble(Point.Y), FMath::RoundToDouble(Point.Z));
}

bool ASelvaBuildSite::IsGroundActor(const AActor* Actor)
{
	return Actor && (Actor->IsA<ALandscapeProxy>() || Actor->ActorHasTag(TEXT("Sol")) || Actor->ActorHasTag(TEXT("Ground")));
}

FSelvaPlacementResult ASelvaBuildSite::EvaluatePlacement(const UWorld* World, const USelvaStructureRecipe* Recipe,
	const FVector& InDesiredPoint, int32 YawDegrees, const FVector& BuilderLocation, const TArray<const AActor*>& IgnoredActors,
	float DistanceTolerance)
{
	FSelvaPlacementResult Result;
	const FVector DesiredPoint = QuantizePoint(InDesiredPoint);
	Result.Location = DesiredPoint;
	auto Refuse = [&Result](ESelvaActionResult Code, const TCHAR* Detail = nullptr)
	{
		Result.bValid = false;
		Result.Code = Code;
		Result.Reason = Detail ? FString(Detail) : SelvaResources::GetResultText(Code);
		return Result;
	};
	if (!World || !Recipe)
	{
		return Refuse(ESelvaActionResult::Invalid, TEXT("Aucune structure choisie"));
	}

	if (FVector::Dist2D(BuilderLocation, DesiredPoint) > Recipe->MaxPlaceDistance + DistanceTolerance)
	{
		return Refuse(ESelvaActionResult::TooFar);
	}

	// Barricade : uniquement sur un emplacement d'entrée de grotte, qui donne la place et l'angle.
	// Pas de contrôle de sol ni d'obstacle : l'emplacement est posé par le niveau entre deux parois.
	if (Recipe->GetRecipeId() == TEXT("Barricade"))
	{
		const ASelvaBarricadeSocket* Best = nullptr;
		float BestDist = 600.f;
		for (TActorIterator<ASelvaBarricadeSocket> It(World); It; ++It)
		{
			const float Dist = FVector::Dist2D(It->GetActorLocation(), DesiredPoint);
			if (Dist < BestDist && FMath::Abs(It->GetActorLocation().Z - DesiredPoint.Z) < 500.f)
			{
				BestDist = Dist;
				Best = *It;
			}
		}
		if (!Best)
		{
			return Refuse(ESelvaActionResult::Invalid, TEXT("Uniquement sur un emplacement de barricade, à l'entrée d'une grotte"));
		}
		Result.Location = QuantizePoint(Best->GetActorLocation() - FVector(0.f, 0.f, Best->Height / 2.f));
		Result.bSnapped = true;
		Result.SnapYaw = FMath::RoundToInt(FRotator::NormalizeAxis(Best->GetActorRotation().Yaw));
		for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
		{
			if (!It->IsPreview() && !It->IsRemoved() && !IgnoredActors.Contains(*It) && FVector::Dist(It->GetActorLocation(), Result.Location) < 150.f)
			{
				return Refuse(ESelvaActionResult::Obstructed, TEXT("Cet emplacement a déjà sa barricade"));
			}
		}
		Result.bValid = true;
		Result.Code = ESelvaActionResult::Ok;
		return Result;
	}

	// Aimantation (construction v2) : près d'un point d'accroche d'une structure existante, la pièce s'y
	// cale (place et angle imposés) sans contrôle de sol : on bâtit sur les fondations, les murs, à l'étage.
	if (Recipe->SnapRole != ESelvaSnapRole::None)
	{
		FVector SnapLocation;
		int32 SnapYaw = 0;
		if (FindSnap(World, Recipe, DesiredPoint, YawDegrees, IgnoredActors, SnapLocation, SnapYaw))
		{
			Result.Location = SnapLocation;
			Result.bSnapped = true;
			Result.SnapYaw = SnapYaw;
			// Place déjà prise par une pièce du même genre.
			const bool bEdgeLike = Recipe->SnapRole == ESelvaSnapRole::Wall || Recipe->SnapRole == ESelvaSnapRole::Edge;
			for (TActorIterator<ASelvaBuildSite> It(World); It; ++It)
			{
				const ASelvaBuildSite* Other = *It;
				if (Other->IsPreview() || Other->IsRemoved() || IgnoredActors.Contains(Other) || !Other->GetRecipe()
					|| FVector::Dist(Other->GetActorLocation(), SnapLocation) > 30.f)
				{
					continue;
				}
				const ESelvaSnapRole OtherRole = Other->GetRecipe()->SnapRole;
				const bool bOtherEdgeLike = OtherRole == ESelvaSnapRole::Wall || OtherRole == ESelvaSnapRole::Edge;
				if (OtherRole == Recipe->SnapRole || (bEdgeLike && bOtherEdgeLike))
				{
					return Refuse(ESelvaActionResult::Obstructed, TEXT("Place déjà prise"));
				}
			}
			// Obstacles hors constructions (arbres, rochers), dans une emprise un peu réduite.
			const FQuat SnapRotation = FRotator(0.f, static_cast<float>(SnapYaw), 0.f).Quaternion();
			const FVector SnapExtent = Recipe->FootprintExtent * FVector(0.85f, 0.85f, 0.9f);
			const FVector SnapCenter = SnapLocation + SnapRotation.RotateVector(FVector(Recipe->FootprintOffset.X, Recipe->FootprintOffset.Y, 0.f))
				+ FVector(0.f, 0.f, Recipe->FootprintExtent.Z + 10.f);
			FCollisionObjectQueryParams SnapObjects;
			SnapObjects.AddObjectTypesToQuery(ECC_WorldStatic);
			SnapObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
			FCollisionQueryParams SnapParams(SCENE_QUERY_STAT(SelvaSnapPlacement), false);
			SnapParams.AddIgnoredActors(IgnoredActors);
			TArray<FOverlapResult> SnapOverlaps;
			World->OverlapMultiByObjectType(SnapOverlaps, SnapCenter, SnapRotation, SnapObjects, FCollisionShape::MakeBox(SnapExtent), SnapParams);
			for (const FOverlapResult& Overlap : SnapOverlaps)
			{
				const AActor* Other = Overlap.GetActor();
				if (!Other || Other->IsA<ASelvaBuildSite>() || Other->IsA<ASelvaLog>() || Other->IsA<ASelvaRock>() || Other->IsA<APawn>() || IsGroundActor(Other))
				{
					continue;
				}
				UE_LOG(LogSelva, Verbose, TEXT("[Construction] aimantation de %s gênée par %s (%s)"), *Recipe->RecipeId.ToString(),
					*Other->GetName(), Overlap.GetComponent() ? *Overlap.GetComponent()->GetName() : TEXT("?"));
				return Refuse(ESelvaActionResult::Obstructed, TEXT("Obstrué (arbre, rocher...)"));
			}
			Result.bValid = true;
			Result.Code = ESelvaActionResult::Ok;
			return Result;
		}
		if (Recipe->SnapRole == ESelvaSnapRole::Floor)
		{
			return Refuse(ESelvaActionResult::Invalid, TEXT("Se pose sur le haut d'un mur ou contre un autre plancher"));
		}
	}

	// Sol : trace au centre puis aux 4 coins de l'emprise (canal WorldStatic : ignore le feuillage).
	// La trace part d'un peu au-dessus de la tête du constructeur (et non du point visé) : elle
	// démarre ainsi À L'INTÉRIEUR d'un tronc ou d'un rocher haut au lieu de se poser dessus.
	// Les bûches au sol et les joueurs sont traversés ; le premier objet restant doit être un SOL
	// naturel (terrain), jamais un rocher, une bûche ou une construction.
	const float MinNormalZ = FMath::Cos(FMath::DegreesToRadians(Recipe->MaxSlopeDegrees));
	const float TraceTopZ = FMath::RoundToFloat(FMath::Max(BuilderLocation.Z, DesiredPoint.Z)) + 150.f;
	enum class EGround : uint8 { Ok, None, Penetrating, NotGround };
	auto TraceGround = [&](const FVector& Point, FHitResult& OutHit)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPlacementGround), false);
		Params.AddIgnoredActors(IgnoredActors);
		const FVector Start(Point.X, Point.Y, TraceTopZ);
		const FVector End(Point.X, Point.Y, TraceTopZ - 900.f);
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			if (!World->LineTraceSingleByChannel(OutHit, Start, End, ECC_WorldStatic, Params))
			{
				return EGround::None;
			}
			const AActor* HitActor = OutHit.GetActor();
			if (HitActor && (HitActor->IsA<ASelvaLog>() || HitActor->IsA<ASelvaRock>() || HitActor->IsA<APawn>()))
			{
				Params.AddIgnoredActor(HitActor);
				continue;
			}
			if (OutHit.bStartPenetrating)
			{
				return EGround::Penetrating;
			}
			return IsGroundActor(HitActor) ? EGround::Ok : EGround::NotGround;
		}
		return EGround::None;
	};
	auto RefuseGround = [&](EGround Ground)
	{
		return Ground == EGround::Penetrating ? Refuse(ESelvaActionResult::Obstructed, TEXT("Obstrué (arbre, rocher...)"))
			: Ground == EGround::NotGround ? Refuse(ESelvaActionResult::NotGround, TEXT("Uniquement sur le sol (pas sur un rocher, une bûche ou une construction)"))
			: Refuse(ESelvaActionResult::NotGround, TEXT("Pas de sol"));
	};

	FHitResult CenterHit;
	const EGround CenterGround = TraceGround(DesiredPoint, CenterHit);
	if (CenterGround != EGround::Ok)
	{
		return RefuseGround(CenterGround);
	}
	Result.Location = CenterHit.ImpactPoint;

	const FQuat Rotation = FRotator(0.f, static_cast<float>(YawDegrees), 0.f).Quaternion();
	const FVector Extent = Recipe->FootprintExtent;
	const FVector FootCenter = Result.Location + Rotation.RotateVector(FVector(Recipe->FootprintOffset.X, Recipe->FootprintOffset.Y, 0.f));
	if (CenterHit.ImpactNormal.Z < MinNormalZ)
	{
		return Refuse(ESelvaActionResult::TooSteep, TEXT("Sol trop pentu"));
	}
	for (const FVector2D Corner : { FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(-1, -1) })
	{
		const FVector Point = FootCenter + Rotation.RotateVector(FVector(Corner.X * Extent.X, Corner.Y * Extent.Y, 0.f));
		FHitResult Hit;
		const EGround Ground = TraceGround(Point, Hit);
		if (Ground != EGround::Ok)
		{
			return RefuseGround(Ground);
		}
		if (Hit.ImpactNormal.Z < MinNormalZ || FMath::Abs(Hit.ImpactPoint.Z - Result.Location.Z) > Recipe->MaxHeightVariation)
		{
			return Refuse(ESelvaActionResult::TooSteep);
		}
	}

	// Obstacles : boîte de l'emprise, soulevée. Le sol, les bûches, les joueurs et les aperçus sont
	// ignorés (un joueur dans l'emprise n'empêche pas de poser le plan : la pièce attendra qu'il
	// s'écarte pour devenir solide).
	const float Lift = 15.f;
	const FVector BoxCenter = FootCenter + FVector(0.f, 0.f, Extent.Z + Lift);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPlacement), false);
	Params.AddIgnoredActors(IgnoredActors);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, BoxCenter, Rotation, Objects, FCollisionShape::MakeBox(Extent), Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const AActor* Other = Overlap.GetActor();
		if (!Other || Other->IsA<ASelvaLog>() || Other->IsA<ASelvaRock>() || Other->IsA<APawn>() || IsGroundActor(Other))
		{
			continue;
		}
		if (const ASelvaBuildSite* OtherSite = Cast<ASelvaBuildSite>(Other))
		{
			if (OtherSite->IsPreview() || OtherSite->IsRemoved())
			{
				continue;
			}
			return Refuse(ESelvaActionResult::Obstructed, TEXT("Obstrué (autre construction)"));
		}
		return Refuse(ESelvaActionResult::Obstructed, TEXT("Obstrué (arbre, rocher...)"));
	}

	Result.bValid = true;
	Result.Code = ESelvaActionResult::Ok;
	return Result;
}

// ---------------------------------------------------------------------------------------
// Structures terminées : stockage, porte, couchage, feu ; démontage
// ---------------------------------------------------------------------------------------

void ASelvaBuildSite::ResolveRecipe()
{
	if (!RecipeId.IsNone() && (!Recipe || Recipe->GetRecipeId() != RecipeId))
	{
		Recipe = SelvaBuild::Find(RecipeId);
		if (!Recipe)
		{
			UE_LOG(LogSelva, Warning, TEXT("%s : recette inconnue « %s »"), *GetName(), *RecipeId.ToString());
		}
	}
}

ESelvaStructureFunction ASelvaBuildSite::GetActiveFunction() const
{
	return Recipe && !bPreview && IsComplete() ? Recipe->Function : ESelvaStructureFunction::None;
}

int32 ASelvaBuildSite::GetStorageCapacity() const
{
	return Recipe && Recipe->Function == ESelvaStructureFunction::Storage ? FMath::Max(1, Recipe->StorageCapacity) : 0;
}

void ASelvaBuildSite::SpawnRefund(const TArray<TPair<ESelvaResource, int32>>& Refund)
{
	// Bûches : une par unité, en cercle autour de la structure. Autres ressources : une pile chacune.
	int32 Total = 0;
	for (const TPair<ESelvaResource, int32>& Entry : Refund)
	{
		Total += SelvaResources::IsCarriedInHands(Entry.Key) ? Entry.Value : 1;
	}
	const float Radius = Recipe ? FMath::Clamp(FMath::Max(Recipe->FootprintExtent.X, Recipe->FootprintExtent.Y) * 0.6f, 90.f, 160.f) : 90.f;
	UWorld* World = GetWorld();
	int32 Spawned = 0;
	for (const TPair<ESelvaResource, int32>& Entry : Refund)
	{
		const int32 Spots = SelvaResources::IsCarriedInHands(Entry.Key) ? Entry.Value : (Entry.Value > 0 ? 1 : 0);
		for (int32 Unit = 0; Unit < Spots; ++Unit, ++Spawned)
		{
			const float Angle = 2.f * PI * Spawned / FMath::Max(1, Total);
			FVector Spot = GetActorLocation() + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius + FVector(0.f, 0.f, 200.f);
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaRefund), false, this);
			if (World->LineTraceSingleByChannel(Hit, Spot, Spot - FVector(0.f, 0.f, 800.f), ECC_WorldStatic, Params))
			{
				Spot = Hit.ImpactPoint;
			}
			const float Yaw = FMath::RadiansToDegrees(Angle);
			if (Entry.Key == ESelvaResource::Log)
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				World->SpawnActor<ASelvaLog>(ASelvaLog::StaticClass(), Spot + FVector(0.f, 0.f, 16.f), FRotator(0.f, Yaw + 90.f, 0.f), SpawnParams);
			}
			else
			{
				// Roches : une par emplacement ; le reste : une pile.
				SelvaResources::SpawnOnGround(World, Entry.Key, Entry.Key == ESelvaResource::Rock ? 1 : Entry.Value, Spot, Yaw);
			}
		}
	}
}

ESelvaActionResult ASelvaBuildSite::Dismantle()
{
	if (!HasAuthority() || bPreview || bRemoved || !Recipe)
	{
		return ESelvaActionResult::Invalid;
	}
	if (!IsComplete())
	{
		return CancelAndRefund();
	}
	bRemoved = true;
	GetWorldTimerManager().ClearTimer(SolidifyTimer);

	// Restitution partielle : la moitié du coût (arrondie au-dessus), réduite si la structure est abîmée,
	// plus tout ce qui était rangé (râtelier, coffre, séchoir).
	const float HealthPct = State && State->GetMaxHealth() > 0.f && State->GetHealth() > 0.f ? FMath::Clamp(State->GetHealth() / State->GetMaxHealth(), 0.f, 1.f) : 1.f;
	TArray<TPair<ESelvaResource, int32>> Refund;
	for (const FSelvaResourceAmount& Cost : Recipe->GetTotalCost())
	{
		const int32 Back = FMath::CeilToInt(Cost.Count * DismantleRefundRatio * HealthPct - KINDA_SMALL_NUMBER);
		if (Back > 0)
		{
			Refund.Emplace(Cost.Resource, Back);
		}
	}
	if (StoredUnits > 0)
	{
		TPair<ESelvaResource, int32>* Existing = Refund.FindByPredicate([this](const TPair<ESelvaResource, int32>& E) { return E.Key == Recipe->StorageResource; });
		if (Existing)
		{
			Existing->Value += StoredUnits;
		}
		else
		{
			Refund.Emplace(Recipe->StorageResource, StoredUnits);
		}
	}
	int32 Total = 0;
	for (const TPair<ESelvaResource, int32>& Entry : Refund)
	{
		Total += Entry.Value;
	}
	if (Campfire)
	{
		Campfire->ServerDropContents(); // ce qui cuisait tombe au sol
	}
	if (State)
	{
		State->DropContents();
	}
	SpawnRefund(Refund);
	UE_LOG(LogSelva, Log, TEXT("Structure %s (%s) démontée : %d unité(s) rendue(s)"), *GetName(), *RecipeId.ToString(), Total);
	FlushNetDormancy();
	Destroy();
	return ESelvaActionResult::Ok;
}

void ASelvaBuildSite::BurnDown()
{
	if (!HasAuthority() || bPreview || bRemoved || !Recipe)
	{
		return;
	}
	bRemoved = true;
	GetWorldTimerManager().ClearTimer(SolidifyTimer);
	if (Campfire)
	{
		Campfire->ServerDropContents();
	}
	if (State)
	{
		State->DropContents();
	}
	UE_LOG(LogSelva, Log, TEXT("Structure %s (%s) détruite par le feu"), *GetName(), *RecipeId.ToString());
	FlushNetDormancy();
	Destroy();
}

bool ASelvaBuildSite::IsFlammable() const
{
	if (bPreview || bRemoved || !Recipe || Recipe->Function == ESelvaStructureFunction::Fire)
	{
		return false;
	}
	return Recipe->GetTotalCost(ESelvaResource::Log) > 0 || Recipe->GetTotalCost(ESelvaResource::Stick) > 0;
}

ESelvaActionResult ASelvaBuildSite::StoreUnit()
{
	if (!HasAuthority() || bRemoved || GetActiveFunction() != ESelvaStructureFunction::Storage)
	{
		return ESelvaActionResult::Invalid;
	}
	if (StoredUnits >= GetStorageCapacity())
	{
		return ESelvaActionResult::StorageFull;
	}
	++StoredUnits;
	if (const AGameStateBase* GameState = GetWorld()->GetGameState())
	{
		LastProgressServerTime = GameState->GetServerWorldTimeSeconds();
	}
	MarkStateChanged();
	RefreshFunctionVisual();
	return ESelvaActionResult::Ok;
}

ESelvaActionResult ASelvaBuildSite::TakeUnit()
{
	if (!HasAuthority() || bRemoved || GetActiveFunction() != ESelvaStructureFunction::Storage)
	{
		return ESelvaActionResult::Invalid;
	}
	if (StoredUnits <= 0)
	{
		return ESelvaActionResult::StorageEmpty;
	}
	--StoredUnits;
	MarkStateChanged();
	RefreshFunctionVisual();
	return ESelvaActionResult::Ok;
}

ESelvaActionResult ASelvaBuildSite::ToggleDoor()
{
	if (!HasAuthority() || bRemoved || GetActiveFunction() != ESelvaStructureFunction::Door)
	{
		return ESelvaActionResult::Invalid;
	}
	bDoorOpen = !bDoorOpen;
	MarkStateChanged();
	RefreshFunctionVisual();
	return ESelvaActionResult::Ok;
}

void ASelvaBuildSite::OnRep_Function()
{
	if (HasActorBegunPlay())
	{
		RefreshFunctionVisual();
	}
}

void ASelvaBuildSite::RefreshFunctionVisual()
{
	if (!Recipe || bPreview || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const ESelvaStructureFunction Function = GetActiveFunction();

	// Porte : battants tournés autour de la charnière quand elle est ouverte.
	if (Recipe->Function == ESelvaStructureFunction::Door)
	{
		const bool bOpen = Function == ESelvaStructureFunction::Door && bDoorOpen;
		const FTransform Swing = FTransform(-Recipe->DoorHinge) * FTransform(FRotator(0.f, bOpen ? Recipe->DoorOpenYaw : 0.f, 0.f)) * FTransform(Recipe->DoorHinge);
		const FVector RightHinge(Recipe->DoorHinge.X, -Recipe->DoorHinge.Y, Recipe->DoorHinge.Z);
		const FTransform SwingRight = FTransform(-RightHinge) * FTransform(FRotator(0.f, bOpen ? -Recipe->DoorOpenYaw : 0.f, 0.f)) * FTransform(RightHinge);
		for (int32 Index = 0; Index < Meshes.Num(); ++Index)
		{
			const FSelvaStructurePiece& Piece = Recipe->Pieces[MeshPiece[Index]];
			if (!Piece.bDoorLeaf || !Piece.Meshes.IsValidIndex(MeshDef[Index]))
			{
				continue;
			}
			const FTransform Placed = Piece.Meshes[MeshDef[Index]].Transform * (Piece.bDoorLeafRight ? SwingRight : Swing);
			Meshes[Index]->SetRelativeLocationAndRotation(Placed.GetLocation(), Placed.GetRotation());
		}
	}

	// Stockage : une bûche visible par unité rangée, en couches.
	const int32 WantedStored = Function == ESelvaStructureFunction::Storage ? FMath::Min(StoredUnits, GetStorageCapacity()) : 0;
	if (StoredMeshes.Num() != WantedStored)
	{
		const ESelvaResource StoredRes = Recipe->StorageResource;
		UStaticMesh* LogMesh = StoredRes == ESelvaResource::Log ? SelvaBuild::GetLogMesh()
			: LoadObject<UStaticMesh>(nullptr, StoredRes == ESelvaResource::Stone ? SelvaShapes::SpherePath : SelvaShapes::CylinderPath);
		while (StoredMeshes.Num() < WantedStored)
		{
			const int32 Unit = StoredMeshes.Num();
			const int32 PerLayer = FMath::Max(1, Recipe->StoragePerLayer);
			// Couches décalées d'une demi-bûche pour s'empiler dans les creux.
			const int32 Layer = Unit / PerLayer;
			const float Shift = (Layer % 2) ? Recipe->StorageStep.Y * 0.5f : 0.f;
			const FVector Center = Recipe->StorageOrigin + FVector(Recipe->StorageStep.X * (Unit % PerLayer), Recipe->StorageStep.Y * (Unit % PerLayer) + Shift, Recipe->StorageStep.Z * Layer);
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(this);
			Mesh->SetupAttachment(GetRootComponent());
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(LogMesh);
			if (StoredRes == ESelvaResource::Log)
			{
				Mesh->SetRelativeTransform(SelvaBuild::FitAlong(LogMesh, Center - FVector(70.f, 0.f, 0.f), Center + FVector(70.f, 0.f, 0.f), 28.f));
			}
			else if (StoredRes == ESelvaResource::Stone)
			{
				Mesh->SetRelativeTransform(FTransform(FRotator(0.f, 37.f * Unit, 0.f), Center, FVector(0.2f, 0.17f, 0.13f)));
			}
			else
			{
				// Bâtons debout, serrés.
				Mesh->SetRelativeTransform(SelvaBuild::FitAlong(LogMesh, Center, Center + FVector(4.f, 0.f, 90.f), 6.f));
			}
			Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block); // visable : E sur le tas range ou reprend
			Mesh->RegisterComponent();
			SelvaBuild::ApplyLook(Mesh, LogMesh, StoredRes == ESelvaResource::Stone ? FLinearColor(0.42f, 0.41f, 0.38f)
				: StoredRes == ESelvaResource::Stick ? FLinearColor(0.36f, 0.24f, 0.13f) : FLinearColor(0.24f, 0.13f, 0.06f), 0.95f);
			StoredMeshes.Add(Mesh);
		}
		while (StoredMeshes.Num() > WantedStored)
		{
			if (UStaticMeshComponent* Mesh = StoredMeshes.Pop())
			{
				Mesh->DestroyComponent();
			}
		}
	}

	// Feu de camp : flammes, lumière et cuisson (actif seulement pour un feu terminé).
	if (Campfire)
	{
		Campfire->RefreshVisual();
	}
}

// ---------------------------------------------------------------------------------------
// Construction v2 : dégâts, aimantation
// ---------------------------------------------------------------------------------------

float ASelvaBuildSite::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || bPreview || bRemoved || !State || DamageAmount <= 0.f)
	{
		return 0.f;
	}
	// Pas de tir ami sur les bases : les coups des joueurs (hache, armes) ne les abîment pas.
	if (Cast<APlayerController>(EventInstigator))
	{
		return 0.f;
	}
	return State->ApplyStructureDamage(DamageAmount, DamageCauser);
}

void ASelvaBuildSite::DestroyByDamage(AActor* By)
{
	if (!HasAuthority() || bPreview || bRemoved)
	{
		return;
	}
	bRemoved = true;
	GetWorldTimerManager().ClearTimer(SolidifyTimer);
	if (Campfire)
	{
		Campfire->ServerDropContents();
	}
	if (State)
	{
		State->DropContents();
	}
	// Ce qui était rangé (râtelier, porte-bâtons...) tombe au sol ; la structure elle-même est perdue.
	if (StoredUnits > 0 && Recipe)
	{
		TArray<TPair<ESelvaResource, int32>> Stored;
		Stored.Emplace(Recipe->StorageResource, StoredUnits);
		SpawnRefund(Stored);
	}
	UE_LOG(LogSelva, Log, TEXT("Structure %s (%s) détruite par %s"), *GetName(), *RecipeId.ToString(), *GetNameSafe(By));
	FlushNetDormancy();
	Destroy();
}

void ASelvaBuildSite::GetSnapSockets(TArray<FSelvaSnapSocket>& Out) const
{
	if (!Recipe || bPreview || bRemoved || PiecesBuilt <= 0)
	{
		return;
	}
	const FTransform Xf(FRotator(0.f, GetActorRotation().Yaw, 0.f), GetActorLocation());
	const float BaseYaw = GetActorRotation().Yaw;
	const float Top = Recipe->SnapTopZ;
	constexpr float Cell = 300.f;
	auto Bit = [](ESelvaSnapRole SnapRole) { return 1u << static_cast<uint32>(SnapRole); };
	auto Add = [&](const FVector& Local, float LocalYaw, uint32 Accepts, bool bAnyQuarter, bool bFlip)
	{
		FSelvaSnapSocket& Socket = Out.AddDefaulted_GetRef();
		Socket.Location = Xf.TransformPosition(Local);
		Socket.Yaw = FRotator::NormalizeAxis(BaseYaw + LocalYaw);
		Socket.Accepts = Accepts;
		Socket.bAnyQuarter = bAnyQuarter;
		Socket.bFlip = bFlip;
	};
	switch (Recipe->SnapRole)
	{
	case ESelvaSnapRole::Foundation:
	case ESelvaSnapRole::Floor:
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector Dir = FRotator(0.f, 90.f * Side, 0.f).Vector();
			// Bord : mur ou portail, face avant tournée vers l'extérieur (retournable).
			Add(Dir * (Cell * 0.5f) + FVector(0.f, 0.f, Top), 90.f * Side, Bit(ESelvaSnapRole::Wall) | Bit(ESelvaSnapRole::Edge), false, true);
			// Voisine : même rôle, même niveau.
			Add(Dir * Cell, 0.f, Bit(Recipe->SnapRole), false, false);
		}
		Add(FVector(0.f, 0.f, Top), 0.f, Bit(ESelvaSnapRole::Stairs), true, false);
		break;
	case ESelvaSnapRole::Wall:
		Add(FVector(0.f, 0.f, Top), 0.f, Bit(ESelvaSnapRole::Wall), false, true);
		Add(FVector(Cell * 0.5f, 0.f, Top), 0.f, Bit(ESelvaSnapRole::Floor), false, false);
		Add(FVector(-Cell * 0.5f, 0.f, Top), 0.f, Bit(ESelvaSnapRole::Floor), false, false);
		break;
	default:
		break;
	}
}

bool ASelvaBuildSite::FindSnap(const UWorld* World, const USelvaStructureRecipe* Recipe, const FVector& DesiredPoint, int32 YawDegrees,
	const TArray<const AActor*>& IgnoredActors, FVector& OutLocation, int32& OutYaw)
{
	if (!World || !Recipe || Recipe->SnapRole == ESelvaSnapRole::None)
	{
		return false;
	}
	const uint32 MyBit = 1u << static_cast<uint32>(Recipe->SnapRole);
	float BestDist = TNumericLimits<float>::Max();
	bool bFound = false;
	TArray<FSelvaSnapSocket> Sockets;
	for (TActorIterator<ASelvaBuildSite> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const ASelvaBuildSite* Site = *It;
		if (Site->IsPreview() || Site->IsRemoved() || IgnoredActors.Contains(Site) || FVector::Dist2D(Site->GetActorLocation(), DesiredPoint) > 900.f)
		{
			continue;
		}
		Sockets.Reset();
		Site->GetSnapSockets(Sockets);
		for (const FSelvaSnapSocket& Socket : Sockets)
		{
			if (!(Socket.Accepts & MyBit))
			{
				continue;
			}
			const float Dist2D = FVector::Dist2D(Socket.Location, DesiredPoint);
			const float DZ = FMath::Abs(Socket.Location.Z - DesiredPoint.Z);
			if (Dist2D > 160.f || DZ > 260.f)
			{
				continue;
			}
			const float Dist = Dist2D + DZ * 0.25f;
			// Égalité (deux structures offrent le même point) : on garde la première, ordre stable.
			if (Dist < BestDist - 0.01f)
			{
				BestDist = Dist;
				bFound = true;
				OutLocation = QuantizePoint(Socket.Location);
				float Yaw = Socket.Yaw;
				if (Socket.bAnyQuarter)
				{
					const float Delta = FRotator::NormalizeAxis(static_cast<float>(YawDegrees) - Socket.Yaw);
					Yaw = Socket.Yaw + 90.f * FMath::RoundToFloat(Delta / 90.f);
				}
				else if (Socket.bFlip && FMath::Abs(FRotator::NormalizeAxis(static_cast<float>(YawDegrees) - Socket.Yaw)) > 90.f)
				{
					Yaw = Socket.Yaw + 180.f;
				}
				OutYaw = FMath::RoundToInt(FRotator::NormalizeAxis(Yaw));
			}
		}
	}
	return bFound;
}

ASelvaBuildSite* ASelvaBuildSite::FindBarricadeOn(const AActor* Socket)
{
	const ASelvaBarricadeSocket* Barricade = Cast<ASelvaBarricadeSocket>(Socket);
	if (!Barricade || !Barricade->GetWorld())
	{
		return nullptr;
	}
	for (TActorIterator<ASelvaBuildSite> It(Barricade->GetWorld()); It; ++It)
	{
		if (!It->IsPreview() && !It->IsRemoved() && It->GetRecipeId() == TEXT("Barricade")
			&& FVector::Dist(Barricade->GetActorLocation() - FVector(0.f, 0.f, Barricade->Height / 2.f), It->GetActorLocation()) < 150.f)
		{
			return *It;
		}
	}
	return nullptr;
}
