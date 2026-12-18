// Selva - flèche tirée à l'arc (voir l'en-tête).

#include "SelvaArrow.h"
#include "SelvaAudio.h"

#include "SelvaFlock.h"

#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaCombatComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaShapes.h"
#include "SelvaAnimal.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaInventoryComponent.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaTrainingDummy.h"
#include "TimerManager.h"

ASelvaArrow::ASelvaArrow()
{
	bReplicates = true;
	SetReplicateMovement(true);
	InitialLifeSpan = 12.f; // perdue si elle ne touche rien
	SetNetUpdateFrequency(30.f);

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(3.f);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionResponseToAllChannels(ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Collision->SetGenerateOverlapEvents(false);
	Collision->CanCharacterStepUpOn = ECB_No;
	RootComponent = Collision;

	// Tige le long de +X (cylindre du moteur : 100 cm sur Z, pivot au centre), pointe en avant.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(SelvaShapes::CylinderPath);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(SelvaShapes::ConePath);
	Shaft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Shaft"));
	Shaft->SetupAttachment(Collision);
	Shaft->SetStaticMesh(Cylinder.Object);
	Shaft->SetRelativeLocationAndRotation(FVector(-30.f, 0.f, 0.f), FRotator(-90.f, 0.f, 0.f));
	Shaft->SetRelativeScale3D(FVector(0.012f, 0.012f, 0.66f));
	Shaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tip = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tip"));
	Tip->SetupAttachment(Collision);
	Tip->SetStaticMesh(Cone.Object);
	Tip->SetRelativeLocationAndRotation(FVector(4.f, 0.f, 0.f), FRotator(-90.f, 0.f, 0.f));
	Tip->SetRelativeScale3D(FVector(0.025f, 0.025f, 0.06f));
	Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->bRotationFollowsVelocity = true;
	Movement->bShouldBounce = false;
	Movement->ProjectileGravityScale = 0.8f;
	Movement->InitialSpeed = 0.f;
	Movement->MaxSpeed = 10000.f;
	Movement->bAutoActivate = false;
}

void ASelvaArrow::BeginPlay()
{
	Super::BeginPlay();
	SelvaShapes::ApplyColor(Shaft, FLinearColor(0.45f, 0.32f, 0.18f));
	SelvaShapes::ApplyColor(Tip, ItemId == SelvaItems::Ids::BoneArrow ? FLinearColor(0.85f, 0.82f, 0.72f) : FLinearColor(0.35f, 0.35f, 0.37f));
	if (AActor* Shooter = GetInstigator())
	{
		Collision->IgnoreActorWhenMoving(Shooter, true);
	}
	Movement->OnProjectileStop.AddDynamic(this, &ASelvaArrow::HandleStop);
}

void ASelvaArrow::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASelvaArrow, LaunchVelocity);
	DOREPLIFETIME(ASelvaArrow, ItemId);
	DOREPLIFETIME(ASelvaArrow, bStuck);
}

void ASelvaArrow::Launch(const FVector& Direction, float Speed, float InDamage, FName InItemId, float InRecoverChance)
{
	Damage = InDamage;
	ItemId = InItemId;
	RecoverChance = InRecoverChance;
	LaunchVelocity = Direction.GetSafeNormal() * Speed;
	SelvaShapes::ApplyColor(Tip, ItemId == SelvaItems::Ids::BoneArrow ? FLinearColor(0.85f, 0.82f, 0.72f) : FLinearColor(0.35f, 0.35f, 0.37f));
	OnRep_Launch();
}

void ASelvaArrow::MakeHarpoon()
{
	bAlwaysRecover = true;
	RecoverChance = 1.f;
	Movement->ProjectileGravityScale = 1.4f; // lourd : portée utile d'une quinzaine de mètres
	SetLifeSpan(6.f);
}

void ASelvaArrow::DropRecoverable(const FVector& Spot)
{
	if (HasAuthority() && !ItemId.IsNone())
	{
		ASelvaItemPickup::SpawnPickup(GetWorld(), ItemId, 1, Spot, GetActorRotation().Yaw);
	}
}

void ASelvaArrow::LifeSpanExpired()
{
	// Harpon parti dans le vide (ou resté planté) : il retombe là où il est, jamais perdu.
	if (bAlwaysRecover && HasAuthority())
	{
		if (!bDone || GetAttachParentActor())
		{
			DropRecoverable(GetActorLocation());
		}
	}
	Super::LifeSpanExpired();
}

void ASelvaArrow::OnRep_Launch()
{
	if (!bDone && !LaunchVelocity.IsNearlyZero() && !Movement->IsActive())
	{
		if (ItemId == SelvaItems::Ids::Harpoon)
		{
			Movement->ProjectileGravityScale = 1.4f; // même cloche que le serveur (MakeHarpoon)
		}
		Movement->Velocity = LaunchVelocity;
		Movement->Activate(true);
	}
}

bool ASelvaArrow::IsCombatTarget(const AActor* Target, const AActor* Attacker, bool bFriendlyFire)
{
	if (!IsValid(Target) || Target == Attacker || !Target->CanBeDamaged())
	{
		return false;
	}
	if (Target->ActorHasTag(TEXT("SelvaCible")))
	{
		return true;
	}
	const APawn* Pawn = Cast<APawn>(Target);
	if (!Pawn)
	{
		return false;
	}
	// Autres joueurs : seulement si le tir ami est actif (dégâts réduits, voir USelvaCombatComponent).
	return bFriendlyFire || !SelvaAI::IsSurvivorPawn(Pawn); // compagnons IA compris
}

