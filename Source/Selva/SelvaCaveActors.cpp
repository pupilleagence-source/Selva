// Selva - grottes : verrou, seuil et emplacement de barricade (voir l'en-tête).

#include "SelvaCaveActors.h"
#include "SelvaSaveSubsystem.h"

#include "Components/BoxComponent.h"
#include "Components/BrushComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaCharacter.h"
#include "SelvaBuildSite.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "HAL/IConsoleManager.h"
#include "SelvaGameState.h"
#include "SelvaInventoryComponent.h"

namespace
{
	UStaticMesh* CubeMesh()
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
		return Cube.Object;
	}
}

// ---------------------------------------------------------------------------------------------
// Verrou
// ---------------------------------------------------------------------------------------------

ASelvaGate::ASelvaGate()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.2f;
	bReplicates = true;

	Blocker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Blocker"));
	RootComponent = Blocker;
	Blocker->SetStaticMesh(CubeMesh());
	Blocker->SetCollisionProfileName(TEXT("BlockAll"));
	Blocker->SetMobility(EComponentMobility::Static);

	Reach = CreateDefaultSubobject<UBoxComponent>(TEXT("Reach"));
	Reach->SetupAttachment(Blocker);
	Reach->SetBoxExtent(FVector(50.f, 50.f, 50.f));
	Reach->SetUsingAbsoluteScale(false);
	Reach->SetRelativeScale3D(FVector(1.f, 1.f, 1.f));
	Reach->SetCollisionProfileName(TEXT("Trigger"));

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Blocker);
	Label->SetUsingAbsoluteScale(true);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(22.f);
	Label->SetTextRenderColor(FColor(255, 140, 40));
}

void ASelvaGate::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaGate, bOpen);
	DOREPLIFETIME(ASelvaGate, Hits);
}

FName ASelvaGate::GetRequiredItem() const
{
	if (!RequiredItem.IsNone())
	{
		return RequiredItem;
	}
	switch (GateType)
	{
	case ESelvaGateType::Dive: return TEXT("OxygenTank");
	case ESelvaGateType::BigTank: return TEXT("BigOxygenTank");
	case ESelvaGateType::IceAxe: return TEXT("IceAxe");
	default: return TEXT("Pickaxe");
	}
}

void ASelvaGate::RefreshLabel()
{
	static const TCHAR* Names[] = { TEXT("bouteille d'oxygène et tuba"), TEXT("grande bouteille"), TEXT("piolet"), TEXT("pioche") };
	Label->SetText(FText::FromString(FString::Printf(TEXT("VERROU<br>il faut : %s"), Names[static_cast<int32>(GateType)])));
	// Le texte se lit des deux côtés du bloc : on le pose devant la face -X, tourné vers l'arrivant.
	Label->SetRelativeLocation(FVector(-55.f, 0.f, 20.f));
	Label->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
}

void ASelvaGate::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	// La zone de contact déborde d'environ 60 cm de chaque côté du bloc, quelle que soit son échelle.
	const FVector Scale = GetActorScale3D().GetAbs().ComponentMax(FVector(0.01f));
	Reach->SetBoxExtent(FVector(50.f + 60.f / Scale.X, 50.f + 10.f / Scale.Y, 50.f));
	RefreshLabel();
}

void ASelvaGate::BeginPlay()
{
	Super::BeginPlay();
	RefreshLabel();
	ApplyOpen();
}

void ASelvaGate::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || bOpen)
	{
		return;
	}
	TArray<AActor*> Near;
	Reach->GetOverlappingActors(Near, ASelvaCharacter::StaticClass());
	const FName Item = GetRequiredItem();
	bool bWorking = false;
	for (AActor* Actor : Near)
	{
		const ASelvaCharacter* Player = Cast<ASelvaCharacter>(Actor);
		if (Player && Player->GetInventory() && Player->GetInventory()->CountOf(Item) > 0)
		{
			bWorking = true;
			break;
		}
	}
	if (!bWorking)
	{
		HitTimer = 0.f;
		return;
	}
	HitTimer += DeltaSeconds;
	const int32 Needed = GateType == ESelvaGateType::Pickaxe ? HitsRequired : 1;
	if (HitTimer >= 1.f || Needed <= 1)
	{
		HitTimer = 0.f;
		++Hits;
		UE_LOG(LogSelva, Log, TEXT("[Grotte] verrou %s : coup %d/%d"), *GetName(), Hits, Needed);
		if (Hits >= Needed)
		{
			SetOpen(true);
		}
	}
}

