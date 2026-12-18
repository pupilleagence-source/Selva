// Selva - mini-boss de la cache de la cascade : l'Aïeule (voir l'en-tête).

#include "SelvaAieule.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "SelvaAITypes.h"
#include "SelvaArrow.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaFireDamageType.h"
#include "SelvaHealthComponent.h"
#include "SelvaSporeCloud.h"

// ---------------------------------------------------------------------------------------------
// Fiche
// ---------------------------------------------------------------------------------------------

USelvaEnemyArchetype* SelvaAieule::GetArchetype()
{
	static TStrongObjectPtr<USelvaEnemyArchetype> Aieule;
	if (!Aieule.IsValid())
	{
		const USelvaEnemyArchetype* Base = USelvaEnemyArchetype::GetBuiltIn(TEXT("entrelacs"));
		USelvaEnemyArchetype* A = DuplicateObject<USelvaEnemyArchetype>(Base, GetTransientPackage(), TEXT("SelvaArchetype_Aieule"));
		A->BuiltInId = TEXT("aieule");
		A->DisplayName = NSLOCTEXT("Selva", "Aieule", "L'Aïeule");
		A->bImpressive = true;
		A->MaxHealth = 600.f;               // remplacée par l'arène selon le nombre de joueurs
		A->Height = Base->Height * 2.5f;
		A->WalkSpeed = 180.f;
		A->RunSpeed = 650.f;                // plus vive que ses petites au sol
		A->BurstSpeed = 1150.f;             // charges
		A->AttackRange = 230.f;             // morsures
		A->AttackDamage = 28.f;
		A->AttackWindup = 0.45f;
		A->AttackRecovery = 0.5f;
		A->AttackCooldown = 1.4f;
		A->StaggerDuration = 0.1f;
		A->SightRadius = 4000.f;
		A->LoseSightRadius = 4500.f;
		A->HearingRange = 4000.f;
		A->WanderRadius = 600.f;
		A->SporeRadius = 500.f;
		A->MinSurfaceTier = 99;             // ne sort jamais
		A->BodyColor = Base->BodyColor * 0.5f;
		// Peau plus sombre ; les champignons gardent leur couleur.
		for (FSelvaShapeSpec& Shape : A->Shapes)
		{
			if (Shape.Part != TEXT("fungus"))
			{
				Shape.Color = Shape.Color * 0.55f;
			}
		}
		// Ventre couvert de cocons de sève (sous le torse couché).
		const FLinearColor Cocoon(0.55f, 0.5f, 0.32f);
		const FVector CocoonAt[] = { FVector(20.f, 8.f, -62.f), FVector(0.f, -10.f, -63.f), FVector(-18.f, 6.f, -62.f), FVector(-34.f, -6.f, -60.f), FVector(36.f, -4.f, -60.f) };
		for (const FVector& At : CocoonAt)
		{
			FSelvaShapeSpec C;
			C.Shape = ESelvaShapeKind::Sphere;
			C.Location = At;
			C.Rotation = FRotator(0.f, At.X * 4.f, 90.f);
			C.Scale = FVector(0.1f, 0.1f, 0.16f);
			C.Color = Cocoon;
			A->Shapes.Add(C);
		}
		Aieule.Reset(A);
	}
	return Aieule.Get();
}

namespace
{
	const FLinearColor MooringColor(0.14f, 0.08f, 0.04f);

	FTransform CylinderBetween(const FVector& A, const FVector& B, float Thickness)
	{
		const FVector Dir = B - A;
		const float Length = FMath::Max(Dir.Size(), 1.f);
		return FTransform(FRotationMatrix::MakeFromZ(Dir / Length).Rotator(), (A + B) * 0.5f, FVector(Thickness / 100.f, Thickness / 100.f, Length / 100.f));
	}
}

// ---------------------------------------------------------------------------------------------
// Amarre
// ---------------------------------------------------------------------------------------------

ASelvaAieuleMooring::ASelvaAieuleMooring()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetCanBeDamaged(true);
	Tags.Add(TEXT("SelvaCible")); // les armes de mêlée la frappent

	Root = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	Root->SetStaticMesh(Cylinder.Object);
	Root->SetCollisionObjectType(ECC_WorldDynamic);
	Root->SetCollisionResponseToAllChannels(ECR_Block);
	Root->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore); // on passe dessous ou à travers, pas de piège
	Root->SetCanEverAffectNavigation(false);
	Root->SetMobility(EComponentMobility::Movable);
}

