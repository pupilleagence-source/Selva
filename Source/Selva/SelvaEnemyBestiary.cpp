// Selva - bestiaire du lot 7 : comportements propres à chaque créature, greffés sur le cerveau commun
// (ASelvaEnemyAIController). Chaque créature peut être tuée ; aucune ne force l'infiltration.
//
//   Entrelacs  : bondit au plafond (ou sur un mur qui le sépare de sa proie), y court par à-coups,
//                le corps aligné sur la surface, puis se laisse tomber sur sa proie. Touché sur un mur
//                ou au plafond (un tir dans les bras), il lâche prise et tombe, sonné.
//   Pendu      : pendu au plafond parmi des formes inertes du même dessin. Un faisceau rasant le fait
//                balancer (les inertes ne bougent pas). Tombe sur un joueur seul sous lui (aucun autre
//                à moins de 8 m), l'étreint et chuchote ; un allié doit le frapper (ou le joueur
//                lui-même s'il est seul en partie). Brûler ou trancher sa liane le fait tomber.
//   Souche     : fait jaillir un mur de racines derrière sa proie pour couper la galerie.
//   Souffleur  : n'entend que les voix ; un coup à la nuque le fait taire et fuir.
//   Gorgé      : crache sur les feux proches pour les éteindre ; mort, sa sève éteint tout autour.
//   Fouisseur  : enterré, surgit sous un joueur qui court et le tire par la cheville.
//   Cinquième  : se fige quand on le regarde.
//   Porteuse   : pond des cocons qui éclosent en Greffés si on ne les détruit pas.

#include "SelvaEnemyAIController.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Selva.h"
#include "SelvaBestiaryActors.h"
#include "SelvaBuildSite.h"
#include "SelvaCaveActors.h"
#include "SelvaForestMemory.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaLightSubsystem.h"
#include "SelvaWatchSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarBaseAttack(TEXT("Selva.AI.BaseAttack"), 1,
		TEXT("1 : les mutants qui frappent les barricades frappent aussi les constructions des joueurs qui les séparent de leur proie (murs, portails, portes). 0 : jamais."));

	/** Portée à laquelle un mutant voit une construction qui lui barre la route (cm, depuis son centre). */
	constexpr float BaseAttackStructureReach = 220.f;
	/** Au-delà de cette distance de sa proie, il ne s'acharne pas sur un mur. */
	constexpr float BaseAttackStructureMaxTargetDistance = 3000.f;

	void GetLivingPlayers(UWorld* World, TArray<ACharacter*>& Out)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			ACharacter* P = (*It).IsValid() ? Cast<ACharacter>((*It)->GetPawn()) : nullptr;
			if (P && SelvaAI::IsLivingPlayerPawn(P))
			{
				Out.Add(P);
			}
		}
	}
}

bool ASelvaEnemyAIController::TickBestiary(float DeltaSeconds)
{
	const USelvaEnemyArchetype* A = GetArchetype();
	const double Now = GetWorld()->GetTimeSeconds();
	if (A->Behavior == ESelvaEnemyBehavior::Hanging && TickHanging(DeltaSeconds))
	{
		return true;
	}
	if (A->Behavior == ESelvaEnemyBehavior::Drowned && TickDrowned(DeltaSeconds))
	{
		return true;
	}
	if (TickBarricade(DeltaSeconds))
	{
		return true;
	}
	if (A->bBuried && TickBuried(DeltaSeconds))
	{
		return true;
	}
	if (A->bClimbs && TickCrawl(DeltaSeconds))
	{
		return true;
	}
	if (A->bMimic && TickMimic(DeltaSeconds))
	{
		return true;
	}
	if (A->bFleesOnNeckHit && Now < SilencedUntil - 54.0)
	{
		// Six secondes de fuite après le coup à la nuque.
		SetState(TAG_SelvaAI_State_Retreat);
		TickSteering(DeltaSeconds);
		return true;
	}
	if (A->RootWallCooldown > 0.f)
	{
		TickRootWall();
	}
	if (A->bSpitsOnLights)
	{
		TickSpit(DeltaSeconds);
	}
	if (A->CocoonInterval > 0.f)
	{
		TickCocoons(DeltaSeconds);
	}
	return false;
}

// ------------------------------------------------------------------------------------------
// Barricades (lot 8)
// ------------------------------------------------------------------------------------------

