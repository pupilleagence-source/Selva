// Selva - tests sans écran de la cache de la cascade (voir l'en-tête).

#include "SelvaCacheTests.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaLog.h"
#include "SelvaShapes.h"
#include "SelvaAITypes.h"
#include "SelvaAieule.h"
#include "SelvaCacheActors.h"
#include "SelvaCharacter.h"
#include "SelvaClimbComponent.h"
#include "SelvaCombatComponent.h"
#include "SelvaFireDamageType.h"
#include "SelvaHealthComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaItemPickup.h"
#include "SelvaPlayerState.h"
#include "SelvaSporeCloud.h"
#include "SelvaSurvivalComponent.h"

namespace
{
	/** Suite à étapes : chaque étape agit (Enter) puis attend sa condition (Done) avant un délai. */
	struct FCacheRunner : TSharedFromThis<FCacheRunner>
	{
		struct FStep
		{
			FString Name;
			TFunction<void()> Enter;
			TFunction<bool()> Done;
			float Timeout = 3.f;
		};

		FString Suite;
		TWeakObjectPtr<ASelvaCharacter> Character;
		TArray<FStep> Steps;
		TArray<TWeakObjectPtr<AActor>> Spawned;
		FVector HomeLocation = FVector::ZeroVector;
		int32 Index = -1;
		float Elapsed = 0.f;
		int32 Passed = 0;
		int32 Failed = 0;
		FTimerHandle Handle;

		void Check(bool bOk, const FString& What)
		{
			if (bOk)
			{
				++Passed;
				UE_LOG(LogSelva, Log, TEXT("[Test] %s OK : %s"), *Suite, *What);
			}
			else
			{
				++Failed;
				UE_LOG(LogSelva, Error, TEXT("[Test] %s ÉCHEC : %s"), *Suite, *What);
			}
		}

		void Add(const FString& Name, TFunction<void()> Enter, TFunction<bool()> Done = nullptr, float Timeout = 3.f)
		{
			Steps.Add({ Name, MoveTemp(Enter), MoveTemp(Done), Timeout });
		}

		/** Une action sans condition. */
		void Do(const FString& Name, TFunction<void()> Enter)
		{
			Steps.Add({ Name, MoveTemp(Enter), nullptr, 0.f });
		}

		/** Une pause (rien ne doit se passer, ou laisser le jeu tourner). */
		void Wait(const FString& Name, float Seconds)
		{
			Steps.Add({ Name, nullptr, nullptr, Seconds });
		}

		/** Une vérification immédiate, sans attente. */
		void Now(const FString& Name, TFunction<bool()> Test)
		{
			Steps.Add({ Name, nullptr, MoveTemp(Test), 0.f });
		}

