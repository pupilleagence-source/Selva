// Selva - test du lot 7 (bestiaire) : Selva mutanttest 7 [souriant|entrelacs|paroi|souche|pendu|noye|autres].
//
// Sur L_Sandbox, autour de l'hôte immobile : un plafond (dalle à 4,3 m) et un mur posés pour le test.
//   souriant  : frappé sans le regarder, rien ; frappé de face en le regardant, il meurt.
//   entrelacs : bondit au plafond, y court, tombe sur l'hôte ; un second, touché au plafond, tombe
//               sonné et lâche ses spores ; tous deux meurent.
//   paroi     : sans plafond, un mur entre lui et l'hôte : il grimpe, passe par-dessus et redescend.
//   souche    : un mur de racines jaillit derrière l'hôte ; on le tranche ; la Souche meurt.
//   pendu     : pendu parmi des formes inertes ; tombe sur l'hôte seul en dessous et l'étreint ;
//               l'hôte (seul en partie) se dégage ; le Pendu se relève et se bat au sol ; un second
//               tombe quand on brûle sa liane et chasse ; un troisième rate un joueur qui court.
//   noye      : flotte inerte, se redresse, saisit le plongeur et arrache son tuyau, lâche frappé ;
//               près d'un feu il reste dans l'eau, sinon il sort.
//   veilleur  : une lampe braquée ou une torche qui le touche le fige ; la lueur d'un feu, non.
//   autres    : Blindé (dos fragile), Souffleur (n'entend que les voix, se tait touché à la nuque),
//               Gorgé (éteint le feu, sa sève aussi), Fouisseur (surgit sous un joueur qui court),
//               Cinquième (se fige regardé), cocons de la Porteuse, Échassier : tous tués.

#include "SelvaMutantTestLots.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Selva.h"
#include "SelvaAITypes.h"
#include "SelvaBestiaryActors.h"
#include "SelvaCharacter.h"
#include "SelvaDownedComponent.h"
#include "SelvaEnemyAIController.h"
#include "SelvaEnemyCharacter.h"
#include "SelvaFireDamageType.h"
#include "SelvaLightSubsystem.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaShapes.h"
#include "SelvaSporeCloud.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaWatchSubsystem.h"
#include "SelvaWater.h"

namespace SelvaMutantTests
{
	namespace
	{
		struct FLot7
		{
			FVector Home = FVector::ZeroVector;   // l'hôte au départ
			float Ground = 0.f;                   // altitude du sol sous l'hôte
			FVector Fwd = FVector::ForwardVector; // devant l'hôte
			FVector Side = FVector::RightVector;
			TArray<TWeakObjectPtr<AActor>> Props;
			TWeakObjectPtr<AActor> Ceiling;
			TWeakObjectPtr<AActor> Wall;
			TWeakObjectPtr<ASelvaEnemyCharacter> E1;
			TWeakObjectPtr<ASelvaEnemyCharacter> E2;
			float MaxZ = -1.e9f;
			bool bWasOnCeiling = false;
			bool bLanded = false;
			int32 Greffes = 0;
			float Health = 0.f;
			FVector Fire = FVector::ZeroVector;
			FVector Pool = FVector::ZeroVector;   // centre de l'eau (au sol)
			FVector Spot = FVector::ZeroVector;
		};

		ASelvaEnemyAIController* AIOf(ASelvaEnemyCharacter* E)
		{
			return E ? Cast<ASelvaEnemyAIController>(E->GetController()) : nullptr;
		}

		AActor* SpawnBlock(UWorld* World, const FVector& Center, const FRotator& Rotation, const FVector& SizeCm)
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Block = World->SpawnActor<AStaticMeshActor>(Center, Rotation, Params);
			if (Block && Cube)
			{
				UStaticMeshComponent* Mesh = Block->GetStaticMeshComponent();
				Mesh->SetMobility(EComponentMobility::Movable);
				Mesh->SetStaticMesh(Cube);
				Mesh->SetWorldScale3D(SizeCm / 100.f);
				Mesh->SetCollisionProfileName(TEXT("BlockAll"));
				SelvaShapes::ApplyColor(Mesh, FLinearColor(0.2f, 0.18f, 0.16f));
			}
			return Block;
		}

		void Place(ASelvaEnemyCharacter* E, const FVector& GroundPoint, const FVector& FaceTo)
		{
			if (E)
			{
				const float Half = E->GetSimpleCollisionHalfHeight();
				E->SetActorLocationAndRotation(GroundPoint + FVector(0.f, 0.f, Half + 5.f), (FaceTo - GroundPoint).GetSafeNormal2D().Rotation(),
					false, nullptr, ETeleportType::TeleportPhysics);
			}
		}

		void Kill(ASelvaEnemyCharacter* E)
		{
			if (E && !E->IsDead())
			{
				E->TakeDamage(100000.f, FDamageEvent(), nullptr, nullptr);
			}
		}