void ASelvaAieuleMooring::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaAieuleMooring, PointA);
	DOREPLIFETIME(ASelvaAieuleMooring, PointB);
	DOREPLIFETIME(ASelvaAieuleMooring, bCut);
	DOREPLIFETIME(ASelvaAieuleMooring, Health);
}

void ASelvaAieuleMooring::Setup(ASelvaAieuleArena* InArena, int32 InIndex, const FVector& A, const FVector& B, float InHealth)
{
	Arena = InArena;
	Index = InIndex;
	PointA = A;
	PointB = B;
	Health = InHealth;
	bCut = false;
	ForceNetUpdate();
	RebuildVisual();
}

FVector ASelvaAieuleMooring::GetClosestPoint(const FVector& From) const
{
	return FMath::ClosestPointOnSegment(From, FVector(PointA), FVector(PointB));
}

float ASelvaAieuleMooring::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || bCut || DamageAmount <= 0.f)
	{
		return 0.f;
	}
	const bool bFire = DamageEvent.DamageTypeClass && DamageEvent.DamageTypeClass->IsChildOf(USelvaFireDamageType::StaticClass());
	// Coupée de près seulement : le pion lui-même porte le coup, à portée de lame (pas une flèche, pas une balle de loin).
	const bool bMelee = DamageCauser && DamageCauser->IsA<APawn>() && FVector::Dist(DamageCauser->GetActorLocation(), GetClosestPoint(DamageCauser->GetActorLocation())) < MeleeReach;
	if (!bFire && !bMelee)
	{
		UE_LOG(LogSelva, Log, TEXT("[Aïeule] amarre %d : %s n'y fait rien (de loin)"), Index, *GetNameSafe(DamageCauser));
		return 0.f;
	}
	Health = FMath::Max(0.f, Health - DamageAmount);
	ForceNetUpdate();
	UE_LOG(LogSelva, Log, TEXT("[Aïeule] amarre %d entaillée (%.0f restants)"), Index, Health);
	if (Health <= 0.f)
	{
		SetCut(true, true);
	}
	return DamageAmount;
}

void ASelvaAieuleMooring::SetCut(bool bNew, bool bNotify)
{
	if (!HasAuthority() || bCut == bNew)
	{
		return;
	}
	bCut = bNew;
	ForceNetUpdate();
	RebuildVisual();
	UE_LOG(LogSelva, Log, TEXT("[Aïeule] amarre %d %s"), Index, bCut ? TEXT("coupée") : TEXT("rétablie"));
	if (bCut && bNotify && Arena.IsValid())
	{
		Arena->OnMooringCut(Index);
	}
}

void ASelvaAieuleMooring::OnRep_Shape()
{
	RebuildVisual();
}

void ASelvaAieuleMooring::RebuildVisual()
{
	for (UStaticMeshComponent* Stump : Stumps)
	{
		if (Stump)
		{
			Stump->DestroyComponent();
		}
	}
	Stumps.Reset();
	const FVector A = PointA;
	const FVector B = PointB;
	if (A.Equals(B))
	{
		return;
	}
	if (!bCut)
	{
		Root->SetWorldTransform(CylinderBetween(A, B, 45.f));
		Root->SetVisibility(true);
		Root->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		SelvaShapes::ApplyColor(Root, MooringColor);
		return;
	}
	// Coupée : deux bouts pendent de leurs ancrages.
	Root->SetVisibility(false);
	Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (const FVector& End : { A, B })
	{
		const FVector Tip = End + (((A + B) * 0.5f) - End).GetSafeNormal() * 150.f - FVector(0.f, 0.f, 250.f);
		UStaticMeshComponent* Stump = NewObject<UStaticMeshComponent>(this);
		Stump->SetStaticMesh(Root->GetStaticMesh());
		Stump->SetupAttachment(Root);
		Stump->SetUsingAbsoluteScale(true);
		Stump->SetCollisionProfileName(TEXT("NoCollision"));
		Stump->RegisterComponent();
		Stump->SetWorldTransform(CylinderBetween(End, Tip, 35.f));
		SelvaShapes::ApplyColor(Stump, MooringColor);
		Stumps.Add(Stump);
	}
}