void ASelvaGate::SerializeForSave(FArchive& Ar)
{
	bool bSavedOpen = bOpen;
	int32 SavedHits = Hits;
	Ar << bSavedOpen << SavedHits;
	if (Ar.IsLoading() && HasAuthority())
	{
		SetOpen(bSavedOpen);
		Hits = bSavedOpen ? Hits : FMath::Max(0, SavedHits);
		ForceNetUpdate();
	}
}

void ASelvaGate::SetOpen(bool bNewOpen)
{
	if (!HasAuthority() || bOpen == bNewOpen)
	{
		return;
	}
	bOpen = bNewOpen;
	if (!bOpen)
	{
		Hits = 0;
	}
	UE_LOG(LogSelva, Log, TEXT("[Grotte] verrou %s %s"), *GetName(), bOpen ? TEXT("ouvert") : TEXT("refermé"));
	ApplyOpen();
}

void ASelvaGate::OnRep_Open()
{
	ApplyOpen();
}

void ASelvaGate::ApplyOpen()
{
	Blocker->SetVisibility(!bOpen);
	Blocker->SetCollisionEnabled(bOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	Label->SetVisibility(!bOpen);
}

// ---------------------------------------------------------------------------------------------
// Seuil
// ---------------------------------------------------------------------------------------------

ASelvaCaveThreshold::ASelvaCaveThreshold()
{
	bReplicates = true;
	Wall = CreateDefaultSubobject<UBoxComponent>(TEXT("Wall"));
	RootComponent = Wall;
	Wall->SetBoxExtent(FVector(25.f, 200.f, 200.f));
	Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Wall->SetCollisionObjectType(ECC_WorldDynamic);
	Wall->SetCollisionResponseToAllChannels(ECR_Ignore);
	Wall->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Wall->SetCanEverAffectNavigation(false);
	Wall->ShapeColor = FColor(220, 60, 60);
}

void ASelvaCaveThreshold::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaCaveThreshold, bLifted);
}

void ASelvaCaveThreshold::BeginPlay()
{
	Super::BeginPlay();
	if (const ASelvaGameState* GS = GetWorld()->GetGameState<ASelvaGameState>())
	{
		StartHours = GS->GetTotalGameHours();
	}
	Refresh();
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ASelvaCaveThreshold::Refresh, 1.f, true);
}

float ASelvaCaveThreshold::TestHoursOverride = -1.f;

static TAutoConsoleVariable<int32> CVarSurfaceGameClock(TEXT("Selva.Surface.Horloge"), 0,
	TEXT("Paliers de sortie des mutants : 0 = vraies heures jouées (défaut, 15/25/35/45 h réelles), 1 = heures de l'horloge du jeu."));

static FAutoConsoleCommandWithWorldAndArgs GSelvaSurfaceHoursCmd(
	TEXT("Selva.Surface.Hours"),
	TEXT("Selva.Surface.Hours <h> : impose les heures jouées des paliers de sortie (-1 = vraies heures jouées)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		ASelvaCaveThreshold::TestHoursOverride = Args.Num() > 0 ? FCString::Atof(*Args[0]) : -1.f;
		UE_LOG(LogSelva, Log, TEXT("[Surface] heures imposées %.1f : palier %d"), ASelvaCaveThreshold::TestHoursOverride,
			ASelvaCaveThreshold::GetSurfaceTier(World));
	}));

float ASelvaCaveThreshold::GetPlayHours(const UObject* WorldContext)
{
	if (TestHoursOverride >= 0.f)
	{
		return TestHoursOverride;
	}
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	// Décision de Hugo (21/12) : les paliers comptent les VRAIES heures jouées (15 h réelles avant le premier
	// mutant en surface), pas les heures de l'horloge du jeu. Selva.Surface.Horloge 1 revient à l'horloge.
	if (CVarSurfaceGameClock.GetValueOnGameThread() == 0)
	{
		const USelvaSaveSubsystem* Save = World ? USelvaSaveSubsystem::Get(World) : nullptr;
		return Save ? float(Save->GetPlayTimeSeconds() / 3600.0) : 0.f;
	}
	const ASelvaGameState* GS = World ? World->GetGameState<ASelvaGameState>() : nullptr;
	return GS ? FMath::Max(0.f, float(GS->GetTotalGameHours()) - GS->StartHour) : 0.f;
}