bool ASelvaEnemyAIController::TickBarricade(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	AActor* T = Target.Get();
	if (!Me || !T || IsStaggered() || bFrozenNow || IsCrawling())
	{
		return false;
	}
	// Les silhouettes de la première nuit ne s'en prennent à rien.
	if (Squad.IsValid() && Squad->IsWatchOnly())
	{
		BarricadeClock = 0.f;
		return false;
	}
	// Qui frappe : les forts (Blindé, Souche) ; les autres une fois que la forêt a appris les bases.
	float Damage = GetArchetype()->BarricadeDamage;
	if (Damage <= 0.f)
	{
		const USelvaForestMemory* Memory = USelvaForestMemory::Get(this);
		Damage = Memory && Memory->GetResponseLevel(ESelvaForestTactic::Base) >= 1 ? 10.f : 0.f;
	}
	if (Damage <= 0.f)
	{
		return false;
	}
	// Une barricade debout, tout près, entre lui et sa proie.
	const FVector MyLoc = Me->GetActorLocation();
	const FVector ToTarget = (T->GetActorLocation() - MyLoc).GetSafeNormal2D();
	ASelvaBarricadeSocket* Barricade = nullptr;
	for (TActorIterator<ASelvaBarricadeSocket> It(GetWorld()); It; ++It)
	{
		const FVector ToIt = It->GetActorLocation() - MyLoc;
		if (It->IsBuilt() && FVector::Dist2D(It->GetActorLocation(), MyLoc) < It->Width * 0.5f + 220.f
			&& FVector::DotProduct(ToIt.GetSafeNormal2D(), ToTarget) > 0.2f)
		{
			Barricade = *It;
			break;
		}
	}
	// Sinon, une construction des joueurs (mur, portail, porte...) qui lui barre la route vers sa proie.
	ASelvaBuildSite* Structure = nullptr;
	FVector StructurePoint = FVector::ZeroVector;
	if (!Barricade && CVarBaseAttack.GetValueOnGameThread() != 0
		&& FVector::Dist2D(MyLoc, T->GetActorLocation()) < BaseAttackStructureMaxTargetDistance)
	{
		Structure = FindBlockingStructure(MyLoc, T->GetActorLocation(), StructurePoint);
	}
	if (!Barricade && !Structure)
	{
		BarricadeClock = 0.f;
		return false;
	}
	StopMoving();
	SetState(TAG_SelvaAI_State_Strike);
	const FVector HitAt = Barricade ? Barricade->GetActorLocation() : StructurePoint;
	FaceTowards(HitAt, DeltaSeconds);
	BarricadeClock -= DeltaSeconds;
	if (BarricadeClock <= 0.f)
	{
		BarricadeClock = GetArchetype()->AttackCooldown;
		if (ASelvaEnemyCharacter* Enemy = GetEnemy())
		{
			Enemy->PlayAttack();
		}
		SelvaAI::ReportNoise(Me, HitAt, 1.f, TAG_SelvaNoise_Impact, 2500.f);
		if (Barricade)
		{
			Barricade->ApplyWear(Damage, Me);
		}
		else
		{
			// Dégâts venus d'un contrôleur d'IA : la construction les prend (seuls les coups des joueurs sont ignorés).
			UGameplayStatics::ApplyDamage(Structure, Damage, this, Me, UDamageType::StaticClass());
		}
	}
	return true;
}

ASelvaBuildSite* ASelvaEnemyAIController::FindBlockingStructure(const FVector& From, const FVector& Toward, FVector& OutHitPoint) const
{
	const APawn* Me = GetPawn();
	const FVector Dir = (Toward - From).GetSafeNormal2D();
	if (!Me || Dir.IsNearlyZero())
	{
		return nullptr;
	}
	// À hauteur de poitrine, droit vers la proie : le premier obstacle rencontré.
	const FVector Start = From + FVector(0.f, 0.f, 30.f);
	const FVector End = Start + Dir * BaseAttackStructureReach;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaStructureAttack), false, Me);
	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params))
	{
		return nullptr;
	}
	ASelvaBuildSite* Site = Cast<ASelvaBuildSite>(Hit.GetActor());
	if (!Site || Site->IsPreview() || Site->IsRemoved() || !Site->IsComplete() || Site->IsPassThroughComponent(Hit.GetComponent()))
	{
		return nullptr;
	}
	OutHitPoint = Hit.ImpactPoint;
	return Site;
}

