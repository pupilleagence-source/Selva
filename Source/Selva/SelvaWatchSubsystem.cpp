// Selva - « est-il regardé ? » (lot 2).

#include "SelvaWatchSubsystem.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaEnemyArchetype.h"
#include "SelvaEnemyCharacter.h"

bool USelvaWatchSubsystem::bMarkAllForTest = false;

namespace
{
	constexpr float ReportInterval = 0.1f;   // 10 Hz
	constexpr float MaxWatchDistance = 8000.f;
	/** Cône de l'hôte : large, il ne fait que vérifier que le joueur ne triche pas (dos tourné). */
	constexpr float ServerHalfAngle = 75.f;
	/** Sans écran (test sans affichage) : cône de 45° de chaque côté. */
	constexpr float FallbackHalfAngle = 45.f;

	bool IsGazeSensitive(const ASelvaEnemyCharacter* Enemy)
	{
		return Enemy && !Enemy->IsDead() && Enemy->GetArchetype()->Behavior == ESelvaEnemyBehavior::Smiler;
	}
}

// ---------------------------------------------------------------------------------------
// Sous-système
// ---------------------------------------------------------------------------------------

USelvaWatchSubsystem* USelvaWatchSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<USelvaWatchSubsystem>() : nullptr;
}

void USelvaWatchSubsystem::ReportSeen(APawn* Player, AActor* Watched)
{
	if (!Player || !Watched)
	{
		return;
	}
	TArray<FWatchEntry>& List = Entries.FindOrAdd(Watched);
	FWatchEntry* Entry = List.FindByPredicate([Player](const FWatchEntry& E) { return E.Player.Get() == Player; });
	if (!Entry)
	{
		Entry = &List.AddDefaulted_GetRef();
		Entry->Player = Player;
	}
	Entry->LastSeenTime = GetWorld()->GetTimeSeconds();
	Entry->bMarked = true;
}

bool USelvaWatchSubsystem::IsWatched(const AActor* Watched, APawn** OutWatcher) const
{
	const TArray<FWatchEntry>* List = Entries.Find(Watched);
	if (!List)
	{
		return false;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	for (const FWatchEntry& E : *List)
	{
		if (Now - E.LastSeenTime <= WatchFreshness && Now >= E.LastSeenTime && SelvaAI::IsLivingPlayerPawn(E.Player.Get()))
		{
			if (OutWatcher)
			{
				*OutWatcher = E.Player.Get();
			}
			return true;
		}
	}
	return false;
}

bool USelvaWatchSubsystem::IsMarked(const AActor* Watched, const APawn* Player) const
{
	if (bMarkAllForTest)
	{
		return SelvaAI::IsLivingPlayerPawn(const_cast<APawn*>(Player));
	}
	const TArray<FWatchEntry>* List = Entries.Find(Watched);
	return List && List->ContainsByPredicate([Player](const FWatchEntry& E) { return E.Player.Get() == Player && E.bMarked; });
}

void USelvaWatchSubsystem::GetMarkedPlayers(const AActor* Watched, TArray<APawn*>& Out) const
{
	Out.Reset();
	if (bMarkAllForTest)
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
			if (SelvaAI::IsLivingPlayerPawn(Pawn))
			{
				Out.Add(Pawn);
			}
		}
		return;
	}
	if (const TArray<FWatchEntry>* List = Entries.Find(Watched))
	{
		for (const FWatchEntry& E : *List)
		{
			// Un joueur mort puis revenu (nouveau pion) n'est plus marqué : le nouveau pion repart de zéro.
			if (E.bMarked && SelvaAI::IsLivingPlayerPawn(E.Player.Get()))
			{
				Out.Add(E.Player.Get());
			}
		}
	}
}

void USelvaWatchSubsystem::Mark(AActor* Watched, APawn* Player)
{
	if (!Watched || !Player)
	{
		return;
	}
	TArray<FWatchEntry>& List = Entries.FindOrAdd(Watched);
	FWatchEntry* Entry = List.FindByPredicate([Player](const FWatchEntry& E) { return E.Player.Get() == Player; });
	if (!Entry)
	{
		Entry = &List.AddDefaulted_GetRef();
		Entry->Player = Player;
	}
	Entry->bMarked = true;
}

void USelvaWatchSubsystem::Forget(const AActor* Watched)
{
	Entries.Remove(Watched);
}

bool USelvaWatchSubsystem::HasClearView(const UWorld* World, const FVector& ViewLocation, const AActor* Viewer, const AActor* Target)
{
	if (!World || !Target)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaWatch), false, Viewer);
	// Tête, torse, jambes : il suffit d'en voir un morceau.
	const FVector Center = Target->GetActorLocation();
	const float HalfHeight = Target->GetSimpleCollisionHalfHeight();
	const FVector Points[] = { Center + FVector(0.f, 0.f, HalfHeight * 0.75f), Center, Center - FVector(0.f, 0.f, HalfHeight * 0.6f) };
	for (const FVector& P : Points)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, ViewLocation, P, ECC_Visibility, Params) || Hit.GetActor() == Target)
		{
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------
// Rapporteur (sur le joueur)
// ---------------------------------------------------------------------------------------

USelvaWatchReporterComponent::USelvaWatchReporterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.f;
	SetIsReplicatedByDefault(true);
}