// ---------------------------------------------------------------------------------------------
// Arène
// ---------------------------------------------------------------------------------------------

ASelvaAieuleArena::ASelvaAieuleArena()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	USceneComponent* Scene = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Scene;
	Moorings = MakeDefaultMoorings(Radius, Height);
}

TArray<FSelvaMooringSpec> ASelvaAieuleArena::MakeDefaultMoorings(float InRadius, float InHeight)
{
	auto Wall = [InRadius](float AngleDeg, float Z)
	{
		const float Rad = FMath::DegreesToRadians(AngleDeg);
		return FVector(FMath::Cos(Rad) * InRadius, FMath::Sin(Rad) * InRadius, Z);
	};
	TArray<FSelvaMooringSpec> Out;
	FSelvaMooringSpec Ground;   // descend de la voûte jusqu'au sol : on la coupe à son pied
	Ground.Start = Wall(20.f, InHeight * 0.6f);
	Ground.End = Wall(20.f, 0.f) * 0.45f + FVector(0.f, 0.f, 60.f);
	Ground.From = TEXT("sol");
	Out.Add(Ground);
	FSelvaMooringSpec Gallery; // tendue en travers à hauteur de la galerie (+10 m)
	Gallery.Start = Wall(150.f, 1000.f);
	Gallery.End = Wall(230.f, 1050.f);
	Gallery.From = TEXT("galerie");
	Out.Add(Gallery);
	FSelvaMooringSpec Rock;    // part de la paroi à piolet (+7 m) vers le haut de la voûte
	Rock.Start = Wall(290.f, 700.f);
	Rock.End = FVector(0.f, 0.f, InHeight - 150.f);
	Rock.From = TEXT("paroi à piolet");
	Out.Add(Rock);
	return Out;
}

void ASelvaAieuleArena::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		SpawnMoorings();
		ApplySavedCuts();
	}
}

void ASelvaAieuleArena::SpawnMoorings()
{
	for (ASelvaAieuleMooring* M : SpawnedMoorings)
	{
		if (IsValid(M))
		{
			M->Destroy();
		}
	}
	SpawnedMoorings.Reset();
	const FTransform Frame = GetActorTransform();
	for (int32 I = 0; I < Moorings.Num(); ++I)
	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASelvaAieuleMooring* M = GetWorld()->SpawnActor<ASelvaAieuleMooring>(ASelvaAieuleMooring::StaticClass(), FTransform(Frame.GetLocation()), Params);
		if (M)
		{
			M->Setup(this, I, Frame.TransformPosition(Moorings[I].Start), Frame.TransformPosition(Moorings[I].End), MooringHealth);
			SpawnedMoorings.Add(M);
		}
	}
}

void ASelvaAieuleArena::ApplySavedCuts()
{
	for (int32 I = 0; I < SpawnedMoorings.Num(); ++I)
	{
		if (SpawnedMoorings[I])
		{
			SpawnedMoorings[I]->SetCut(bDefeated || (SavedCuts.IsValidIndex(I) && SavedCuts[I]), false);
		}
	}
}

int32 ASelvaAieuleArena::GetMooringsLeft() const
{
	int32 Left = 0;
	for (const ASelvaAieuleMooring* M : SpawnedMoorings)
	{
		Left += (M && !M->IsCut()) ? 1 : 0;
	}
	return Left;
}

bool ASelvaAieuleArena::IsInside(const FVector& Location, float Margin) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(Location);
	return FVector2D(Local.X, Local.Y).Size() <= Radius + Margin && Local.Z > -300.f - Margin && Local.Z < Height + Margin;
}

void ASelvaAieuleArena::GetPlayersInside(TArray<APawn*>& Out) const
{
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		if (SelvaAI::IsLivingPlayerPawn(*It) && IsInside(It->GetActorLocation()))
		{
			Out.Add(*It);
		}
	}
}

int32 ASelvaAieuleArena::GetPlayerCount() const
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	return FMath::Clamp(GameState ? GameState->PlayerArray.Num() : 1, 1, 8);
}