		void StandUp(ASelvaCharacter* H)
		{
			if (USelvaDownedComponent* Downed = H->FindComponentByClass<USelvaDownedComponent>())
			{
				Downed->SetStanding(TEXT("test"));
			}
			if (H->GetCharacterMovement()->MovementMode == MOVE_None)
			{
				H->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			}
			H->GetSurvival()->Heal(1000.f);
		}
	}

	void StartLot7(ASelvaCharacter* Caller, const FString& Only)
	{
		TSharedRef<FRun> R = MakeShared<FRun>(Caller, TEXT("7"));
		UWorld* W = Caller->GetWorld();
		TSharedRef<FLot7> S = MakeShared<FLot7>();
		auto Want = [Only](const TCHAR* Part) { return Only.IsEmpty() || Only == Part; };
		auto HostAt = [R, S](const FVector& GroundPoint)
		{
			R->Host()->SetActorLocation(GroundPoint + FVector(0.f, 0.f, R->Host()->GetSimpleCollisionHalfHeight() + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
		};
		auto G = [S](const FVector& V) { return FVector(V.X, V.Y, S->Ground); };
		auto PutCeiling = [S, W]()
		{
			if (!S->Ceiling.IsValid())
			{
				S->Ceiling = SpawnBlock(W, FVector(S->Home.X, S->Home.Y, S->Ground + 430.f + 20.f), FRotator::ZeroRotator, FVector(4000.f, 4000.f, 40.f));
				S->Props.Add(S->Ceiling);
			}
		};
		auto RemoveCeiling = [S]()
		{
			if (S->Ceiling.IsValid())
			{
				S->Ceiling->Destroy();
			}
		};
		float T = 0.5f;

		R->At(T, [R, S, W]()
		{
			KillAllEnemies(W);
			ASelvaCharacter* H = R->Host();
			StandUp(H);
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaLot7), false, H);
			S->Home = H->GetActorLocation();
			S->Ground = W->LineTraceSingleByObjectType(Hit, S->Home, S->Home - FVector(0.f, 0.f, 500.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params)
				? Hit.ImpactPoint.Z : S->Home.Z - H->GetSimpleCollisionHalfHeight();
			S->Fwd = H->GetActorForwardVector().GetSafeNormal2D();
			S->Side = FVector::CrossProduct(FVector::UpVector, S->Fwd);
		});
		T += 0.5f;

		// --- Souriant ------------------------------------------------------------------------
		if (Want(TEXT("souriant")))
		{
			R->At(T, [R, S, W, G]()
			{
				ASelvaEnemyAIController::bFrozen = true; // il ne fonce pas pendant qu'on tourne la tête
				S->E1 = SpawnOne(W, S->Home, TEXT("souriant"), 600.f, 700.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 600.f), S->Home);
				R->PC->SetControlRotation((-S->Fwd).Rotation()); // l'hôte regarde ailleurs
			});
			R->At(T + 0.4f, [R, S]()
			{
				ASelvaEnemyCharacter* E = S->E1.Get();
				const float Applied = E ? E->TakeDamage(500.f, FDamageEvent(), R->PC.Get(), R->Host()) : -1.f;
				R->Check(E && Applied == 0.f && !E->IsDead(), TEXT("Souriant frappé sans être regardé : rien"));
				R->PC->SetControlRotation(S->Fwd.Rotation()); // l'hôte le regarde, de face
			});
			R->At(T + 0.8f, [R, S]()
			{
				ASelvaEnemyCharacter* E = S->E1.Get();
				if (E)
				{
					E->TakeDamage(500.f, FDamageEvent(), R->PC.Get(), R->Host());
				}
				R->Check(!E || E->IsDead(), TEXT("Souriant frappé de face, en le regardant : il meurt"));
				ASelvaEnemyAIController::bFrozen = false;
			});
			T += 1.5f;
		}

		// --- Entrelacs : plafond ----------------------------------------------------------------
		if (Want(TEXT("entrelacs")))
		{
			R->At(T, [R, S, W, G, PutCeiling]()
			{
				KillAllEnemies(W);
				PutCeiling();
				StandUp(R->Host());
				S->Health = R->Host()->GetSurvival()->GetHealth();
				S->MaxZ = -1.e9f;
				S->bWasOnCeiling = false;
				S->bLanded = false;
				S->E1 = SpawnOne(W, S->Home, TEXT("entrelacs"), 1200.f, 1300.f);
				Place(S->E1.Get(), G(S->Home + S->Side * 1200.f), S->Home);
				if (ASelvaEnemyAIController* AI = AIOf(S->E1.Get()))
				{
					AI->bForceClimb = true;
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
				R->Check(S->E1.IsValid() && S->Ceiling.IsValid(), TEXT("plafond à 4,3 m, Entrelacs à 12 m"));
			});
			for (float Poll = 0.25f; Poll < 10.f; Poll += 0.25f)
			{
				R->At(T + Poll, [R, S]()
				{
					ASelvaEnemyCharacter* E = S->E1.Get();
					ASelvaEnemyAIController* AI = AIOf(E);
					if (!E || !AI)
					{
						return;
					}
					S->MaxZ = FMath::Max(S->MaxZ, float(E->GetActorLocation().Z));
					if (AI->IsCrawling() && AI->GetCrawlNormal().Z < -0.5f)
					{
						S->bWasOnCeiling = true;
					}
					else if (S->bWasOnCeiling && !AI->IsCrawling() && FVector::Dist2D(E->GetActorLocation(), R->Host()->GetActorLocation()) < 300.f)
					{
						S->bLanded = true;
					}
				});
			}
			R->At(T + 10.f, [R, S]()
			{
				R->Check(S->bWasOnCeiling && S->MaxZ > S->Ground + 300.f, FString::Printf(TEXT("Entrelacs : bondit et court au plafond (%.1f m au-dessus du sol)"), (S->MaxZ - S->Ground) / 100.f));
				const bool bHurt = R->Host()->GetSurvival()->GetHealth() < S->Health;
				R->Check(S->bLanded || bHurt, TEXT("Entrelacs : se laisse tomber sur l'hôte"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Entrelacs tué"));
			});
			R->At(T + 10.5f, [R, S, W, G]()
			{
				StandUp(R->Host());
				S->E2 = SpawnOne(W, S->Home, TEXT("entrelacs"), 1000.f, 1100.f);
				Place(S->E2.Get(), G(S->Home - S->Side * 1000.f), S->Home);
				if (ASelvaEnemyAIController* AI = AIOf(S->E2.Get()))
				{
					AI->bForceClimb = true;
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
			});
			R->At(T + 12.f, [R, S, W]()
			{
				ASelvaEnemyCharacter* E = S->E2.Get();
				ASelvaEnemyAIController* AI = AIOf(E);
				const bool bUp = AI && AI->IsCrawling();
				int32 CloudsBefore = 0;
				for (TActorIterator<ASelvaSporeCloud> It(W); It; ++It) { ++CloudsBefore; }
				if (E)
				{
					E->TakeDamage(8.f, FDamageEvent(), R->PC.Get(), R->Host()); // un tir dans les bras
				}
				int32 Clouds = 0;
				for (TActorIterator<ASelvaSporeCloud> It(W); It; ++It) { ++Clouds; }
				R->Check(bUp && AI && !AI->IsCrawling() && AI->IsStaggered(), TEXT("Entrelacs touché au plafond : il tombe, sonné"));
				R->Check(Clouds > CloudsBefore, TEXT("Entrelacs touché : nuage de spores"));
			});
			R->At(T + 13.f, [R, S]()
			{
				Kill(S->E2.Get());
				R->Check(!S->E2.IsValid() || S->E2->IsDead(), TEXT("second Entrelacs tué"));
			});
			T += 14.f;
		}

		// --- Entrelacs : par-dessus un mur ----------------------------------------------------
		if (Want(TEXT("paroi")))
		{
			R->At(T, [R, S, W, G, HostAt, RemoveCeiling]()
			{
				KillAllEnemies(W);
				RemoveCeiling();
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->MaxZ = -1.e9f;
				S->bLanded = false;
				// Mur de 3 m, 10 m de large, à 5 m devant l'hôte ; l'Entrelacs de l'autre côté.
				S->Wall = SpawnBlock(W, G(S->Home + S->Fwd * 500.f) + FVector(0.f, 0.f, 150.f), S->Fwd.Rotation(), FVector(40.f, 1000.f, 300.f));
				S->Props.Add(S->Wall);
				S->E1 = SpawnOne(W, S->Home, TEXT("entrelacs"), 900.f, 1000.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 850.f), S->Home);
				if (ASelvaEnemyAIController* AI = AIOf(S->E1.Get()))
				{
					AI->bForceClimb = true;
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
			});
			// Relevé fin (20 fois par seconde) : par bonds, l'Entrelacs franchit le sommet en moins de 0,3 s.
			for (float Poll = 0.25f; Poll < 12.f; Poll += 0.05f)
			{
				R->At(T + Poll, [R, S]()
				{
					if (ASelvaEnemyCharacter* E = S->E1.Get())
					{
						S->MaxZ = FMath::Max(S->MaxZ, float(E->GetActorLocation().Z));
						const float Ahead = FVector::DotProduct(E->GetActorLocation() - S->Home, S->Fwd);
						if (Ahead < 450.f && S->MaxZ > S->Ground + 250.f)
						{
							S->bLanded = true; // passé du côté de l'hôte, par en haut
						}
					}
				});
			}
			R->At(T + 12.f, [R, S]()
			{
				R->Check(S->MaxZ > S->Ground + 250.f, FString::Printf(TEXT("Entrelacs : grimpe au mur (%.1f m)"), (S->MaxZ - S->Ground) / 100.f));
				R->Check(S->bLanded, TEXT("Entrelacs : passe par-dessus le mur, du côté de l'hôte"));
				Kill(S->E1.Get());
				if (S->Wall.IsValid())
				{
					S->Wall->Destroy();
				}
			});
			T += 12.5f;
		}

		// --- Souche ------------------------------------------------------------------------------
		if (Want(TEXT("souche")))
		{
			R->At(T, [R, S, W, G, HostAt]()
			{
				KillAllEnemies(W);
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("souche"), 900.f, 1000.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 900.f), S->Home);
				if (ASelvaEnemyAIController* AI = AIOf(S->E1.Get()))
				{
					AI->ReceiveAlert(R->Host(), R->Host()->GetActorLocation());
				}
			});
			R->At(T + 3.f, [R, S, W]()
			{
				ASelvaRootWall* Found = nullptr;
				for (TActorIterator<ASelvaRootWall> It(W); It; ++It) { Found = *It; }
				const bool bBehind = Found && FVector::DotProduct(Found->GetActorLocation() - R->Host()->GetActorLocation(), -S->Fwd) > 100.f;
				R->Check(Found && bBehind, TEXT("Souche : un mur de racines coupe la galerie derrière l'hôte"));
				if (Found)
				{
					Found->TakeDamage(30.f, FDamageEvent(USelvaFireDamageType::StaticClass()), R->PC.Get(), R->Host()); // x3 au feu
				}
			});
			R->At(T + 3.5f, [R, S, W]()
			{
				int32 Walls = 0;
				for (TActorIterator<ASelvaRootWall> It(W); It; ++It) { if (!It->IsActorBeingDestroyed()) { ++Walls; } }
				R->Check(Walls == 0, TEXT("mur de racines brûlé et tranché"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Souche tuée"));
			});
			T += 4.f;
		}

		// --- Pendus ------------------------------------------------------------------------------
		if (Want(TEXT("pendu")))
		{
			R->At(T, [R, S, W, G, HostAt, PutCeiling]()
			{
				KillAllEnemies(W);
				PutCeiling();
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("pendu"), 400.f, 500.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 400.f), S->Home);
			});
			R->At(T + 1.f, [R, S, W, G, HostAt]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				int32 Shapes = 0;
				for (TActorIterator<ASelvaHangedShape> It(W); It; ++It) { ++Shapes; }
				R->Check(AI && AI->IsHanging() && S->E1->GetActorLocation().Z > S->Ground + 200.f, TEXT("Pendu : pendu au plafond"));
				R->Check(Shapes >= 3, FString::Printf(TEXT("Pendu : parmi %d formes inertes"), Shapes));
				S->Health = R->Host()->GetSurvival()->GetHealth();
				if (S->E1.IsValid())
				{
					HostAt(G(S->E1->GetActorLocation())); // l'hôte, seul, passe dessous
				}
			});
			R->At(T + 3.5f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsHoldingVictim() && AI->GetHangVictim() == R->Host(), TEXT("Pendu : tombe sur le joueur seul et l'étreint"));
				R->Check(R->Host()->GetCharacterMovement()->MovementMode == MOVE_None, TEXT("Pendu : le joueur ne peut plus bouger"));
				R->Check(R->Host()->GetSurvival()->GetHealth() < S->Health, TEXT("Pendu : il serre"));
				if (S->E1.IsValid())
				{
					S->E1->TakeDamage(15.f, FDamageEvent(), R->PC.Get(), R->Host()); // seul en partie : il peut se dégager
				}
			});
			R->At(T + 4.f, [R, S, W, G]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsHoldingVictim() && R->Host()->GetCharacterMovement()->MovementMode != MOVE_None, TEXT("Pendu : frappé, il lâche prise"));
				StandUp(R->Host());
				S->Health = R->Host()->GetSurvival()->GetHealth();
			});
			R->At(T + 8.f, [R, S, W, G]()
			{
				// Il se relève et se bat au sol : il frappe l'hôte, en bonds désordonnés.
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsPenduOnGround() && S->E1->GetActorLocation().Z < S->Ground + 200.f, TEXT("Pendu : au sol, il se relève et se bat"));
				R->Check(R->Host()->GetSurvival()->GetHealth() < S->Health, TEXT("Pendu au sol : il frappe l'hôte"));
				R->Check(AI && AI->GetErraticLunges() > 0, FString::Printf(TEXT("Pendu au sol : bonds désordonnés (%d)"), AI ? AI->GetErraticLunges() : 0));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Pendu tué"));
				StandUp(R->Host());
				S->E2 = SpawnOne(W, S->Home, TEXT("pendu"), 900.f, 1000.f);
				Place(S->E2.Get(), G(S->Home - S->Fwd * 900.f), S->Home);
			});
			R->At(T + 9.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E2.Get());
				const bool bWasHanging = AI && AI->IsHanging();
				if (S->E2.IsValid())
				{
					S->E2->TakeDamage(5.f, FDamageEvent(USelvaFireDamageType::StaticClass()), R->PC.Get(), R->Host());
				}
				R->Check(bWasHanging && AI && !AI->IsHanging() && !AI->IsHoldingVictim(), TEXT("Pendu : liane brûlée, il tombe"));
			});
			R->At(T + 11.f, [R, S, W, G]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E2.Get());
				R->Check(AI && AI->IsPenduOnGround() && AI->HasTarget(), TEXT("Pendu tombé de sa liane : il chasse au sol"));
				Kill(S->E2.Get());
				R->Check(!S->E2.IsValid() || S->E2->IsDead(), TEXT("second Pendu tué"));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("pendu"), 400.f, 500.f);
				Place(S->E1.Get(), G(S->Home + S->Side * 400.f), S->Home);
			});
			R->At(T + 12.f, [R, S, G, HostAt]()
			{
				// L'hôte court sous un troisième Pendu : il tombe à côté et le rate.
				if (S->E1.IsValid())
				{
					const FVector Under = G(S->E1->GetActorLocation());
					HostAt(Under - S->Fwd * 400.f);
					R->Host()->LaunchCharacter(S->Fwd * 900.f + FVector(0.f, 0.f, 150.f), true, true);
				}
			});
			R->At(T + 12.6f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsPenduOnGround() && !AI->IsHoldingVictim(), TEXT("Pendu : joueur qui court, il tombe à côté et le rate"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("troisième Pendu tué"));
			});
			T += 13.f;
		}

		// --- Noyés -----------------------------------------------------------------------------
		if (Want(TEXT("noye")))
		{
			R->At(T, [R, S, W, G, HostAt, RemoveCeiling]()
			{
				KillAllEnemies(W);
				RemoveCeiling();
				HostAt(G(S->Home));
				StandUp(R->Host());
				// Un bassin de 14 x 14 m, 6 m d'eau, à 15 m devant l'hôte.
				S->Pool = G(S->Home + S->Fwd * 1500.f);
				S->Props.Add(ASelvaWaterZone::Spawn(W, S->Pool + FVector(0.f, 0.f, 300.f), FVector(700.f, 700.f, 300.f)));
				S->E1 = SpawnOne(W, S->Home, TEXT("noye"), 1400.f, 1500.f);
				Place(S->E1.Get(), S->Pool, S->Home);
			});
			R->At(T + 1.f, [R, S, G, HostAt]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsDrownedFloating() && S->E1->GetActorLocation().Z > S->Ground + 450.f, TEXT("Noyé : flotte, inerte, face dans l'eau"));
				// L'hôte plonge dans le bassin, à 4 m de lui.
				HostAt(S->Pool - S->Fwd * 400.f);
			});
			R->At(T + 1.6f, [R, S]()
			{
				USelvaBreathComponent* Breath = R->Host()->FindComponentByClass<USelvaBreathComponent>();
				R->Check(R->Host()->GetCharacterMovement()->MovementMode == MOVE_Swimming && Breath && Breath->IsUnderwater(), TEXT("eau : l'hôte nage, son air baisse"));
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsDrownedFloating(), TEXT("Noyé : un plongeur passe près de lui, il se redresse"));
			});
			R->At(T + 3.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				USelvaBreathComponent* Breath = R->Host()->FindComponentByClass<USelvaBreathComponent>();
				R->Check(AI && AI->IsHoldingDiver() && AI->GetDiver() == R->Host(), TEXT("Noyé : nage vite et saisit le plongeur"));
				R->Check(Breath && Breath->IsHosePulled(), TEXT("Noyé : il arrache le tuyau d'air"));
				S->Health = Breath ? Breath->GetAir() : 0.f;
			});
			R->At(T + 4.f, [R, S]()
			{
				USelvaBreathComponent* Breath = R->Host()->FindComponentByClass<USelvaBreathComponent>();
				const float Lost = Breath ? S->Health - Breath->GetAir() : 0.f;
				R->Check(Lost > 3.f, FString::Printf(TEXT("Noyé : l'air fond cinq fois plus vite (%.1f s perdues en 1 s)"), Lost));
				if (S->E1.IsValid())
				{
					S->E1->TakeDamage(10.f, FDamageEvent(), R->PC.Get(), R->Host()); // coup de harpon du plongeur
				}
			});
			R->At(T + 4.3f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsHoldingDiver(), TEXT("Noyé : frappé, il lâche le plongeur"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Noyé tué"));
			});
			R->At(T + 5.f, [R, S, W, G, HostAt]()
			{
				// Sur la berge, près d'un feu : le Noyé réveillé reste dans l'eau.
				S->Spot = S->Pool - S->Fwd * 950.f;
				HostAt(S->Spot);
				StandUp(R->Host());
				if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
				{
					Lights->AddTestFire(S->Spot + S->Side * 150.f, USelvaLightSubsystem::CampfireRefugeRadius);
				}
				S->E2 = SpawnOne(W, S->Home, TEXT("noye"), 1000.f, 1100.f);
				Place(S->E2.Get(), S->Pool - S->Fwd * 300.f, S->Home);
			});
			R->At(T + 5.5f, [R, S]()
			{
				if (S->E2.IsValid())
				{
					S->E2->TakeDamage(1.f, FDamageEvent(), R->PC.Get(), R->Host()); // une pierre le réveille
				}
			});
			R->At(T + 8.5f, [R, S, W]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E2.Get());
				const bool bInWater = S->E2.IsValid() && ASelvaWaterZone::FindWater(W, S->E2->GetActorLocation(), 20.f);
				R->Check(AI && bInWater && AI->IsWaitingAtShore() && !AI->IsDrownedAshore(), TEXT("Noyé : près d'un feu, il ne sort pas de l'eau"));
				if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
				{
					Lights->ClearTestFires();
				}
			});
			R->At(T + 10.f, [R, S, W]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E2.Get());
				R->Check(AI && AI->IsDrownedAshore(), TEXT("Noyé : feu éteint, il sort de l'eau et le chasse"));
				Kill(S->E2.Get());
				R->Check(!S->E2.IsValid() || S->E2->IsDead(), TEXT("second Noyé tué"));
			});
			T += 10.5f;
		}

		// --- Veilleur : lampe braquée ou torche qui le touche le figent, pas un feu de camp ---
		if (Want(TEXT("veilleur")))
		{
			auto SetLight = [R](ESelvaPlayerLightMode Mode)
			{
				if (USelvaPlayerLightComponent* Light = R->Host()->FindComponentByClass<USelvaPlayerLightComponent>())
				{
					Light->RequestMode(Mode);
				}
			};
			auto AimAt = [R](const AActor* Target)
			{
				if (Target && R->PC.IsValid())
				{
					FVector Eye; FRotator Unused;
					R->Host()->GetActorEyesViewPoint(Eye, Unused);
					R->PC->SetControlRotation((Target->GetActorLocation() - Eye).Rotation());
				}
			};
			R->At(T, [R, S, W, G, HostAt, RemoveCeiling, SetLight, AimAt]()
			{
				KillAllEnemies(W);
				RemoveCeiling();
				ASelvaEnemyAIController::bFrozen = false;
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("veilleur"), 1200.f, 1300.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 1200.f), S->Home);
				AimAt(S->E1.Get());
				SetLight(ESelvaPlayerLightMode::Flashlight);
			});
			R->At(T + 1.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsFrozen() && !AI->IsTorchTouching(), TEXT("Veilleur : la lampe braquée sur lui le fige"));
				S->Spot = S->E1.IsValid() ? S->E1->GetActorLocation() : FVector::ZeroVector;
			});
			R->At(T + 3.f, [R, S, SetLight]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				const float Moved = S->E1.IsValid() ? FVector::Dist2D(S->E1->GetActorLocation(), S->Spot) : 0.f;
				R->Check(AI && AI->IsFrozen() && Moved < 50.f, FString::Printf(TEXT("Veilleur : figé tant que la lampe le vise (bougé de %.0f cm)"), Moved));
				SetLight(ESelvaPlayerLightMode::Off);
			});
			R->At(T + 4.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsFrozen(), TEXT("Veilleur : lampe éteinte, il repart"));
			});
			R->At(T + 4.2f, [R, S, G, HostAt, SetLight]()
			{
				// Torche brandie à bout de bras, sans faisceau : le regard est tourné ailleurs.
				const FVector At = G(S->Home + S->Fwd * 600.f);
				Place(S->E1.Get(), At, S->Home);
				HostAt(At - S->Fwd * 130.f);
				StandUp(R->Host());
				if (R->PC.IsValid())
				{
					R->PC->SetControlRotation((-S->Fwd).Rotation());
				}
				SetLight(ESelvaPlayerLightMode::Torch);
			});
			R->At(T + 5.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsFrozen() && AI->IsTorchTouching(), TEXT("Veilleur : une torche qui le touche le fige"));
				S->Spot = S->E1.IsValid() ? S->E1->GetActorLocation() : FVector::ZeroVector;
			});
			R->At(T + 7.f, [R, S, SetLight]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				const float Moved = S->E1.IsValid() ? FVector::Dist2D(S->E1->GetActorLocation(), S->Spot) : 0.f;
				R->Check(AI && AI->IsFrozen() && Moved < 50.f, FString::Printf(TEXT("Veilleur : figé tant que la torche brûle (bougé de %.0f cm)"), Moved));
				StandUp(R->Host());
				SetLight(ESelvaPlayerLightMode::Off);
			});
			R->At(T + 8.f, [R, S, W, G, HostAt]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsFrozen(), TEXT("Veilleur : torche éteinte, il repart"));
				// Feu de camp tout près, aucune lumière tenue : il ne se fige pas.
				HostAt(G(S->Home));
				StandUp(R->Host());
				const FVector At = G(S->Home + S->Fwd * 1200.f);
				Place(S->E1.Get(), At, S->Home);
				if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
				{
					Lights->AddTestFire(At + S->Side * 150.f, USelvaLightSubsystem::CampfireRefugeRadius);
				}
			});
			R->At(T + 9.5f, [R, S, W]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsFrozen() && !AI->IsTorchTouching(), TEXT("Veilleur : la lueur d'un feu de camp ne le fige pas"));
				if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
				{
					Lights->ClearTestFires();
				}
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Veilleur tué"));
			});
			T += 10.f;
		}

		// --- Les autres, en version simple ---------------------------------------------------
		if (Want(TEXT("autres")))
		{
			R->At(T, [R, S, W, G, HostAt, RemoveCeiling]()
			{
				KillAllEnemies(W);
				RemoveCeiling();
				HostAt(G(S->Home));
				StandUp(R->Host());
				ASelvaEnemyAIController::bFrozen = true; // règles des coups : immobiles
				S->E1 = SpawnOne(W, S->Home, TEXT("blinde"), 400.f, 500.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 400.f), S->Home); // face à l'hôte
			});
			R->At(T + 0.3f, [R, S, G]()
			{
				ASelvaEnemyCharacter* E = S->E1.Get();
				const float Front = E ? E->TakeDamage(100.f, FDamageEvent(), R->PC.Get(), R->Host()) : -1.f;
				Place(E, G(E ? E->GetActorLocation() : S->Home), E ? E->GetActorLocation() + S->Fwd * 100.f : S->Home); // dos tourné
				R->Check(E && Front >= 0.f && Front <= 20.f, FString::Printf(TEXT("Blindé : de face, la carapace encaisse (%.0f sur 100)"), Front));
			});
			R->At(T + 0.6f, [R, S]()
			{
				ASelvaEnemyCharacter* E = S->E1.Get();
				const float Back = E ? E->TakeDamage(60.f, FDamageEvent(), R->PC.Get(), R->Host()) : -1.f;
				R->Check(Back >= 120.f, FString::Printf(TEXT("Blindé : de dos, le réservoir (%.0f sur 60)"), Back));
				Kill(E);
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Blindé tué"));
				ASelvaEnemyAIController::bFrozen = false;
			});
			// Souffleur
			R->At(T + 1.f, [R, S, W, G]()
			{
				S->E1 = SpawnOne(W, S->Home, TEXT("souffleur"), 1500.f, 1600.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 1500.f), S->Home);
				SelvaAI::ReportNoise(R->Host(), R->Host()->GetActorLocation(), 1.f, TAG_SelvaNoise_Footstep, 3000.f);
				SelvaAI::ReportNoise(R->Host(), R->Host()->GetActorLocation(), 1.f, TAG_SelvaNoise_Impact, 3000.f);
			});
			R->At(T + 2.5f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->HasTarget(), TEXT("Souffleur : pas et tir à 15 m, il n'entend rien"));
				SelvaAI::ReportNoise(R->Host(), R->Host()->GetActorLocation(), 1.f, TAG_SelvaNoise_Voice, 3000.f);
			});
			R->At(T + 4.f, [R, S]()
			{
				ASelvaEnemyCharacter* E = S->E1.Get();
				ASelvaEnemyAIController* AI = AIOf(E);
				R->Check(AI && AI->HasTarget(), TEXT("Souffleur : une voix, il vient"));
				if (E)
				{
					FPointDamageEvent Neck(10.f, FHitResult(), FVector::ForwardVector, nullptr);
					Neck.HitInfo.BoneName = TEXT("neck_01");
					E->TakeDamage(10.f, Neck, R->PC.Get(), R->Host());
				}
				R->Check(AI && AI->IsSilenced(), TEXT("Souffleur : touché à la nuque, il se tait et fuit"));
				Kill(E);
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Souffleur tué"));
			});
			// Gorgé
			R->At(T + 4.5f, [R, S, W, G]()
			{
				USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W);
				S->Fire = G(S->Home + S->Side * 800.f);
				Lights->ClearTestFires();
				Lights->AddTestFire(S->Fire, 400.f, 0.f);
				S->E1 = SpawnOne(W, S->Home, TEXT("gorge"), 1000.f, 1100.f);
				Place(S->E1.Get(), G(S->Fire + S->Side * 350.f), S->Fire);
			});
			R->At(T + 8.5f, [R, S, W, G]()
			{
				USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W);
				FVector Fire;
				float Radius = 0.f;
				R->Check(!Lights->FindFireRefuge(S->Fire, 0.f, Fire, Radius), TEXT("Gorgé : crache sur le feu et l'éteint"));
				if (S->E1.IsValid())
				{
					S->Fire = G(S->E1->GetActorLocation() + S->Side * 300.f);
					Lights->AddTestFire(S->Fire, 300.f, 0.f);
				}
				Kill(S->E1.Get());
				R->Check(!Lights->FindFireRefuge(S->Fire, 0.f, Fire, Radius), TEXT("Gorgé tué : sa sève éteint le feu voisin"));
				Lights->ClearTestFires();
			});
			// Fouisseur
			R->At(T + 9.f, [R, S, W, G, HostAt]()
			{
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("fouisseur"), 500.f, 600.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 500.f), S->Home);
			});
			R->At(T + 9.5f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsBuried() && S->E1->IsHidden(), TEXT("Fouisseur : enterré, invisible"));
				R->Host()->LaunchCharacter(S->Fwd * 700.f + FVector(0.f, 0.f, 120.f), true, true); // l'hôte court vers lui
			});
			R->At(T + 10.f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && !AI->IsBuried() && !S->E1->IsHidden(), TEXT("Fouisseur : surgit sous le joueur qui court"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Fouisseur tué"));
			});
			// Cinquième
			R->At(T + 10.5f, [R, S, W, G, HostAt]()
			{
				HostAt(G(S->Home));
				StandUp(R->Host());
				S->E1 = SpawnOne(W, S->Home, TEXT("cinquieme"), 800.f, 900.f);
				Place(S->E1.Get(), G(S->Home + S->Fwd * 800.f), S->Home);
			});
			for (float Poll = 0.f; Poll < 0.5f; Poll += 0.05f)
			{
				R->At(T + 11.f + Poll, [R, S, W]()
				{
					if (USelvaWatchSubsystem* Watch = USelvaWatchSubsystem::Get(W))
					{
						if (S->E1.IsValid())
						{
							Watch->ReportSeen(R->Host(), S->E1.Get()); // on se retourne vers lui
						}
					}
				});
			}
			R->At(T + 11.5f, [R, S]()
			{
				ASelvaEnemyAIController* AI = AIOf(S->E1.Get());
				R->Check(AI && AI->IsFrozen(), TEXT("Cinquième : regardé, il se fige"));
				Kill(S->E1.Get());
				R->Check(!S->E1.IsValid() || S->E1->IsDead(), TEXT("Cinquième tué"));
			});
			// Porteuse et cocons, Échassier
			R->At(T + 12.f, [R, S, W, G]()
			{
				ASelvaCocoon::HatchTime = 1.5f;
				S->Greffes = CountEnemies(W, TEXT("greffe"));
				ASelvaCocoon::Spawn(W, G(S->Home + S->Fwd * 600.f));
				ASelvaCocoon* Burnt = ASelvaCocoon::Spawn(W, G(S->Home - S->Fwd * 600.f));
				if (Burnt)
				{
					Burnt->TakeDamage(20.f, FDamageEvent(USelvaFireDamageType::StaticClass()), R->PC.Get(), R->Host());
				}
				R->Check(!Burnt || Burnt->IsActorBeingDestroyed(), TEXT("Porteuse : un cocon brûlé n'éclot pas"));
				S->E1 = SpawnOne(W, S->Home, TEXT("porteuse"), 1500.f, 1600.f);
				S->E2 = SpawnOne(W, S->Home, TEXT("echassier"), 1800.f, 1900.f);
			});
			R->At(T + 14.5f, [R, S, W]()
			{
				R->Check(CountEnemies(W, TEXT("greffe")) > S->Greffes, TEXT("Porteuse : un cocon laissé éclot en Greffé"));
				Kill(S->E1.Get());
				Kill(S->E2.Get());
				R->Check(S->E1.IsValid() == false || S->E1->IsDead(), TEXT("Porteuse tuée"));
				R->Check(S->E2.IsValid() == false || S->E2->IsDead(), TEXT("Échassier tué"));
			});
			T += 15.f;
		}

		R->OnEnd = [R, S, W]()
		{
			ASelvaEnemyAIController::bFrozen = false;
			ASelvaCocoon::HatchTime = 15.f;
			KillAllEnemies(W);
			for (const TWeakObjectPtr<AActor>& Prop : S->Props)
			{
				if (Prop.IsValid())
				{
					Prop->Destroy();
				}
			}
			for (TActorIterator<ASelvaHangedShape> It(W); It; ++It) { It->Destroy(); }
			for (TActorIterator<ASelvaRootWall> It(W); It; ++It) { It->Destroy(); }
			for (TActorIterator<ASelvaCocoon> It(W); It; ++It) { It->Destroy(); }
			if (ASelvaCharacter* H = R->Host())
			{
				H->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			}
			if (USelvaLightSubsystem* Lights = USelvaLightSubsystem::Get(W))
			{
				Lights->ClearTestFires();
			}
			if (ASelvaCharacter* H = R->Host())
			{
				StandUp(H);
			}
		};
		R->Start();
	}
}