// ------------------------------------------------------------------------------------------
// Entrelacs : murs et plafonds
// ------------------------------------------------------------------------------------------

float ASelvaEnemyAIController::CrawlOffset() const
{
	const ACharacter* Me = Cast<ACharacter>(GetPawn());
	return Me ? Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.7f : 60.f;
}

bool ASelvaEnemyAIController::TraceSurface(const FVector& From, const FVector& To, FHitResult& Hit) const
{
	// Décor seulement (sol, parois, plafond, blocs) : ni joueurs, ni mutants, ni nuages.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaCrawl), false, GetPawn());
	return GetWorld()->LineTraceSingleByObjectType(Hit, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}

bool ASelvaEnemyAIController::TryStartCrawl()
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	AActor* T = Target.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Me || !SelvaAI::IsLivingPlayerPawn(T) || SelvaAI::IsDownedPlayer(T) || (BrainMode != EBrainMode::Hunt && !bForceClimb))
	{
		return false;
	}
	const FVector MyLoc = Me->GetActorLocation();
	const float Dist = FVector::Dist2D(MyLoc, T->GetActorLocation());
	if (!bForceClimb && (Dist < 450.f || Dist > 2500.f))
	{
		return false;
	}
	NextCrawlTime = Now + 0.5;
	FHitResult Hit;
	// Un plafond au-dessus de lui (6 m au plus) : il y bondit.
	if (TraceSurface(MyLoc, MyLoc + FVector(0.f, 0.f, 600.f), Hit) && Hit.ImpactNormal.Z < -0.5f)
	{
		BeginLeap(Hit.ImpactPoint, Hit.ImpactNormal);
		return true;
	}
	// Un mur entre lui et sa proie : il bondit dessus pour passer par-dessus.
	const FVector Dir = (T->GetActorLocation() - MyLoc).GetSafeNormal2D();
	if (TraceSurface(MyLoc, MyLoc + Dir * FMath::Min(600.f, Dist), Hit) && FMath::Abs(Hit.ImpactNormal.Z) < 0.5f)
	{
		BeginLeap(Hit.ImpactPoint + FVector(0.f, 0.f, 60.f), Hit.ImpactNormal);
		return true;
	}
	return false;
}

void ASelvaEnemyAIController::BeginLeap(const FVector& SurfacePoint, const FVector& Normal)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return;
	}
	StopMoving();
	ClearFocus(EAIFocusPriority::Gameplay);
	UCharacterMovementComponent* Move = Me->GetCharacterMovement();
	Move->StopMovementImmediately();
	Move->SetMovementMode(MOVE_None);
	Move->bOrientRotationToMovement = false;
	CrawlNormal = Normal.GetSafeNormal();
	CrawlDirection = Me->GetActorForwardVector();
	LeapFrom = Me->GetActorLocation();
	LeapTo = SurfacePoint + CrawlNormal * CrawlOffset();
	LeapFromRotation = Me->GetActorQuat();
	LeapAlpha = 0.f;
	CrawlTime = 0.f;
	CrawlPhase = ECrawlPhase::Leap;
	SetState(TAG_SelvaAI_State_Hunt);
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s bondit %s"), *Me->GetName(), CrawlNormal.Z < -0.5f ? TEXT("au plafond") : TEXT("sur la paroi"));
}