		void Start()
		{
			ASelvaCharacter* C = Character.Get();
			if (!C)
			{
				return;
			}
			HomeLocation = C->GetActorLocation();
			UE_LOG(LogSelva, Log, TEXT("[Test] %s : %d étapes"), *Suite, Steps.Num());
			TWeakPtr<FCacheRunner> Weak = AsShared();
			C->GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]()
			{
				if (TSharedPtr<FCacheRunner> Self = Weak.Pin())
				{
					Self->Poll(0.1f);
				}
			}), 0.1f, true);
			Next();
		}

		void Next()
		{
			for (;;)
			{
				++Index;
				Elapsed = 0.f;
				if (!Steps.IsValidIndex(Index))
				{
					Finish();
					return;
				}
				FStep& Step = Steps[Index];
				if (Step.Enter)
				{
					Step.Enter();
				}
				if (!Step.Done)
				{
					if (Step.Timeout > 0.f)
					{
						return; // pause
					}
					continue; // simple action
				}
				if (Step.Timeout <= 0.f)
				{
					Check(Step.Done(), Step.Name);
					continue;
				}
				return; // attend sa condition
			}
		}

		void Poll(float Dt)
		{
			if (!Steps.IsValidIndex(Index) || !Character.IsValid())
			{
				Finish();
				return;
			}
			Elapsed += Dt;
			FStep& Step = Steps[Index];
			if (!Step.Done)
			{
				if (Elapsed >= Step.Timeout)
				{
					Next();
				}
				return;
			}
			if (Step.Done())
			{
				Check(true, FString::Printf(TEXT("%s (%.1f s)"), *Step.Name, Elapsed));
				Next();
			}
			else if (Elapsed >= Step.Timeout)
			{
				Check(false, FString::Printf(TEXT("%s (rien après %.0f s)"), *Step.Name, Step.Timeout));
				Next();
			}
		}

		void Finish()
		{
			if (ASelvaCharacter* C = Character.Get())
			{
				C->GetWorld()->GetTimerManager().ClearTimer(Handle);
				if (USelvaClimbComponent* Climb = USelvaClimbComponent::Get(C))
				{
					Climb->bUseDebugInput = false;
					Climb->StopClimb(false);
				}
				C->SetActorLocation(HomeLocation, false, nullptr, ETeleportType::TeleportPhysics);
			}
			for (const TWeakObjectPtr<AActor>& Actor : Spawned)
			{
				if (Actor.IsValid())
				{
					Actor->Destroy();
				}
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] %s terminé : %d OK, %d échec(s)"), *Suite, Passed, Failed);
			Index = Steps.Num() + 1;
			Current.Reset();
		}

		static TSharedPtr<FCacheRunner> Current;
	};

	TSharedPtr<FCacheRunner> FCacheRunner::Current;

	/** Bloc plein ordinaire (sol de la plate-forme, pas grimpable). */
	AStaticMeshActor* SpawnBlock(FCacheRunner& R, UWorld* World, const FVector& Center, const FVector& Size)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Block = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(Center), Params);
		Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Block->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, SelvaShapes::CubePath));
		Block->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
		Block->SetActorScale3D(Size / 100.f);
		R.Spawned.Add(Block);
		return Block;
	}

	template <typename T>
	T* SpawnAt(FCacheRunner& R, UWorld* World, const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		T* Actor = World->SpawnActor<T>(T::StaticClass(), FTransform(Rotation, Location), Params);
		R.Spawned.Add(Actor);
		return Actor;
	}

	void Face(ASelvaCharacter* C, float Yaw)
	{
		if (AController* Controller = C->GetController())
		{
			Controller->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		}
		C->SetActorRotation(FRotator(0.f, Yaw, 0.f));
	}

	void Teleport(ASelvaCharacter* C, const FVector& Location, float Yaw)
	{
		C->GetCharacterMovement()->StopMovementImmediately();
		C->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		C->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		Face(C, Yaw);
	}

	void SetStamina(ASelvaCharacter* C, float Value)
	{
		USelvaSurvivalComponent* S = C->GetSurvival();
		S->RestoreFromSave(S->GetHealth(), S->GetHunger(), S->GetThirst(), Value, S->GetRest());
	}

	template <typename T>
	void SaveRoundTrip(T* Actor, TFunction<void()> Between)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		Actor->SerializeForSave(Writer);
		Between();
		FMemoryReader Reader(Bytes);
		Actor->SerializeForSave(Reader);
	}

	// -----------------------------------------------------------------------------------------
	// Escalade
	// -----------------------------------------------------------------------------------------

	void BuildClimbSuite(FCacheRunner& R, ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		USelvaClimbComponent* Climb = USelvaClimbComponent::Get(C);
		USelvaCombatComponent* Combat = C->GetCombat();
		USelvaInventoryComponent* Inventory = C->GetInventory();
		USelvaSurvivalComponent* Survival = C->GetSurvival();
		const FVector Base = C->GetActorLocation() + FVector(0.f, 0.f, 6000.f);
		const float WallHeight = 1200.f;
		const float FaceX = 300.f; // face de la paroi : x = Base.X + FaceX, tournée vers -X
		struct FState { float Z0 = 0.f; float Stamina = 0.f; FString Result; double SlipStart = 0.0; ASelvaRopeAnchor* Anchor = nullptr; };
		TSharedRef<FState> S = MakeShared<FState>();

		R.Add(TEXT("plate-forme et paroi de roche à piolet"), [&R, World, C, Base, FaceX, WallHeight, Inventory, Combat, Survival]()
		{
			SpawnBlock(R, World, Base - FVector(0.f, 0.f, 50.f), FVector(4000.f, 4000.f, 100.f));
			ASelvaClimbWall* Wall = SpawnAt<ASelvaClimbWall>(R, World, Base + FVector(FaceX + 100.f, 0.f, WallHeight * 0.5f));
			Wall->SetSize(FVector(200.f, 800.f, WallHeight));
			{
				FVector O, E; Wall->GetActorBounds(false, O, E);
				UE_LOG(LogSelva, Log, TEXT("[Test] climbtest : paroi %s, centre %s, demi-taille %s, collision %d"), *GetNameSafe(Wall), *O.ToString(), *E.ToString(), Wall->GetActorEnableCollision() ? 1 : 0);
			}
			Combat->ServerEquip(NAME_None);
			Inventory->RemoveItem(SelvaItems::Ids::IceAxe, Inventory->CountOf(SelvaItems::Ids::IceAxe));
			Survival->RestoreStamina(1000.f);
			Teleport(C, Base + FVector(FaceX - 34.f - 50.f, 0.f, 100.f), 0.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 4.f);

		R.Now(TEXT("sans piolet : « Trop lisse »"), [Climb, S]()
		{
			S->Result = Climb->TryStartClimb();
			UE_LOG(LogSelva, Log, TEXT("[Test] climbtest : sans piolet « %s »"), *S->Result);
			return !Climb->IsClimbing() && S->Result.Contains(TEXT("Trop lisse"));
		});
		R.Now(TEXT("piolet dans le sac mais pas en main : « Q »"), [Climb, Inventory, S]()
		{
			Inventory->AddItem(SelvaItems::Ids::IceAxe, 1);
			S->Result = Climb->TryStartClimb();
			return !Climb->IsClimbing() && S->Result.Contains(TEXT("(Q)"));
		});
		R.Now(TEXT("piolet en main (arme de mêlée faible)"), [Combat]()
		{
			Combat->ServerEquip(SelvaItems::Ids::IceAxe);
			const USelvaItemDefinition* Def = SelvaItems::Find(SelvaItems::Ids::IceAxe);
			return Combat->GetEquippedId() == SelvaItems::Ids::IceAxe && Def && Def->WeaponKind == ESelvaWeaponKind::Melee && Def->MeleeDamage <= 15.f;
		});
		R.Now(TEXT("E face à la roche : accroché (mode Custom)"), [Climb, C, S, Survival]()
		{
			S->Result = Climb->TryStartClimb();
			S->Z0 = C->GetActorLocation().Z;
			S->Stamina = Survival->GetStamina();
			return S->Result.IsEmpty() && Climb->IsClimbing() && Climb->GetSurface() == ESelvaClimbSurface::Rock
				&& C->GetCharacterMovement()->MovementMode == MOVE_Custom;
		});
		R.Add(TEXT("monte de 3 m"), [Climb]()
		{
			Climb->bUseDebugInput = true;
			Climb->DebugInput = FVector2D(0.f, 1.f);
		}, [C, S]() { return C->GetActorLocation().Z > S->Z0 + 300.f; }, 6.f);
		R.Now(TEXT("l'endurance baisse en montant (~6/s)"), [Survival, S]()
		{
			const float Spent = S->Stamina - Survival->GetStamina();
			UE_LOG(LogSelva, Log, TEXT("[Test] climbtest : endurance dépensée %.1f"), Spent);
			return Spent >= 10.f && Spent <= 30.f;
		});
		R.Now(TEXT("collé à la paroi"), [C, Base, FaceX]()
		{
			const float Gap = (Base.X + FaceX) - C->GetActorLocation().X;
			return Gap > 30.f && Gap < 60.f;
		});
		R.Add(TEXT("rétablissement automatique en haut"), nullptr, [Climb, C, Base, WallHeight]()
		{
			return !Climb->IsClimbing() && C->GetActorLocation().Z > Base.Z + WallHeight + 50.f;
		}, 15.f);
		R.Add(TEXT("pose sur le dessus"), [Climb]() { Climb->DebugInput = FVector2D::ZeroVector; },
			[C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 3.f);
		R.Wait(TEXT("pause après le rétablissement"), 0.4f);
		R.Now(TEXT("au bord, E face au vide : accroché pour descendre"), [Climb, C, Base, FaceX, S]()
		{
			// Recule jusqu'au bord, dos à la paroi... puis se tourne vers le vide.
			C->SetActorLocation(FVector(Base.X + FaceX + 40.f, C->GetActorLocation().Y, C->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			Face(C, 180.f);
			S->Result = Climb->TryDescend();
			return S->Result.IsEmpty() && Climb->IsClimbing();
		});
		R.Add(TEXT("descend jusqu'au sol : pied à terre"), [Climb]() { Climb->DebugInput = FVector2D(0.f, -1.f); },
			[Climb, C, Base]() { return !Climb->IsClimbing() && C->GetActorLocation().Z < Base.Z + 200.f; }, 15.f);
		R.Now(TEXT("raison : pied à terre"), [Climb]() { return Climb->LastStopReason.Contains(TEXT("pied")); });
		R.Add(TEXT("se replacer face à la paroi"), [Climb, C, Base, FaceX]()
		{
			Climb->DebugInput = FVector2D::ZeroVector;
			Teleport(C, Base + FVector(FaceX - 34.f - 50.f, 0.f, 100.f), 0.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 3.f);
		R.Wait(TEXT("pause avant de se raccrocher"), 0.4f);
		R.Add(TEXT("endurance à zéro : il glisse"), [Climb, C, S]()
		{
			S->Result = Climb->TryStartClimb();
			SetStamina(C, 0.f);
			S->SlipStart = C->GetWorld()->GetTimeSeconds();
		}, [Climb]() { return Climb->IsSlipping(); }, 2.f);
		R.Add(TEXT("puis tombe après l'alerte (3 s)"), nullptr, [Climb]() { return !Climb->IsClimbing(); }, 5.f);
		R.Now(TEXT("chute après au moins 2,5 s, raison « épuisé »"), [Climb, C, S]()
		{
			const double Took = C->GetWorld()->GetTimeSeconds() - S->SlipStart;
			UE_LOG(LogSelva, Log, TEXT("[Test] climbtest : chute après %.1f s"), Took);
			return Took >= 2.5 && Climb->LastStopReason.Contains(TEXT("épuisé"));
		});
		R.Add(TEXT("Espace : lâche la paroi"), [Climb, C, Survival, Base, FaceX]()
		{
			Survival->RestoreStamina(1000.f);
			Teleport(C, Base + FVector(FaceX - 34.f - 50.f, 0.f, 100.f), 0.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 3.f);
		R.Wait(TEXT("pause après la chute"), 0.4f);
		R.Now(TEXT("saut contre la paroi : accroché ; Espace : lâché"), [Climb]()
		{
			const bool bStarted = Climb->HandleJump() && Climb->IsClimbing();
			const bool bDropped = Climb->HandleJump() && !Climb->IsClimbing();
			return bStarted && bDropped;
		});
		R.Now(TEXT("ancrage : refus sans piolet, déroulé avec"), [&R, World, Base, FaceX, WallHeight, Inventory, C, S]()
		{
			S->Anchor = SpawnAt<ASelvaRopeAnchor>(R, World, Base + FVector(FaceX - 2.f, 200.f, WallHeight + 20.f), FRotator(0.f, 180.f, 0.f));
			(S->Anchor)->LadderLength = WallHeight + 10.f;
			(S->Anchor)->RebuildLadder();
			const int32 Axes = Inventory->CountOf(SelvaItems::Ids::IceAxe);
			Inventory->RemoveItem(SelvaItems::Ids::IceAxe, Axes);
			const bool bRefused = !(S->Anchor)->CanDeploy(C).IsEmpty();
			Inventory->AddItem(SelvaItems::Ids::IceAxe, 1);
			const bool bAllowed = (S->Anchor)->CanDeploy(C).IsEmpty();
			(S->Anchor)->SetDeployed(true);
			return bRefused && bAllowed && (S->Anchor)->IsDeployed();
		});
		R.Add(TEXT("devant l'échelle, sans piolet"), [C, Combat, Inventory, Base, FaceX]()
		{
			Combat->ServerEquip(NAME_None);
			Inventory->RemoveItem(SelvaItems::Ids::IceAxe, Inventory->CountOf(SelvaItems::Ids::IceAxe));
			Teleport(C, Base + FVector(FaceX - 18.f - 34.f - 40.f, 200.f, 100.f), 0.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 3.f);
		R.Wait(TEXT("pause avant de se raccrocher"), 0.4f);
		R.Now(TEXT("E face à l'échelle : accroché sans piolet"), [Climb, Survival, S, C]()
		{
			S->Result = Climb->TryStartClimb();
			S->Stamina = Survival->GetStamina();
			S->Z0 = C->GetActorLocation().Z;
			UE_LOG(LogSelva, Log, TEXT("[Test] climbtest : échelle « %s »"), *S->Result);
			return S->Result.IsEmpty() && Climb->IsClimbing() && Climb->GetSurface() == ESelvaClimbSurface::Ladder;
		});
		R.Add(TEXT("monte l'échelle jusqu'en haut"), [Climb]() { Climb->DebugInput = FVector2D(0.f, 1.f); },
			[Climb, C, Base, WallHeight]() { return !Climb->IsClimbing() && C->GetActorLocation().Z > Base.Z + WallHeight + 50.f; }, 15.f);
		R.Now(TEXT("l'échelle ne coûte pas d'endurance"), [Survival, S]() { return Survival->GetStamina() >= S->Stamina - 0.5f; });
		R.Now(TEXT("sauvegarde : l'échelle reste déroulée"), [S]()
		{
			SaveRoundTrip(S->Anchor, [S]() { (S->Anchor)->SetDeployed(false); });
			return (S->Anchor)->IsDeployed();
		});
		R.Do(TEXT("fin"), [Climb]() { Climb->DebugInput = FVector2D::ZeroVector; Climb->bUseDebugInput = false; });
	}

	// -----------------------------------------------------------------------------------------
	// L'Aïeule
	// -----------------------------------------------------------------------------------------

	void BuildAieuleSuite(FCacheRunner& R, ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		const FVector Base = C->GetActorLocation() + FVector(0.f, 0.f, 9000.f);
		struct FState { ASelvaAieuleArena* Arena = nullptr; float Health = 0.f; int32 Clouds = 0; };
		TSharedRef<FState> S = MakeShared<FState>();
		auto Boss = [S]() { return S->Arena ? S->Arena->GetBoss() : nullptr; };
		auto PhaseIs = [Boss](ESelvaAieulePhase P) { ASelvaAieule* B = Boss(); return B && !B->IsDead() && B->GetPhase() == P; };
		auto Hit = [C](AActor* Target, float Amount, TSubclassOf<UDamageType> Type, AActor* Causer)
		{
			return UGameplayStatics::ApplyDamage(Target, Amount, Causer == C ? C->GetController() : nullptr, Causer, Type);
		};

		R.Add(TEXT("puits de test, joueur dehors"), [&R, World, Base, C, S]()
		{
			SpawnBlock(R, World, Base - FVector(0.f, 0.f, 50.f), FVector(5000.f, 5000.f, 100.f));
			S->Arena = SpawnAt<ASelvaAieuleArena>(R, World, Base);
			S->Arena->StunSeconds = 2.f;
			S->Arena->AddsInterval = 1000.f;
			S->Arena->SporeInterval = 1000.f;
			Teleport(C, Base + FVector(2000.f, 0.f, 100.f), 180.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 4.f);
		R.Now(TEXT("trois amarres, pas d'Aïeule tant qu'on n'entre pas"), [S]()
		{
			return S->Arena->GetMooringsLeft() == 3 && !S->Arena->GetBoss();
		});
		R.Add(TEXT("un joueur entre : elle apparaît accrochée"), [C, Base]() { Teleport(C, Base + FVector(600.f, 0.f, 100.f), 180.f); },
			[PhaseIs]() { return PhaseIs(ESelvaAieulePhase::Clinging); }, 3.f);
		R.Now(TEXT("vie selon le nombre de joueurs"), [S, Boss]()
		{
			const float Expected = S->Arena->BaseHealth * (1.f + S->Arena->HealthPerExtraPlayer * (S->Arena->GetPlayerCount() - 1));
			return FMath::IsNearlyEqual(Boss()->GetHealth()->GetMaxHealth(), Expected, 1.f);
		});
		R.Add(TEXT("hors de portée, en haut du puits"), nullptr, [Boss, Base]() { return Boss() && Boss()->GetActorLocation().Z > Base.Z + 1000.f; }, 4.f);
		R.Now(TEXT("une balle de loin n'entaille pas l'amarre"), [S, Hit]()
		{
			ASelvaAieuleMooring* M = S->Arena->GetMooring(0);
			const float Before = M->GetHealth();
			Hit(M, 30.f, UDamageType::StaticClass(), nullptr);
			return !M->IsCut() && M->GetHealth() == Before;
		});
		R.Add(TEXT("coupée de près : elle tombe, puis sonnée"), [S, C, Hit]()
		{
			ASelvaAieuleMooring* M = S->Arena->GetMooring(0);
			const FVector Near = M->GetClosestPoint(C->GetActorLocation());
			C->SetActorLocation(FVector(Near.X - 150.f, Near.Y, S->Arena->GetActorLocation().Z + 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			Hit(M, 40.f, UDamageType::StaticClass(), C);
			Hit(M, 40.f, UDamageType::StaticClass(), C);
		}, [PhaseIs]() { return PhaseIs(ESelvaAieulePhase::Stunned); }, 8.f);
		R.Now(TEXT("amarre coupée, deux restantes"), [S]() { return S->Arena->GetMooring(0)->IsCut() && S->Arena->GetMooringsLeft() == 2; });
		R.Now(TEXT("sonnée : figée chez tous, la mêlée porte"), [Boss, C, Hit, S]()
		{
			ASelvaAieule* B = Boss();
			S->Health = B->GetHealth()->GetHealth();
			Hit(B, 50.f, UDamageType::StaticClass(), C);
			return B->GetStateTag() == TAG_SelvaAI_State_Frozen && B->GetHealth()->GetHealth() < S->Health;
		});
		R.Add(TEXT("se relève et remonte sur les murs"), nullptr, [PhaseIs]() { return PhaseIs(ESelvaAieulePhase::Clinging); }, 12.f);
		R.Now(TEXT("renforts : 1 petite Entrelacs pour 1 joueur, pas plus"), [S]()
		{
			const int32 First = S->Arena->SpawnAdds();
			const int32 Second = S->Arena->SpawnAdds();
			UE_LOG(LogSelva, Log, TEXT("[Test] aieuletest : renforts %d puis %d"), First, Second);
			return First == S->Arena->AddsByPlayers[0] && Second == 0;
		});
		R.Add(TEXT("nuage de spores sur un joueur"), [S, World]()
		{
			S->Clouds = 0;
			for (TActorIterator<ASelvaSporeCloud> It(World); It; ++It) { ++S->Clouds; }
			S->Arena->SporeInterval = 0.5f;
		}, [S, World]()
		{
			int32 Clouds = 0;
			for (TActorIterator<ASelvaSporeCloud> It(World); It; ++It) { ++Clouds; }
			return Clouds > S->Clouds;
		}, 3.f);
		R.Add(TEXT("amarre brûlée : chute et sonnée"), [S, Hit]()
		{
			S->Arena->SporeInterval = 1000.f;
			Hit(S->Arena->GetMooring(1), 100.f, USelvaFireDamageType::StaticClass(), nullptr);
		}, [PhaseIs]() { return PhaseIs(ESelvaAieulePhase::Stunned); }, 8.f);
		R.Add(TEXT("dernière amarre : au sol avec un cerveau d'Entrelacs"), [S, Hit]()
		{
			Hit(S->Arena->GetMooring(2), 100.f, USelvaFireDamageType::StaticClass(), nullptr);
		}, [PhaseIs, Boss]() { return PhaseIs(ESelvaAieulePhase::Ground) && Boss()->GetController() != nullptr; }, 8.f);
		R.Add(TEXT("ne sort jamais du puits"), [Boss, Base]()
		{
			Boss()->SetActorLocation(Base + FVector(1700.f, 0.f, 200.f), false, nullptr, ETeleportType::TeleportPhysics);
		}, [Boss, S]() { return S->Arena->IsInside(Boss()->GetActorLocation()); }, 2.f);
		R.Add(TEXT("vaincue"), [Boss, Hit, C]() { Hit(Boss(), 100000.f, UDamageType::StaticClass(), C); },
			[S]() { return S->Arena->IsDefeated(); }, 3.f);
		R.Now(TEXT("sauvegarde : vaincue, amarres coupées"), [S]()
		{
			SaveRoundTrip(S->Arena, [S]() { S->Arena->ResetForTest(); });
			return S->Arena->IsDefeated() && S->Arena->GetMooringsLeft() == 0;
		});
		R.Wait(TEXT("elle ne réapparaît pas"), 1.5f);
		R.Now(TEXT("aucune Aïeule après la victoire"), [S]() { return !S->Arena->GetBoss() || S->Arena->GetBoss()->IsDead(); });
	}

	// -----------------------------------------------------------------------------------------
	// Cocons, Réserve, silencieux, hamac
	// -----------------------------------------------------------------------------------------

	void BuildCacheSuite(FCacheRunner& R, ASelvaCharacter* C)
	{
		UWorld* World = C->GetWorld();
		const FVector Base = C->GetActorLocation() + FVector(0.f, 0.f, 7000.f);
		struct FState { ASelvaCocoonWall* Wall = nullptr; ASelvaCacheReserve* Reserve = nullptr; ASelvaCacheHammock* Hammock = nullptr; };
		TSharedRef<FState> S = MakeShared<FState>();

		R.Now(TEXT("objets : trousse de soins, silencieux, piolet en arme"), []()
		{
			using namespace SelvaItems;
			const USelvaItemDefinition* Kit = Find(Ids::MedKit);
			const USelvaItemDefinition* Silencer = Find(Ids::Silencer);
			const USelvaItemDefinition* Axe = Find(Ids::IceAxe);
			return Kit && Kit->HealValue > 40.f && Silencer && Silencer->bUnique && Axe && Axe->WeaponKind == ESelvaWeaponKind::Melee;
		});
		R.Add(TEXT("plate-forme, joueur loin de la Réserve"), [&R, World, Base, C, S]()
		{
			SpawnBlock(R, World, Base - FVector(0.f, 0.f, 50.f), FVector(6000.f, 6000.f, 100.f));
			S->Wall = SpawnAt<ASelvaCocoonWall>(R, World, Base + FVector(0.f, -1500.f, 140.f));
			S->Reserve = SpawnAt<ASelvaCacheReserve>(R, World, Base + FVector(0.f, 0.f, 0.f));
			S->Hammock = SpawnAt<ASelvaCacheHammock>(R, World, Base + FVector(-500.f, 0.f, 60.f));
			Teleport(C, Base + FVector(2500.f, 2500.f, 100.f), 0.f);
		}, [C]() { return C->GetCharacterMovement()->IsMovingOnGround(); }, 4.f);
		R.Wait(TEXT("loin : la Réserve n'est pas garnie"), 3.f);
		R.Now(TEXT("Réserve vide tant que personne n'approche"), [S]() { return !S->Reserve->IsStocked(); });
		R.Add(TEXT("un joueur approche : réserve garnie"), [C, Base]() { Teleport(C, Base + FVector(600.f, 0.f, 100.f), 180.f); },
			[S]() { return S->Reserve->IsStocked(); }, 4.f);
		R.Now(TEXT("tout le butin est posé (munitions, soins, silencieux)"), [S, World]()
		{
			TSet<FName> Found;
			for (TActorIterator<ASelvaItemPickup> It(World); It; ++It)
			{
				if (FVector::Dist(It->GetActorLocation(), S->Reserve->GetActorLocation()) < 500.f)
				{
					Found.Add(It->GetItemId());
				}
			}
			int32 Missing = 0;
			for (const FSelvaCacheLoot& L : S->Reserve->Loot)
			{
				Missing += Found.Contains(L.ItemId) ? 0 : 1;
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] cachetest : %d sortes d'objets posées, %d manquante(s)"), Found.Num(), Missing);
			return Missing == 0 && Found.Contains(SelvaItems::Ids::Silencer) && Found.Contains(SelvaItems::Ids::Ammo);
		});
		R.Now(TEXT("garnie une seule fois"), [S]() { return S->Reserve->Stock() == 0; });
		R.Now(TEXT("sauvegarde de la Réserve"), [S]()
		{
			SaveRoundTrip(S->Reserve, []() {});
			return S->Reserve->IsStocked();
		});
		R.Now(TEXT("cocons : rien de loin, taillés de près"), [S, C]()
		{
			const float Before = S->Wall->GetHealth();
			UGameplayStatics::ApplyDamage(S->Wall, 30.f, nullptr, nullptr, UDamageType::StaticClass());
			const bool bFar = !S->Wall->IsCleared() && S->Wall->GetHealth() == Before;
			C->SetActorLocation(S->Wall->GetActorLocation() + FVector(-150.f, 0.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			UGameplayStatics::ApplyDamage(S->Wall, 50.f, C->GetController(), C, UDamageType::StaticClass());
			const bool bHalf = !S->Wall->IsCleared();
			UGameplayStatics::ApplyDamage(S->Wall, 50.f, C->GetController(), C, UDamageType::StaticClass());
			return bFar && bHalf && S->Wall->IsCleared();
		});
		R.Now(TEXT("cocons : le feu les brûle, sauvegarde"), [S]()
		{
			S->Wall->SetCleared(false);
			UGameplayStatics::ApplyDamage(S->Wall, 5.f, nullptr, nullptr, USelvaFireDamageType::StaticClass());
			const bool bBurnt = S->Wall->IsCleared();
			SaveRoundTrip(S->Wall, [S]() { S->Wall->SetCleared(false); });
			return bBurnt && S->Wall->IsCleared();
		});
		R.Now(TEXT("silencieux : tir de pistolet entendu à 15 m seulement"), [C]()
		{
			using namespace SelvaItems;
			USelvaInventoryComponent* Inventory = C->GetInventory();
			Inventory->RemoveItem(Ids::Silencer, Inventory->CountOf(Ids::Silencer));
			const bool bLoud = SelvaCache::GetShotNoiseRange(C, Ids::Ammo, 7000.f) == 7000.f;
			Inventory->AddItem(Ids::Silencer, 1);
			const bool bQuiet = SelvaCache::GetShotNoiseRange(C, Ids::Ammo, 7000.f) == SelvaCache::SilencedShotRange;
			const bool bRifle = SelvaCache::GetShotNoiseRange(C, Ids::RifleAmmo, 7000.f) == 7000.f;
			return bLoud && bQuiet && bRifle;
		});
		R.Now(TEXT("hamac : point de réapparition, puis « pas encore »"), [S, C]()
		{
			ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>();
			PS->LastRestServerTime = -1000.f;
			C->SetActorLocation(S->Hammock->GetActorLocation() + FVector(150.f, 0.f, 60.f), false, nullptr, ETeleportType::TeleportPhysics);
			const FString First = S->Hammock->ServerRest(C);
			const bool bPoint = PS->bHasRestPoint && FVector::Dist(PS->RestPoint, S->Hammock->GetActorLocation()) < 200.f;
			const FString Second = S->Hammock->ServerRest(C);
			UE_LOG(LogSelva, Log, TEXT("[Test] cachetest : hamac « %s » puis « %s »"), *First, *Second);
			return First.StartsWith(TEXT("Reposé")) && bPoint && Second.StartsWith(TEXT("Pas encore"));
		});
	}
}

namespace SelvaCacheTests
{
	bool HandleDebugCommand(ASelvaCharacter* C, const TArray<FString>& Parts)
	{
#if UE_BUILD_SHIPPING
		return false;
#else
		if (!C || Parts.IsEmpty())
		{
			return false;
		}
		const FString& Cmd = Parts[0];
		if (Cmd != TEXT("climbtest") && Cmd != TEXT("aieuletest") && Cmd != TEXT("cachetest"))
		{
			return false;
		}
		if (FCacheRunner::Current.IsValid())
		{
			UE_LOG(LogSelva, Warning, TEXT("[Test] %s : une suite de la cache tourne déjà"), *Cmd);
			return true;
		}
		TSharedPtr<FCacheRunner> Runner = MakeShared<FCacheRunner>();
		Runner->Suite = Cmd;
		Runner->Character = C;
		if (Cmd == TEXT("climbtest"))
		{
			BuildClimbSuite(*Runner, C);
		}
		else if (Cmd == TEXT("aieuletest"))
		{
			BuildAieuleSuite(*Runner, C);
		}
		else
		{
			BuildCacheSuite(*Runner, C);
		}
		FCacheRunner::Current = Runner;
		Runner->Start();
		return true;
#endif
	}
}