FVector ASelvaAieuleArena::RandomPerch() const
{
	// Deux fois sur trois un mur haut (au-dessus de la galerie), sinon la voûte, hors de portée.
	const float Angle = FMath::FRandRange(0.f, 2.f * PI);
	FVector Local;
	if (FMath::RandRange(0, 2) > 0)
	{
		Local = FVector(FMath::Cos(Angle) * (Radius - 250.f), FMath::Sin(Angle) * (Radius - 250.f), FMath::FRandRange(Height * 0.55f, Height - 250.f));
	}
	else
	{
		const float R = FMath::FRandRange(0.f, Radius * 0.6f);
		Local = FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, Height - 250.f);
	}
	return GetActorTransform().TransformPosition(Local);
}

ASelvaAieule* ASelvaAieuleArena::StartFight()
{
	if (!HasAuthority() || bDefeated || (IsValid(Boss) && !Boss->IsDead()))
	{
		return Boss;
	}
	const FVector Spawn = GetActorTransform().TransformPosition(FVector(0.f, 0.f, Height - 300.f));
	const FTransform Transform(GetActorRotation(), Spawn);
	ASelvaAieule* NewBoss = GetWorld()->SpawnActorDeferred<ASelvaAieule>(ASelvaAieule::StaticClass(), Transform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!NewBoss)
	{
		return nullptr;
	}
	NewBoss->SetArena(this);
	NewBoss->FinishSpawning(Transform);
	const int32 Players = GetPlayerCount();
	const float MaxHealth = BaseHealth * (1.f + HealthPerExtraPlayer * (Players - 1));
	NewBoss->GetHealth()->InitHealth(MaxHealth);
	Boss = NewBoss;
	// Partie rechargée sans amarre : le combat reprend au sol.
	Boss->SetPhase(GetMooringsLeft() > 0 ? ESelvaAieulePhase::Clinging : ESelvaAieulePhase::Ground);
	UE_LOG(LogSelva, Log, TEXT("[Aïeule] le combat commence : %.0f PV (%d joueur(s)), %d amarre(s)"), MaxHealth, Players, GetMooringsLeft());
	return Boss;
}

void ASelvaAieuleArena::OnMooringCut(int32 Index)
{
	SavedCuts.SetNum(FMath::Max(SavedCuts.Num(), Moorings.Num()));
	if (SavedCuts.IsValidIndex(Index))
	{
		SavedCuts[Index] = true;
	}
	if (IsValid(Boss) && !Boss->IsDead())
	{
		Boss->OnMooringCut();
	}
}

int32 ASelvaAieuleArena::CountAliveAdds() const
{
	int32 Alive = 0;
	for (const TWeakObjectPtr<ASelvaEnemyCharacter>& Add : Adds)
	{
		Alive += (Add.IsValid() && !Add->IsDead()) ? 1 : 0;
	}
	return Alive;
}

int32 ASelvaAieuleArena::SpawnAdds()
{
	const int32 Players = GetPlayerCount();
	const int32 Wanted = AddsByPlayers.IsEmpty() ? 1 : AddsByPlayers[FMath::Clamp(Players - 1, 0, AddsByPlayers.Num() - 1)];
	const int32 Missing = Wanted - CountAliveAdds();
	if (Missing <= 0)
	{
		return 0;
	}
	TArray<ASelvaEnemyCharacter*> Spawned;
	ASelvaEnemyCharacter::SpawnGroup(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 50.f), Missing, USelvaEnemyArchetype::GetBuiltIn(TEXT("entrelacs")),
		200.f, FMath::Max(Radius - 250.f, 300.f), &Spawned);
	Adds.RemoveAll([](const TWeakObjectPtr<ASelvaEnemyCharacter>& Add) { return !Add.IsValid() || Add->IsDead(); });
	for (ASelvaEnemyCharacter* Add : Spawned)
	{
		Adds.Add(Add);
	}
	UE_LOG(LogSelva, Log, TEXT("[Aïeule] envoie %d petite(s) Entrelacs"), Spawned.Num());
	return Spawned.Num();
}

void ASelvaAieuleArena::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || bDefeated)
	{
		return;
	}
	if (IsValid(Boss) && Boss->IsDead())
	{
		bDefeated = true;
		UE_LOG(LogSelva, Log, TEXT("[Aïeule] vaincue : elle ne reviendra pas"));
		return;
	}
	if (!IsValid(Boss))
	{
		TArray<APawn*> Inside;
		GetPlayersInside(Inside);
		if (!Inside.IsEmpty())
		{
			StartFight();
		}
	}
}