int32 ASelvaCaveThreshold::GetSurfaceTier(const UObject* WorldContext)
{
	const float Hours = GetPlayHours(WorldContext);
	int32 Tier = 0;
	for (const float At : TierHours)
	{
		Tier += Hours >= At ? 1 : 0;
	}
	return Tier;
}

bool ASelvaCaveThreshold::CanReachSurface(const AActor* Enemy)
{
	const ASelvaEnemyCharacter* E = Cast<ASelvaEnemyCharacter>(Enemy);
	const USelvaEnemyArchetype* A = E ? E->GetArchetype() : nullptr;
	return A && GetSurfaceTier(Enemy) >= FMath::Max(1, A->MinSurfaceTier);
}

bool ASelvaCaveThreshold::IsSurfaceWorld(const UWorld* World)
{
	// La carte d'essai (L_Sandbox) n'est ni l'un ni l'autre : on y fait apparaître ce qu'on veut.
	const FString Map = World ? World->GetMapName() : FString();
	return World && !Map.Contains(TEXT("Grotte")) && !Map.Contains(TEXT("Sandbox"));
}

void ASelvaCaveThreshold::Refresh()
{
	UWorld* World = GetWorld();
	// Le mur reste : il arrête tout pion qui ne l'ignore pas.
	Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	// Les joueurs passent toujours : chaque pion joueur ignore ce mur (les nouveaux venus aussi).
	for (TActorIterator<ASelvaCharacter> It(World); It; ++It)
	{
		It->GetCapsuleComponent()->IgnoreActorWhenMoving(this, true);
		Wall->IgnoreActorWhenMoving(*It, true);
	}
	// Les mutants dont le palier est atteint passent ; les autres s'arrêtent à la ligne du jour.
	for (TActorIterator<ASelvaEnemyCharacter> It(World); It; ++It)
	{
		const bool bPass = bLifted || CanReachSurface(*It); // levé à la main (outil de test) : tout le monde passe
		It->GetCapsuleComponent()->IgnoreActorWhenMoving(this, bPass);
		Wall->IgnoreActorWhenMoving(*It, bPass);
	}
}

void ASelvaCaveThreshold::SerializeForSave(FArchive& Ar)
{
	bool bSavedLifted = bLifted;
	double SavedStart = StartHours;
	Ar << bSavedLifted << SavedStart;
	if (Ar.IsLoading() && HasAuthority())
	{
		StartHours = SavedStart; // le palier compte depuis le début de la partie, pas depuis le chargement
		SetLifted(bSavedLifted);
		Refresh();
		ForceNetUpdate();
	}
}

void ASelvaCaveThreshold::SetLifted(bool bNewLifted)
{
	if (!HasAuthority() || bLifted == bNewLifted)
	{
		return;
	}
	bLifted = bNewLifted;
	UE_LOG(LogSelva, Log, TEXT("[Grotte] seuil %s %s"), *GetName(), bLifted ? TEXT("levé : tous les mutants peuvent sortir") : TEXT("en place : sortie par paliers"));
	Refresh();
}

void ASelvaCaveThreshold::OnRep_Lifted()
{
	Refresh();
}

// ---------------------------------------------------------------------------------------------
// Emplacement de barricade
// ---------------------------------------------------------------------------------------------

ASelvaBarricadeSocket::ASelvaBarricadeSocket()
{
	bReplicates = true;
	Outline = CreateDefaultSubobject<UBoxComponent>(TEXT("Outline"));
	RootComponent = Outline;
	Outline->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Outline->ShapeColor = FColor(240, 200, 60);

	Barricade = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Barricade"));
	Barricade->SetupAttachment(Outline);
	Barricade->SetStaticMesh(CubeMesh());
	Barricade->SetCollisionProfileName(TEXT("BlockAll"));
}

void ASelvaBarricadeSocket::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaBarricadeSocket, bBuilt);
	DOREPLIFETIME(ASelvaBarricadeSocket, bLogs);
}