bool ASelvaEnemyAIController::TickCrawl(float DeltaSeconds)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return false;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (CrawlPhase == ECrawlPhase::None)
	{
		if (Now < NextCrawlTime || IsStaggered() || bFrozenNow || FleeTimeLeft > 0.f)
		{
			return false;
		}
		return TryStartCrawl();
	}
	SetState(TAG_SelvaAI_State_Hunt);
	AActor* T = Target.Get();
	const FVector Up = CrawlNormal;
	FVector Forward = T ? T->GetActorLocation() - Me->GetActorLocation() : CrawlDirection;
	Forward -= FVector::DotProduct(Forward, Up) * Up;
	if (Forward.IsNearlyZero())
	{
		Forward = CrawlDirection - FVector::DotProduct(CrawlDirection, Up) * Up;
	}
	if (CrawlPhase == ECrawlPhase::Leap)
	{
		LeapAlpha = FMath::Min(1.f, LeapAlpha + DeltaSeconds / 0.45f);
		const float Ease = FMath::InterpEaseOut(0.f, 1.f, LeapAlpha, 2.f);
		const FVector P = FMath::Lerp(LeapFrom, LeapTo, Ease);
		const FQuat To = FRotationMatrix::MakeFromZX(Up, Forward).ToQuat();
		Me->SetActorLocationAndRotation(P, FQuat::Slerp(LeapFromRotation, To, Ease), false, nullptr, ETeleportType::TeleportPhysics);
		if (LeapAlpha >= 1.f)
		{
			CrawlPhase = ECrawlPhase::Crawl;
			CrawlBurstClock = 0.f;
		}
		return true;
	}

	CrawlTime += DeltaSeconds;
	if (!SelvaAI::IsLivingPlayerPawn(T) || SelvaAI::IsDownedPlayer(T) || CrawlTime > 20.f)
	{
		DropFromSurface(TEXT("perd sa proie"), 0.f);
		return true;
	}
	const USelvaEnemyArchetype* A = GetArchetype();
	const FVector P = Me->GetActorLocation();
	const FVector Goal = T->GetActorLocation();
	const FVector ToGoal = Goal - P;
	// Au plafond, juste au-dessus de sa proie : il se laisse tomber dessus.
	if (Up.Z < -0.5f && FVector::Dist2D(P, Goal) < 130.f)
	{
		DropFromSurface(TEXT("se laisse tomber sur sa proie"), 0.f);
		Remember(T, Goal, true);
		return true;
	}
	FVector D = Forward.GetSafeNormal();
	if (FMath::Abs(Up.Z) < 0.5f)
	{
		// Sur une paroi : proie de l'autre côté, il monte pour passer par-dessus ; du même côté, il descend.
		// Il descend jusqu'au sol même quand la proie est à sa hauteur : viser seulement la proie le
		// laissait collé au bas du mur, à hauteur de sa poitrine, sans jamais reprendre pied.
		const float Behind = -FVector::DotProduct(ToGoal, Up);
		if (Behind > 50.f)
		{
			D = (FVector::UpVector * 1.5f + D * 0.3f);
			D -= FVector::DotProduct(D, Up) * Up;
			D.Normalize();
		}
		else if (ToGoal.Z < 150.f)
		{
			D = (-FVector::UpVector * 1.5f + D * 0.3f);
			D -= FVector::DotProduct(D, Up) * Up;
			D.Normalize();
		}
	}
	if (D.IsNearlyZero())
	{
		D = CrawlDirection;
	}
	CrawlDirection = D;

	// Par à-coups : bonds rapides, arrêts nets.
	CrawlBurstClock -= DeltaSeconds;
	if (CrawlBurstClock <= 0.f)
	{
		bCrawlBurstOn = !bCrawlBurstOn;
		const FVector2D Range = bCrawlBurstOn ? A->BurstTime : A->BurstPause;
		CrawlBurstClock = FMath::FRandRange(Range.X, Range.Y);
	}
	const float Speed = bCrawlBurstOn ? A->ClimbSpeed * 1.6f : A->ClimbSpeed * 0.1f;
	const float Step = Speed * DeltaSeconds;
	const float Off = CrawlOffset();
	FHitResult Hit;
	FVector NewP;
	FVector NewN = Up;
	if (TraceSurface(P, P + D * (Step + Off * 0.8f), Hit) && FVector::DotProduct(Hit.ImpactNormal, Up) < 0.7f)
	{
		// Une paroi (ou le plafond, ou le sol) droit devant : il passe dessus.
		NewN = Hit.ImpactNormal;
		NewP = Hit.ImpactPoint + NewN * Off;
	}
	else
	{
		NewP = P + D * Step;
		if (TraceSurface(NewP, NewP - Up * (Off + 120.f), Hit))
		{
			NewN = Hit.ImpactNormal;
			NewP = Hit.ImpactPoint + NewN * Off;
		}
		else
		{
			// Une arête : il passe de l'autre côté. On cherche la face d'après en revenant sous
			// l'arête, d'abord tout près de la face quittée : un mur fin (40 cm) est moins épais
			// que le recul de Off + 60 cm utilisé seul jusqu'ici, la trace passait au-delà du mur
			// et tombait dans le vide (« perd prise » au sommet).
			bool bWrapped = false;
			for (const float Inset : { 6.f, 20.f, 60.f })
			{
				const FVector Past = NewP - Up * (Off + Inset);
				if (TraceSurface(Past, Past - D * (Off + 150.f), Hit) && FVector::DotProduct(Hit.ImpactNormal, Up) < 0.7f)
				{
					NewN = Hit.ImpactNormal;
					NewP = Hit.ImpactPoint + NewN * Off;
					bWrapped = true;
					break;
				}
			}
			if (!bWrapped)
			{
				DropFromSurface(TEXT("perd prise"), 0.5f);
				return true;
			}
		}
	}
	if (NewN.Z > 0.7f && D.Z < -0.3f)
	{
		// Redescendu au sol : la chasse reprend à pied.
		CrawlNormal = NewN;
		Me->SetActorLocation(NewP);
		DropFromSurface(TEXT("redescend"), 0.f);
		return true;
	}
	CrawlNormal = NewN;
	FVector Fwd = D - FVector::DotProduct(D, NewN) * NewN;
	if (Fwd.IsNearlyZero())
	{
		Fwd = Me->GetActorForwardVector();
	}
	Me->SetActorLocationAndRotation(NewP, FRotationMatrix::MakeFromZX(NewN, Fwd).ToQuat(), false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

void ASelvaEnemyAIController::DropFromSurface(const TCHAR* Why, float Stagger)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me || CrawlPhase == ECrawlPhase::None)
	{
		return;
	}
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const FVector N = CrawlNormal;
	CrawlPhase = ECrawlPhase::None;
	NextCrawlTime = GetWorld()->GetTimeSeconds() + 6.0;
	// Hors de la paroi, debout, et la pesanteur reprend.
	const FVector Away = N.Z > 0.7f ? N * (Capsule->GetScaledCapsuleHalfHeight() * 0.35f)
		: N * (Capsule->GetScaledCapsuleHalfHeight() * 0.4f + Capsule->GetScaledCapsuleRadius());
	const float Yaw = CrawlDirection.GetSafeNormal2D().IsNearlyZero() ? Me->GetActorRotation().Yaw : CrawlDirection.GetSafeNormal2D().Rotation().Yaw;
	Me->SetActorLocationAndRotation(Me->GetActorLocation() + Away, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	UCharacterMovementComponent* Move = Me->GetCharacterMovement();
	Move->SetMovementMode(MOVE_Falling);
	Move->Velocity = FVector::ZeroVector;
	Move->bOrientRotationToMovement = true;
	if (Stagger > 0.f)
	{
		ExtendStagger(Stagger);
	}
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s lâche la paroi : %s"), *Me->GetName(), Why);
}