void ASelvaAieuleArena::ResetForTest()
{
	if (IsValid(Boss))
	{
		Boss->Destroy();
	}
	Boss = nullptr;
	for (const TWeakObjectPtr<ASelvaEnemyCharacter>& Add : Adds)
	{
		if (Add.IsValid())
		{
			Add->Destroy();
		}
	}
	Adds.Reset();
	bDefeated = false;
	SavedCuts.Reset();
	for (ASelvaAieuleMooring* M : SpawnedMoorings)
	{
		if (M)
		{
			M->Setup(this, M->GetIndex(), GetActorTransform().TransformPosition(Moorings[M->GetIndex()].Start),
				GetActorTransform().TransformPosition(Moorings[M->GetIndex()].End), MooringHealth);
		}
	}
}

void ASelvaAieuleArena::SerializeForSave(FArchive& Ar)
{
	bool bSavedDefeated = bDefeated;
	TArray<bool> Cuts;
	for (int32 I = 0; I < Moorings.Num(); ++I)
	{
		Cuts.Add(SpawnedMoorings.IsValidIndex(I) && SpawnedMoorings[I] && SpawnedMoorings[I]->IsCut());
	}
	Ar << bSavedDefeated << Cuts;
	if (Ar.IsLoading() && HasAuthority())
	{
		bDefeated = bSavedDefeated;
		SavedCuts = Cuts;
		ApplySavedCuts();
		if (bDefeated && IsValid(Boss))
		{
			Boss->Destroy();
			Boss = nullptr;
		}
	}
}

// ---------------------------------------------------------------------------------------------
// L'Aïeule
// ---------------------------------------------------------------------------------------------

ASelvaAieule::ASelvaAieule()
{
	ArchetypeId = TEXT("aieule");
	// Pas de cerveau tant qu'elle est accrochée : l'arène et ce Tick la mènent. Au sol, elle prend
	// le cerveau des Entrelacs.
	AutoPossessAI = EAutoPossessAI::Disabled;
	GetCharacterMovement()->bRunPhysicsWithNoController = true;
}

void ASelvaAieule::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaAieule, Phase);
}

void ASelvaAieule::SetPhase(ESelvaAieulePhase NewPhase)
{
	if (!HasAuthority())
	{
		return;
	}
	Phase = NewPhase;
	PhaseTime = 0.f;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	switch (Phase)
	{
	case ESelvaAieulePhase::Clinging:
	case ESelvaAieulePhase::Climbing:
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_Custom); // posée à la main sur les murs, sans gravité
		if (Arena.IsValid())
		{
			Perch = Arena->RandomPerch();
		}
		PerchPause = 0.f;
		SetStateTag(TAG_SelvaAI_State_Stalk);
		break;
	case ESelvaAieulePhase::Falling:
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_Falling);
		SetStateTag(TAG_SelvaAI_State_Stagger);
		break;
	case ESelvaAieulePhase::Stunned:
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_Walking);
		SetStateTag(TAG_SelvaAI_State_Frozen); // figée chez tous : fenêtre de mêlée
		break;
	case ESelvaAieulePhase::Ground:
		Move->SetMovementMode(MOVE_Walking);
		if (!GetController())
		{
			AIControllerClass = ASelvaEnemyAIController::StaticClass();
			SpawnDefaultController();
		}
		SetStateTag(TAG_SelvaAI_State_Hunt);
		break;
	}
	ForceNetUpdate();
	UE_LOG(LogSelva, Log, TEXT("[Aïeule] phase : %s"), *UEnum::GetValueAsString(Phase));
}

void ASelvaAieule::OnRep_Phase()
{
	// L'apparence suit l'état court (Frozen = figée) déjà répliqué par la classe de base.
}

void ASelvaAieule::OnMooringCut()
{
	if (Phase == ESelvaAieulePhase::Clinging || Phase == ESelvaAieulePhase::Climbing)
	{
		SetPhase(ESelvaAieulePhase::Falling);
	}
	else if (Phase == ESelvaAieulePhase::Stunned && Arena.IsValid() && Arena->GetMooringsLeft() == 0)
	{
		PhaseTime = 0.f; // la dernière amarre tombe pendant qu'elle est sonnée : elle reste sonnée, puis se bat au sol
	}
}

float ASelvaAieule::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	// Flèches sur le ventre : tant qu'elle est accrochée, c'est lui qu'on voit d'en bas.
	if (DamageCauser && DamageCauser->IsA<ASelvaArrow>() && Phase != ESelvaAieulePhase::Ground)
	{
		DamageAmount *= 1.5f;
	}
	return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
}