void ASelvaBarricadeSocket::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Outline->SetBoxExtent(FVector(30.f, Width / 2.f, Height / 2.f));
	Barricade->SetRelativeScale3D(FVector(0.6f, Width / 100.f, Height / 100.f));
	ApplyBuilt();
}

void ASelvaBarricadeSocket::BeginPlay()
{
	Super::BeginPlay();
	ApplyBuilt();
}

void ASelvaBarricadeSocket::SerializeForSave(FArchive& Ar)
{
	bool bSavedBuilt = bBuilt;
	bool bSavedLogs = bLogs;
	Ar << bSavedBuilt << bSavedLogs;
	// Usure (ajoutée après coup : une ancienne sauvegarde s'arrête là, la barricade est neuve).
	float SavedDurability = Durability;
	const bool bHasWear = !Ar.IsLoading() || !Ar.AtEnd();
	if (bHasWear)
	{
		Ar << SavedDurability;
	}
	if (Ar.IsLoading() && HasAuthority())
	{
		SetBuilt(false);
		SetBuilt(bSavedBuilt, bSavedLogs);
		if (bSavedBuilt && bHasWear)
		{
			Durability = FMath::Clamp(SavedDurability, 1.f, MaxDurability);
		}
		ForceNetUpdate();
	}
}

void ASelvaBarricadeSocket::SetBuilt(bool bNewBuilt, bool bMadeOfLogs)
{
	if (!HasAuthority() || bBuilt == bNewBuilt)
	{
		return;
	}
	bBuilt = bNewBuilt;
	bLogs = bNewBuilt && bMadeOfLogs;
	Durability = MaxDurability;
	UE_LOG(LogSelva, Log, TEXT("[Grotte] barricade %s %s"), *GetName(), bBuilt ? TEXT("posée") : TEXT("retirée"));
	ApplyBuilt();
}

bool ASelvaBarricadeSocket::ApplyWear(float Amount, AActor* By)
{
	if (!HasAuthority() || !bBuilt || Amount <= 0.f)
	{
		return false;
	}
	Durability -= Amount;
	UE_LOG(LogSelva, Log, TEXT("[Grotte] %s frappe la barricade %s : %.0f/%.0f"), *GetNameSafe(By), *GetName(), FMath::Max(0.f, Durability), MaxDurability);
	if (Durability > 0.f)
	{
		return false;
	}
	// Elle cède : les bûches du chantier tombent aussi.
	const bool bWasLogs = bLogs;
	SetBuilt(false);
	if (bWasLogs)
	{
		for (TActorIterator<ASelvaBuildSite> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist(GetActorLocation() - FVector(0.f, 0.f, Height / 2.f), It->GetActorLocation()) < 150.f)
			{
				It->Destroy();
			}
		}
	}
	UE_LOG(LogSelva, Log, TEXT("[Grotte] la barricade %s cède sous les coups de %s"), *GetName(), *GetNameSafe(By));
	return true;
}

void ASelvaBarricadeSocket::OnRep_Built()
{
	ApplyBuilt();
}

void ASelvaBarricadeSocket::ApplyBuilt()
{
	const bool bBlock = bBuilt && !bLogs;
	Barricade->SetVisibility(bBlock);
	Barricade->SetCollisionEnabled(bBlock ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

// ---------------------------------------------------------------------------------------------
// Corde de puits
// ---------------------------------------------------------------------------------------------

ASelvaRope::ASelvaRope()
{
	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	Zone->SetBoxExtent(FVector(HalfWidth, HalfWidth, Length / 2.f));
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);
	Zone->ShapeColor = FColor(200, 170, 90);
	USceneComponent* OldRoot = RootComponent;
	RootComponent = Zone;
	if (OldRoot)
	{
		OldRoot->SetupAttachment(Zone);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	RopeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RopeMesh"));
	RopeMesh->SetupAttachment(Zone);
	RopeMesh->SetStaticMesh(Cylinder.Object);
	RopeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RopeMesh->SetRelativeScale3D(FVector(0.05f, 0.05f, Length / 100.f));

	Priority = 10;
	TerminalVelocity = DescentSpeed;
	bPhysicsOnContact = false;
}

void ASelvaRope::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Zone->SetBoxExtent(FVector(HalfWidth, HalfWidth, Length / 2.f));
	RopeMesh->SetRelativeScale3D(FVector(0.05f, 0.05f, Length / 100.f));
	TerminalVelocity = DescentSpeed;
}

// ---------------------------------------------------------------------------------------------
// Passage entre deux cartes
// ---------------------------------------------------------------------------------------------

ASelvaCavePortal::ASelvaCavePortal()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // tout se décide chez le serveur ; le voyage emmène les clients

	Zone = CreateDefaultSubobject<UBoxComponent>(TEXT("Zone"));
	SetRootComponent(Zone);
	Zone->SetBoxExtent(FVector(120.f, 160.f, 130.f));
	Zone->SetCollisionProfileName(TEXT("Trigger"));
	Zone->SetCanEverAffectNavigation(false);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Zone);
	Label->SetRelativeLocation(FVector(-130.f, 0.f, 150.f));
	Label->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(26.f);
	Label->SetText(FText::FromString(TEXT("Passage")));
	Label->SetHiddenInGame(true);
}