// ------------------------------------------------------------------------------------------
// Pendu
// ------------------------------------------------------------------------------------------

bool ASelvaEnemyAIController::TickHanging(float DeltaSeconds)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return false;
	}
	UWorld* World = GetWorld();
	if (HangPhase == EHangPhase::Free)
	{
		// Au sol : il se relève et se bat, vif et désordonné (bonds de côté), comme un Greffé rapide.
		if (StaggerTimeLeft <= 0.f && HasTarget() && !Me->GetCharacterMovement()->IsFalling())
		{
			ErraticClock -= DeltaSeconds;
			if (ErraticClock <= 0.f)
			{
				ErraticClock = FMath::FRandRange(0.7f, 1.3f);
				const float Side = FMath::RandBool() ? 1.f : -1.f;
				Me->LaunchCharacter(Me->GetActorRightVector() * Side * 380.f + FVector(0.f, 0.f, 120.f), false, false);
				++ErraticLunges;
			}
		}
		return false;
	}
	if (HangPhase == EHangPhase::Unset)
	{
		const FVector MyLoc = Me->GetActorLocation();
		FHitResult Up;
		if (!TraceSurface(MyLoc, MyLoc + FVector(0.f, 0.f, 1200.f), Up) || Up.ImpactNormal.Z > -0.5f)
		{
			HangPhase = EHangPhase::Free;
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s : pas de plafond, il chasse au sol"), *Me->GetName());
			return false;
		}
		HangAnchor = Up.ImpactPoint;
		StopMoving();
		UCharacterMovementComponent* Move = Me->GetCharacterMovement();
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_None);
		Move->bOrientRotationToMovement = false;
		const float HalfHeight = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const float Scale = GetArchetype()->Height / 180.f;
		Me->SetActorLocation(HangAnchor - FVector(0.f, 0.f, HalfHeight + 100.f * Scale), false, nullptr, ETeleportType::TeleportPhysics);
		HangPhase = EHangPhase::Hanging;
		// Des formes inertes du même dessin autour de lui.
		int32 Shapes = 0;
		for (int32 I = 0; I < 6 && Shapes < 4; ++I)
		{
			const float Angle = I * 60.f + FMath::FRandRange(-15.f, 15.f);
			const FVector Around = HangAnchor + FRotator(0.f, Angle, 0.f).Vector() * FMath::FRandRange(220.f, 420.f);
			FHitResult Ceiling;
			if (TraceSurface(Around - FVector(0.f, 0.f, 150.f), Around + FVector(0.f, 0.f, 300.f), Ceiling) && Ceiling.ImpactNormal.Z < -0.5f)
			{
				Shapes += ASelvaHangedShape::Spawn(World, Ceiling.ImpactPoint, GetArchetype()->Height) ? 1 : 0;
			}
		}
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s pend au plafond parmi %d formes inertes"), *Me->GetName(), Shapes);
		return true;
	}
	if (HangPhase == EHangPhase::Hanging)
	{
		SetState(TAG_SelvaAI_State_Idle);
		// Un faisceau rasant : le vivant se balance (les formes inertes, non).
		AActor* BeamOwner = nullptr;
		const USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
		const bool bBeam = Lights && Lights->IsInBeam(Me, &BeamOwner);
		if (bBeam && !bSwaying)
		{
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s se balance dans le faisceau de %s"), *Me->GetName(), *GetNameSafe(BeamOwner));
		}
		bSwaying = bBeam;
		SwayTime += DeltaSeconds;
		const float Roll = bSwaying ? FMath::Sin(SwayTime * 3.f) * 8.f : 0.f;
		Me->SetActorRotation(FRotator(0.f, Me->GetActorRotation().Yaw, Roll));
		// Un joueur seul juste en dessous (aucun autre à moins de 8 m) : il tombe sur lui.
		TArray<ACharacter*> Players;
		GetLivingPlayers(World, Players);
		for (ACharacter* P : Players)
		{
			if (SelvaAI::IsDownedPlayer(P) || P->GetActorLocation().Z > Me->GetActorLocation().Z
				|| FVector::Dist2D(P->GetActorLocation(), Me->GetActorLocation()) > 220.f)
			{
				continue;
			}
			bool bAlone = true;
			for (const ACharacter* Other : Players)
			{
				if (Other != P && FVector::Dist(Other->GetActorLocation(), P->GetActorLocation()) < 800.f)
				{
					bAlone = false;
				}
			}
			if (!bAlone)
			{
				continue;
			}
			if (P->GetVelocity().Size2D() > 450.f)
			{
				// Il court : le Pendu tombe derrière lui, manque son coup et se relève pour le chasser.
				Me->SetActorLocation(P->GetActorLocation() - P->GetVelocity().GetSafeNormal2D() * 200.f, false, nullptr, ETeleportType::TeleportPhysics);
				Remember(P, P->GetActorLocation(), true);
				FallFromVine(TEXT("il tombe à côté d'un joueur qui court"));
				ExtendStagger(0.8f);
				return true;
			}
			HangVictim = P;
			HangPhase = EHangPhase::Holding;
			SqueezeClock = 1.f;
			WhisperClock = 0.f;
			bSwaying = false;
			P->GetCharacterMovement()->StopMovementImmediately();
			P->GetCharacterMovement()->DisableMovement();
			Remember(P, P->GetActorLocation(), true);
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s tombe sur %s (seul) et l'étreint"), *Me->GetName(), *P->GetName());
			return true;
		}
		return true;
	}
	// Il étreint sa proie : il serre et chuchote.
	ACharacter* Victim = Cast<ACharacter>(HangVictim.Get());
	if (!Victim || !SelvaAI::IsLivingPlayerPawn(Victim) || SelvaAI::IsDownedPlayer(Victim))
	{
		ReleaseVictim(TEXT("sa proie ne bouge plus"));
		return true;
	}
	SetState(TAG_SelvaAI_State_Strike);
	const FVector Behind = Victim->GetActorLocation() - Victim->GetActorForwardVector() * 45.f + FVector(0.f, 0.f, 10.f);
	Me->SetActorLocationAndRotation(Behind, FRotator(0.f, Victim->GetActorRotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	Victim->GetCharacterMovement()->StopMovementImmediately();
	SqueezeClock -= DeltaSeconds;
	if (SqueezeClock <= 0.f)
	{
		SqueezeClock = 1.f;
		UGameplayStatics::ApplyDamage(Victim, 6.f, this, Me, nullptr);
	}
	WhisperClock -= DeltaSeconds;
	if (WhisperClock <= 0.f)
	{
		WhisperClock = 3.f;
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s chuchote à l'oreille de %s"), *Me->GetName(), *Victim->GetName());
	}
	return true;
}

bool ASelvaEnemyAIController::HandleHangHit(AActor* Aggressor, bool bFire)
{
	if (HangPhase == EHangPhase::Hanging)
	{
		FallFromVine(bFire ? TEXT("liane brûlée") : TEXT("liane tranchée"));
		return true;
	}
	if (HangPhase != EHangPhase::Holding)
	{
		return true;
	}
	APawn* Victim = HangVictim.Get();
	TArray<ACharacter*> Players;
	GetLivingPlayers(GetWorld(), Players);
	const bool bAloneInGame = Players.Num() <= 1;
	if (Aggressor == Victim && !bAloneInGame)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s : sa proie ne peut pas se dégager seule, il faut un allié"), *GetNameSafe(GetPawn()));
		return false;
	}
	ReleaseVictim(Aggressor == Victim ? TEXT("sa proie s'est dégagée") : TEXT("un allié l'a frappé"));
	ExtendStagger(1.5f);
	return true;
}