bool ASelvaAieule::MoveToward(const FVector& Goal, float Speed, float DeltaSeconds)
{
	const FVector Loc = GetActorLocation();
	const FVector To = Goal - Loc;
	const float Step = Speed * DeltaSeconds;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (To.Size() <= Step)
	{
		SetActorLocation(Goal);
		Move->Velocity = FVector::ZeroVector;
		return true;
	}
	SetActorLocation(Loc + To.GetSafeNormal() * Step);
	Move->Velocity = To.GetSafeNormal() * Speed;
	return false;
}

void ASelvaAieule::TickWall(float DeltaSeconds)
{
	if (!Arena.IsValid())
	{
		return;
	}
	// Elle court d'un point d'accroche à l'autre, tournée vers le centre du puits.
	if (PerchPause > 0.f)
	{
		PerchPause -= DeltaSeconds;
	}
	else if (MoveToward(Perch, Phase == ESelvaAieulePhase::Climbing ? WallSpeed * 0.8f : WallSpeed, DeltaSeconds))
	{
		if (Phase == ESelvaAieulePhase::Climbing)
		{
			SetPhase(ESelvaAieulePhase::Clinging);
		}
		Perch = Arena->RandomPerch();
		PerchPause = FMath::FRandRange(1.5f, 4.f);
	}
	const FVector ToCenter = Arena->GetFloorCenter() - GetActorLocation();
	SetActorRotation(FRotator(0.f, ToCenter.Rotation().Yaw, 0.f));

	if (Phase != ESelvaAieulePhase::Clinging)
	{
		return;
	}
	TArray<APawn*> Players;
	Arena->GetPlayersInside(Players);
	if (Players.IsEmpty())
	{
		return;
	}
	// Nuages de spores sur un joueur (toux, vision brouillée) et renforts.
	SporeTimer += DeltaSeconds;
	AddsTimer += DeltaSeconds;
	if (SporeTimer >= Arena->SporeInterval)
	{
		SporeTimer = 0.f;
		const APawn* Target = Players[FMath::RandRange(0, Players.Num() - 1)];
		ASelvaSporeCloud::Spawn(GetWorld(), Target->GetActorLocation(), Arena->SporeRadius, 8.f, this);
		UE_LOG(LogSelva, Log, TEXT("[Aïeule] lâche des spores sur %s"), *Target->GetName());
	}
	if (AddsTimer >= Arena->AddsInterval)
	{
		AddsTimer = 0.f;
		Arena->SpawnAdds();
	}
}

void ASelvaAieule::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || IsDead())
	{
		return;
	}
	PhaseTime += DeltaSeconds;
	switch (Phase)
	{
	case ESelvaAieulePhase::Clinging:
	case ESelvaAieulePhase::Climbing:
		TickWall(DeltaSeconds);
		break;
	case ESelvaAieulePhase::Falling:
		if (GetCharacterMovement()->IsMovingOnGround() || PhaseTime > 5.f)
		{
			SetPhase(ESelvaAieulePhase::Stunned);
		}
		break;
	case ESelvaAieulePhase::Stunned:
		if (PhaseTime >= (Arena.IsValid() ? Arena->StunSeconds : 6.f))
		{
			const bool bMoorings = Arena.IsValid() && Arena->GetMooringsLeft() > 0;
			SetPhase(bMoorings ? ESelvaAieulePhase::Climbing : ESelvaAieulePhase::Ground);
		}
		break;
	case ESelvaAieulePhase::Ground:
		// Elle ne sort jamais du puits : ramenée à l'intérieur si elle s'approche de la sortie.
		if (Arena.IsValid() && !Arena->IsInside(GetActorLocation(), -150.f))
		{
			const FVector Local = Arena->GetActorTransform().InverseTransformPosition(GetActorLocation());
			const FVector2D Flat = FVector2D(Local.X, Local.Y).GetSafeNormal() * (Arena->Radius - 200.f);
			const FVector Back = Arena->GetActorTransform().TransformPosition(FVector(Flat.X, Flat.Y, FMath::Clamp(Local.Z, 0.f, 300.f) + GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
			SetActorLocation(Back, false, nullptr, ETeleportType::TeleportPhysics);
		}
		break;
	}
}