bool USelvaWatchReporterComponent::IsOnScreenAndVisible(const ASelvaEnemyCharacter* Enemy) const
{
	const APawn* Me = Cast<APawn>(GetOwner());
	const APlayerController* PC = Me ? Cast<APlayerController>(Me->GetController()) : nullptr;
	if (!PC || !Enemy)
	{
		return false;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Center = Enemy->GetActorLocation();
	if (FVector::DistSquared(ViewLocation, Center) > FMath::Square(MaxWatchDistance))
	{
		return false;
	}

	// Dans le cadre de l'écran : tête, torse ou pieds projetés à l'intérieur de la fenêtre.
	int32 SizeX = 0;
	int32 SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	bool bInFrame = false;
	if (SizeX > 0 && SizeY > 0)
	{
		const float HalfHeight = Enemy->GetSimpleCollisionHalfHeight();
		const FVector Points[] = { Center + FVector(0.f, 0.f, HalfHeight * 0.75f), Center, Center - FVector(0.f, 0.f, HalfHeight * 0.6f) };
		for (const FVector& P : Points)
		{
			if (FVector::DotProduct(P - ViewLocation, ViewRotation.Vector()) <= 0.f)
			{
				continue; // derrière la caméra (la projection serait inversée)
			}
			FVector2D Screen;
			if (PC->ProjectWorldLocationToScreen(P, Screen, true) && Screen.X >= 0.f && Screen.Y >= 0.f && Screen.X <= SizeX && Screen.Y <= SizeY)
			{
				bInFrame = true;
				break;
			}
		}
	}
	else
	{
		bInFrame = FVector::DotProduct((Center - ViewLocation).GetSafeNormal(), ViewRotation.Vector()) >= FMath::Cos(FMath::DegreesToRadians(FallbackHalfAngle));
	}
	return bInFrame && USelvaWatchSubsystem::HasClearView(GetWorld(), ViewLocation, Me, Enemy);
}

void USelvaWatchReporterComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const APawn* Me = Cast<APawn>(GetOwner());
	// Regard d'un joueur à l'écran seulement (pas d'un compagnon IA, sans écran).
	if (!Me || !Me->IsLocallyControlled() || !Me->IsPlayerControlled() || !SelvaAI::IsLivingPlayerPawn(const_cast<APawn*>(Me)))
	{
		return;
	}
	TimeToNextReport -= DeltaTime;
	if (TimeToNextReport > 0.f)
	{
		return;
	}
	TimeToNextReport = ReportInterval;

	TArray<ASelvaEnemyCharacter*> Seen;
	for (TActorIterator<ASelvaEnemyCharacter> It(GetWorld()); It; ++It)
	{
		if (IsGazeSensitive(*It) && IsOnScreenAndVisible(*It))
		{
			Seen.Add(*It);
		}
	}
	if (Seen.Num() > 0)
	{
		Server_ReportSeen(Seen);
	}
}

void USelvaWatchReporterComponent::Server_ReportSeen_Implementation(const TArray<ASelvaEnemyCharacter*>& Seen)
{
	APawn* Me = Cast<APawn>(GetOwner());
	USelvaWatchSubsystem* Watch = USelvaWatchSubsystem::Get(this);
	if (!Watch || !SelvaAI::IsLivingPlayerPawn(Me))
	{
		return;
	}
	// L'hôte revalide : à portée, devant le joueur (cône large, la rotation de contrôle est un peu
	// en retard), et sans obstacle depuis ses yeux.
	FVector EyeLocation;
	FRotator EyeRotation;
	Me->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(ServerHalfAngle));
	for (ASelvaEnemyCharacter* Enemy : Seen)
	{
		if (!IsGazeSensitive(Enemy))
		{
			continue;
		}
		const FVector To = Enemy->GetActorLocation() - EyeLocation;
		if (To.SizeSquared() > FMath::Square(MaxWatchDistance) || FVector::DotProduct(To.GetSafeNormal(), EyeRotation.Vector()) < CosHalf)
		{
			continue;
		}
		if (USelvaWatchSubsystem::HasClearView(GetWorld(), EyeLocation, Me, Enemy))
		{
			if (!bLoggedFirstReport)
			{
				bLoggedFirstReport = true;
				UE_LOG(LogSelva, Log, TEXT("[Regard] %s (%s) voit %s : rapport validé par l'hôte"), *Me->GetName(),
					Me->IsLocallyControlled() ? TEXT("hôte") : TEXT("invité"), *Enemy->GetName());
			}
			Watch->ReportSeen(Me, Enemy);
		}
	}
}