void ASelvaEnemyAIController::ReleaseVictim(const TCHAR* Why)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (ACharacter* Victim = Cast<ACharacter>(HangVictim.Get()))
	{
		if (Victim->GetCharacterMovement()->MovementMode == MOVE_None && !SelvaAI::IsDownedPlayer(Victim))
		{
			Victim->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		}
	}
	HangVictim = nullptr;
	HangPhase = EHangPhase::Free;
	if (Me)
	{
		Me->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		Me->GetCharacterMovement()->bOrientRotationToMovement = true;
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s lâche prise : %s"), *Me->GetName(), Why);
	}
}

void ASelvaEnemyAIController::FallFromVine(const TCHAR* Why)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	HangPhase = EHangPhase::Free;
	if (Me)
	{
		Me->SetActorRotation(FRotator(0.f, Me->GetActorRotation().Yaw, 0.f));
		Me->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		Me->GetCharacterMovement()->bOrientRotationToMovement = true;
		ExtendStagger(2.f);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s tombe du plafond : %s"), *Me->GetName(), Why);
	}
}

// ------------------------------------------------------------------------------------------
// Souche, Souffleur, Gorgé, Fouisseur, Cinquième, Porteuse
// ------------------------------------------------------------------------------------------

void ASelvaEnemyAIController::TickRootWall()
{
	APawn* Me = GetPawn();
	AActor* T = Target.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Me || Now < NextRootWallTime || !SelvaAI::IsLivingPlayerPawn(T) || SelvaAI::IsDownedPlayer(T) || !HasTarget())
	{
		return;
	}
	const float Dist = FVector::Dist2D(Me->GetActorLocation(), T->GetActorLocation());
	if (Dist < 500.f || Dist > 1800.f)
	{
		return;
	}
	// Derrière la proie, en travers : la galerie est coupée, la proie reste du côté de la Souche.
	const FVector Away = (T->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D();
	if (ASelvaRootWall::Spawn(GetWorld(), T->GetActorLocation() + Away * 350.f, Away, 500.f, Me))
	{
		NextRootWallTime = Now + GetArchetype()->RootWallCooldown;
	}
}