void ASelvaCavePortal::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority() && !TargetMap.IsEmpty())
	{
		GetWorldTimerManager().SetTimer(TickHandle, this, &ASelvaCavePortal::ServerTick, 0.25f, true);
	}
}

FTransform ASelvaCavePortal::GetArrivalTransform(int32 PlayerIndex) const
{
	// Devant la zone (côté -X de l'acteur), dos au passage, les joueurs côte à côte.
	const FRotator Rotation = GetActorRotation();
	const float Side = (PlayerIndex % 2 == 0 ? 1.f : -1.f) * (90.f + 90.f * (PlayerIndex / 2));
	const FVector Local(-(Zone->GetScaledBoxExtent().X + 160.f), PlayerIndex == 0 ? 0.f : Side, 0.f);
	return FTransform(FRotator(0.f, Rotation.Yaw + 180.f, 0.f), GetActorLocation() + Rotation.RotateVector(Local));
}

ASelvaCavePortal* ASelvaCavePortal::Find(const UWorld* World, FName Name)
{
	for (TActorIterator<ASelvaCavePortal> It(World); It; ++It)
	{
		if (It->PortalName == Name)
		{
			return *It;
		}
	}
	return nullptr;
}

void ASelvaCavePortal::ServerTick()
{
	if (bTravelling)
	{
		return;
	}
	bool bSomeoneWaiting = false;
	for (TActorIterator<ASelvaCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->IsPlayerControlled())
		{
			continue; // un compagnon IA ne déclenche pas le passage : il suit les joueurs (rattrapage)
		}
		// Test géométrique (et non les chevauchements, qui dépendent des réglages de collision du joueur).
		const FVector Local = Zone->GetComponentTransform().InverseTransformPosition(It->GetActorLocation());
		const FVector Extent = Zone->GetUnscaledBoxExtent();
		const bool bInside = FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z;
		if (!bInside)
		{
			SeenOutside.Add(*It);
		}
		else if (SeenOutside.Contains(*It))
		{
			bSomeoneWaiting = true;
		}
	}
	HeldTime = bSomeoneWaiting ? HeldTime + 0.25f : 0.f;
	if (HeldTime >= HoldSeconds)
	{
		Travel();
	}
}

void ASelvaCavePortal::Travel()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || TargetMap.IsEmpty() || bTravelling)
	{
		return;
	}
	bTravelling = true;
	FString URL = TargetMap + TEXT("?SelvaPortal=") + PortalName.ToString();
	if (World->GetNetMode() == NM_ListenServer)
	{
		URL += TEXT("?listen");
	}
	UE_LOG(LogSelva, Log, TEXT("[Grotte] passage %s : départ vers %s"), *PortalName.ToString(), *URL);
	// Les joueurs emportent leurs affaires, l'horloge continue, la carte quittée est gardée en mémoire.
	USelvaSaveSubsystem* SaveSystem = USelvaSaveSubsystem::Get(this);
	if (SaveSystem)
	{
		SaveSystem->PrepareTravel();
	}
	if (!World->ServerTravel(URL, /*bAbsolute*/ true))
	{
		if (SaveSystem)
		{
			SaveSystem->CancelTravel();
		}
		UE_LOG(LogSelva, Warning, TEXT("[Grotte] passage %s : le voyage a été refusé"), *PortalName.ToString());
		bTravelling = false;
		HeldTime = 0.f;
	}
}