bool ASelvaArrow::IsTargetDown(const AActor* Target)
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return true;
	}
	if (const ASelvaTrainingDummy* Dummy = Cast<ASelvaTrainingDummy>(Target))
	{
		return Dummy->IsDown();
	}
	if (Target->IsA<ASelvaFlock>())
	{
		return true; // oiseau ou poisson : il tombe aussitôt, la flèche avec
	}
	if (const ASelvaEnemyCharacter* Enemy = Cast<ASelvaEnemyCharacter>(Target))
	{
		return Enemy->IsDead();
	}
	if (const ASelvaAnimal* Animal = Cast<ASelvaAnimal>(Target))
	{
		return Animal->IsDead();
	}
	if (const USelvaSurvivalComponent* Survival = Target->FindComponentByClass<USelvaSurvivalComponent>())
	{
		return Survival->IsDead();
	}
	return false;
}

void ASelvaArrow::OnRep_Stuck()
{
	if (bStuck)
	{
		// Plantée : la visée (canal Visibility) la trouve pour E, rien d'autre ne la heurte.
		Movement->StopMovementImmediately();
		Movement->Deactivate();
		Collision->SetSphereRadius(8.f);
		Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
		Collision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}
}

bool ASelvaArrow::ServerRecover(APawn* By)
{
	if (!HasAuthority() || !IsRecoverable() || IsActorBeingDestroyed() || !By)
	{
		return false;
	}
	USelvaInventoryComponent* Inventory = By->FindComponentByClass<USelvaInventoryComponent>();
	if (!Inventory || Inventory->AddItem(ItemId, 1) <= 0)
	{
		return false;
	}
	UE_LOG(LogSelva, Log, TEXT("[Combat] %s reprend une flèche plantée"), *By->GetName());
	bStuck = false;
	Destroy();
	return true;
}

void ASelvaArrow::ServerCheckHost()
{
	if (!HasAuthority() || IsActorBeingDestroyed())
	{
		return;
	}
	AActor* Host = GetAttachParentActor();
	if (Host && !IsTargetDown(Host))
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(HostTimer);
	// La créature est tombée : la flèche se détache et tombe à côté du corps, sauf si elle a cassé.
	const FVector Spot = Host ? Host->GetActorLocation() + FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), 0.f) : GetActorLocation();
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	if (!ItemId.IsNone() && FMath::FRand() < RecoverChance)
	{
		DropRecoverable(Spot);
	}
	Destroy();
}

void ASelvaArrow::HandleStop(const FHitResult& Hit)
{
	if (bDone)
	{
		return;
	}
	bDone = true;
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SelvaSound::PlayAt(this, SelvaSound::ImpactKeyFor(Hit.GetActor(), Hit.GetComponent(), TEXT("Fleche.Impact")), Hit.ImpactPoint);
	if (!HasAuthority())
	{
		if (bStuck)
		{
			OnRep_Stuck(); // le serveur l'a déjà dite plantée : garder sa collision de visée
		}
		return;
	}
	AActor* Target = Hit.GetActor();
	APawn* Shooter = GetInstigator();
	// L'impact s'entend un peu (8 m) : un Greffé touché ou frôlé se retourne.
	SelvaAI::ReportNoise(Shooter ? static_cast<AActor*>(Shooter) : this, GetActorLocation(), 0.6f, TAG_SelvaNoise_Impact, 800.f);
	const USelvaCombatComponent* Combat = Shooter ? Shooter->FindComponentByClass<USelvaCombatComponent>() : nullptr;
	if (IsCombatTarget(Target, Shooter, Combat && Combat->bFriendlyFire))
	{
		const FVector Direction = GetActorForwardVector();
		UGameplayStatics::ApplyPointDamage(Target, Damage, Direction, Hit, Shooter ? Shooter->GetController() : nullptr, this, UDamageType::StaticClass());
		UE_LOG(LogSelva, Log, TEXT("[Combat] Flèche : %s touché (%.0f dégâts, os %s)"), *Target->GetName(), Damage, *Hit.BoneName.ToString());
		if (Combat)
		{
			const_cast<USelvaCombatComponent*>(Combat)->NotifyHit(Target);
		}
		if (bAlwaysRecover)
		{
			// Harpon : il ressort de la plaie et tombe au pied de la cible.
			DropRecoverable(Hit.ImpactPoint - Direction * 30.f);
			Destroy();
			return;
		}
		// Reste plantée dans la cible ; à sa mort, elle tombe à côté du corps (ServerCheckHost).
		if (USceneComponent* HitComponent = Hit.GetComponent())
		{
			AttachToComponent(HitComponent, FAttachmentTransformRules::KeepWorldTransform, Hit.BoneName);
		}
		Movement->StopMovementImmediately();
		Movement->Deactivate();
		SetLifeSpan(180.f);
		GetWorldTimerManager().SetTimer(HostTimer, this, &ASelvaArrow::ServerCheckHost, 0.5f, true);
		return;
	}
	// Harpon : il retombe au sol, à ramasser (jamais perdu).
	if (bAlwaysRecover)
	{
		DropRecoverable(Hit.bBlockingHit ? Hit.ImpactPoint + Hit.ImpactNormal * 4.f : GetActorLocation());
		Destroy();
		return;
	}
	// Décor : la flèche reste plantée là où elle a touché (sauf si elle casse) ; E la reprend.
	if (!ItemId.IsNone() && FMath::FRand() < RecoverChance)
	{
		if (Hit.bBlockingHit)
		{
			SetActorLocation(Hit.ImpactPoint - GetActorForwardVector() * 4.f);
		}
		bStuck = true;
		OnRep_Stuck();
		SetLifeSpan(600.f);
		ForceNetUpdate();
		return;
	}
	UE_LOG(LogSelva, Verbose, TEXT("[Combat] Flèche cassée à l'impact"));
	Destroy();
}