void ASelvaEnemyAIController::SilenceAndFlee(AActor* From)
{
	APawn* Me = GetPawn();
	if (!Me)
	{
		return;
	}
	SilencedUntil = GetWorld()->GetTimeSeconds() + 60.0;
	const FVector Origin = From ? From->GetActorLocation() : Me->GetActorLocation() - Me->GetActorForwardVector() * 100.f;
	FVector Goal = Me->GetActorLocation() + (Me->GetActorLocation() - Origin).GetSafeNormal2D() * 1500.f;
	ClampOutOfFire(Goal);
	SetSpeed(GetArchetype()->RunSpeed);
	MoveToGoalLocation(Goal, 100.f);
	SetState(TAG_SelvaAI_State_Retreat);
	UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s touché à la nuque : il se tait et fuit"), *Me->GetName());
}

bool ASelvaEnemyAIController::IsSilenced() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < SilencedUntil;
}

void ASelvaEnemyAIController::TickSpit(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(this);
	FVector Fire;
	float Radius = 0.f;
	if (!Me || !Lights || !Lights->FindFireRefuge(Me->GetActorLocation(), 700.f, Fire, Radius))
	{
		SpitTime = 0.f;
		return;
	}
	if (SpitTime <= 0.f)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s crache sa sève sur le feu"), *Me->GetName());
	}
	SpitTime += DeltaSeconds;
	FaceTowards(Fire, DeltaSeconds);
	if (SpitTime >= 2.5f)
	{
		SpitTime = 0.f;
		if (Lights->ExtinguishFire(Fire, 200.f, Me))
		{
			UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s a éteint le feu"), *Me->GetName());
		}
	}
}

bool ASelvaEnemyAIController::TickBuried(float DeltaSeconds)
{
	ACharacter* Me = Cast<ACharacter>(GetPawn());
	if (!Me)
	{
		return false;
	}
	if (!bBuriedInit)
	{
		bBuriedInit = true;
		bBuriedNow = true;
		Me->SetActorHiddenInGame(true);
		Me->SetActorEnableCollision(false);
		Me->GetCharacterMovement()->DisableMovement();
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s s'enterre dans la boue"), *Me->GetName());
	}
	if (!bBuriedNow)
	{
		return false;
	}
	StopMoving();
	SetState(TAG_SelvaAI_State_Idle);
	// Il sent la course : un joueur qui court à moins de 7 m.
	TArray<ACharacter*> Players;
	GetLivingPlayers(GetWorld(), Players);
	for (ACharacter* P : Players)
	{
		if (SelvaAI::IsDownedPlayer(P) || P->GetVelocity().Size2D() < 380.f || FVector::Dist(P->GetActorLocation(), Me->GetActorLocation()) > 700.f)
		{
			continue;
		}
		bBuriedNow = false;
		const FVector Hole = Me->GetActorLocation();
		Me->SetActorHiddenInGame(false);
		Me->SetActorEnableCollision(true);
		Me->SetActorLocation(P->GetActorLocation() - P->GetVelocity().GetSafeNormal2D() * 90.f, false, nullptr, ETeleportType::TeleportPhysics);
		Me->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		// Il l'attrape par la cheville et le tire de 5 à 10 m vers son trou.
		FVector Pull = (Hole - P->GetActorLocation()).GetSafeNormal2D();
		if (Pull.IsNearlyZero())
		{
			Pull = -P->GetVelocity().GetSafeNormal2D();
		}
		P->LaunchCharacter(Pull * 900.f + FVector(0.f, 0.f, 150.f), true, true);
		UGameplayStatics::ApplyDamage(P, 10.f, this, Me, nullptr);
		Remember(P, P->GetActorLocation(), true);
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s surgit de la boue et tire %s par la cheville"), *Me->GetName(), *P->GetName());
		return false;
	}
	return true;
}

bool ASelvaEnemyAIController::TickMimic(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	const USelvaWatchSubsystem* Watch = USelvaWatchSubsystem::Get(this);
	APawn* Watcher = nullptr;
	if (!Me || !Watch || !Watch->IsWatched(Me, &Watcher))
	{
		bFrozenNow = false;
		return false;
	}
	if (!bFrozenNow)
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s se fige : %s s'est retourné"), *Me->GetName(), *GetNameSafe(Watcher));
	}
	bFrozenNow = true;
	StopMoving();
	SetState(TAG_SelvaAI_State_Frozen);
	return true;
}

void ASelvaEnemyAIController::TickCocoons(float DeltaSeconds)
{
	APawn* Me = GetPawn();
	if (!Me || !HasTarget())
	{
		return;
	}
	CocoonClock += DeltaSeconds;
	if (CocoonClock < GetArchetype()->CocoonInterval)
	{
		return;
	}
	CocoonClock = 0.f;
	int32 Alive = 0;
	for (TActorIterator<ASelvaCocoon> It(GetWorld()); It; ++It)
	{
		++Alive;
	}
	if (Alive >= 4)
	{
		return;
	}
	if (ASelvaCocoon::Spawn(GetWorld(), Me->GetActorLocation() - Me->GetActorForwardVector() * 160.f))
	{
		UE_LOG(LogSelva, Log, TEXT("[Bestiaire] %s pond un cocon"), *Me->GetName());
	}
}
