// Selva - tests sans écran de la nage (voir l'en-tête).

#include "SelvaSwimTests.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "TimerManager.h"
#include "Selva.h"
#include "SelvaCharacter.h"
#include "SelvaCombatComponent.h"
#include "SelvaCraftingComponent.h"
#include "SelvaInventoryComponent.h"
#include "SelvaItemDefinition.h"
#include "SelvaPlayerLightComponent.h"
#include "SelvaPlayerState.h"
#include "SelvaSurvivalComponent.h"
#include "SelvaSwimComponent.h"
#include "SelvaSwimMovement.h"
#include "SelvaSwimPool.h"
#include "SelvaWater.h"

namespace
{
	/** Suite à étapes : chaque étape agit (Enter) puis attend sa condition (Done). */
	struct FSwimRunner : TSharedFromThis<FSwimRunner>
	{
		struct FStep
		{
			FString Name;
			TFunction<void()> Enter;
			TFunction<bool()> Done;
			float Timeout = 3.f;
		};

		FString Suite = TEXT("nagetest");
		TWeakObjectPtr<ASelvaCharacter> Character;
		TWeakObjectPtr<ASelvaSwimPool> Pool;
		TArray<FStep> Steps;
		FVector HomeLocation = FVector::ZeroVector;
		int32 Index = -1;
		float Elapsed = 0.f;
		int32 Passed = 0;
		int32 Failed = 0;
		FTimerHandle Handle;

		static TSharedPtr<FSwimRunner> Current;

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

		void Add(const FString& Name, TFunction<void()> Enter, TFunction<bool()> Done, float Timeout = 3.f)
		{
			Steps.Add({ Name, MoveTemp(Enter), MoveTemp(Done), Timeout });
		}
		void Do(const FString& Name, TFunction<void()> Enter) { Steps.Add({ Name, MoveTemp(Enter), nullptr, 0.f }); }
		void Wait(const FString& Name, float Seconds) { Steps.Add({ Name, nullptr, nullptr, Seconds }); }
		void Now(const FString& Name, TFunction<bool()> Test) { Steps.Add({ Name, nullptr, MoveTemp(Test), 0.f }); }

		void Start()
		{
			ASelvaCharacter* C = Character.Get();
			if (!C)
			{
				return;
			}
			HomeLocation = C->GetActorLocation();
			UE_LOG(LogSelva, Log, TEXT("[Test] %s : %d étapes"), *Suite, Steps.Num());
			TWeakPtr<FSwimRunner> Weak = AsShared();
			C->GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]()
			{
				if (TSharedPtr<FSwimRunner> Self = Weak.Pin())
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
						return;
					}
					continue;
				}
				if (Step.Timeout <= 0.f)
				{
					Check(Step.Done(), Step.Name);
					continue;
				}
				return;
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
			// Trace d'état toutes les secondes (aide au réglage).
			if (Step.Done && FMath::Fmod(Elapsed + 0.05f, 1.f) < 0.1f)
			{
				const ASelvaCharacter* C = Character.Get();
				const USelvaCharacterMovement* M = Cast<USelvaCharacterMovement>(C->GetCharacterMovement());
				UE_LOG(LogSelva, Verbose, TEXT("[Nage] %.0f s : mode %d, z %.0f, vz %.0f, v %.0f, poitrine %.0f, max %.0f, accel %s"), Elapsed, (int32)C->GetCharacterMovement()->MovementMode,
					C->GetActorLocation().Z, C->GetVelocity().Z, C->GetVelocity().Size(), M ? M->GetFloatDepth() : 0.f, C->GetCharacterMovement()->GetMaxSpeed(), *C->GetCharacterMovement()->GetCurrentAcceleration().ToCompactString());
			}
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
				if (USelvaSwimComponent* Swim = USelvaSwimComponent::Get(C))
				{
					Swim->SetTestInput(FVector::ZeroVector, 0.f);
					Swim->HandleDiveReleased();
					Swim->HandleJumpReleased();
				}
				C->GetCharacterMovement()->StopMovementImmediately();
				C->SetActorLocation(HomeLocation, false, nullptr, ETeleportType::TeleportPhysics);
				C->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			}
			if (Pool.IsValid())
			{
				Pool->Destroy();
			}
			UE_LOG(LogSelva, Log, TEXT("[Test] %s terminé : %d OK, %d échec(s)"), *Suite, Passed, Failed);
			Index = Steps.Num() + 1;
			Current.Reset();
		}
	};

	TSharedPtr<FSwimRunner> FSwimRunner::Current;

	USelvaCharacterMovement* MoveOf(ASelvaCharacter* C)
	{
		return C ? Cast<USelvaCharacterMovement>(C->GetCharacterMovement()) : nullptr;
	}

	void Face(ASelvaCharacter* C, float Yaw, float Pitch = 0.f)
	{
		if (AController* Controller = C->GetController())
		{
			Controller->SetControlRotation(FRotator(Pitch, Yaw, 0.f));
		}
		C->SetActorRotation(FRotator(0.f, Yaw, 0.f));
	}

	/** Place le joueur à la surface (poitrine à fleur d'eau) au point Local du bassin, tourné vers LocalYaw. */
	void FloatAt(ASelvaCharacter* C, const ASelvaSwimPool* Pool, const FVector2D& Local, float LocalYaw)
	{
		USelvaCharacterMovement* Move = MoveOf(C);
		Move->StopMovementImmediately();
		const FVector At = Pool->ToWorld(FVector(Local.X, Local.Y, 0.f));
		C->SetActorLocation(FVector(At.X, At.Y, Pool->GetWaterSurfaceZ() - Move->FloatOffset - 1.f), false, nullptr, ETeleportType::TeleportPhysics);
		Move->SetMovementMode(MOVE_Swimming);
		Face(C, Pool->ToWorldYaw(LocalYaw));
	}

	FVector Horizontal(float Yaw)
	{
		return FRotator(0.f, Yaw, 0.f).Vector();
	}

	ASelvaSwimPool* NearestPool(ASelvaCharacter* C)
	{
		ASelvaSwimPool* Best = nullptr;
		float BestDist = TNumericLimits<float>::Max();
		for (TActorIterator<ASelvaSwimPool> It(C->GetWorld()); It; ++It)
		{
			const float D = FVector::DistSquared(It->GetActorLocation(), C->GetActorLocation());
			if (D < BestDist)
			{
				BestDist = D;
				Best = *It;
			}
		}
		return Best;
	}

	void UseItem(ASelvaCharacter* C, FName ItemId)
	{
		if (USelvaInventoryComponent* Inv = C->GetInventory())
		{
			Inv->OnItemUsed.Broadcast(SelvaItems::Find(ItemId), C);
		}
	}

	struct FSwimState
	{
		TMap<FName, int32> Sounds;
		int32 Entries = 0;
		int32 Hoists = 0;
		float Health = 0.f;
		float Drop1 = 0.f;
		float Stamina = 0.f;
		float ZMark = 0.f;
	};

	int32 SoundsSince(const USelvaSwimComponent* Swim, const FSwimState& S, const TCHAR* Kind)
	{
		const int32* Now = Swim->SoundEvents.Find(Kind);
		const int32* Before = S.Sounds.Find(Kind);
		return (Now ? *Now : 0) - (Before ? *Before : 0);
	}

	void RunSuite(ASelvaCharacter* C)
	{
		if (FSwimRunner::Current.IsValid())
		{
			UE_LOG(LogSelva, Warning, TEXT("[Test] nagetest déjà en cours"));
			return;
		}
		TSharedRef<FSwimRunner> Runner = MakeShared<FSwimRunner>();
		FSwimRunner::Current = Runner;
		FSwimRunner* R = &Runner.Get();
		R->Character = C;
		TSharedRef<FSwimState> S = MakeShared<FSwimState>();
		UWorld* World = C->GetWorld();
		USelvaSwimComponent* Swim = USelvaSwimComponent::Get(C);
		USelvaCharacterMovement* Move = MoveOf(C);
		USelvaBreathComponent* Breath = C->FindComponentByClass<USelvaBreathComponent>();
		USelvaPlayerLightComponent* Light = C->FindComponentByClass<USelvaPlayerLightComponent>();
		ASelvaPlayerState* PS = C->GetPlayerState<ASelvaPlayerState>();
		if (!Swim || !Move || !Breath || !PS)
		{
			UE_LOG(LogSelva, Error, TEXT("[Test] nagetest ÉCHEC : composants de nage absents (mouvement %d, nage %d, souffle %d)"), Move ? 1 : 0, Swim ? 1 : 0, Breath ? 1 : 0);
			UE_LOG(LogSelva, Log, TEXT("[Test] nagetest terminé : 0 OK, 1 échec(s)"));
			FSwimRunner::Current.Reset();
			return;
		}
		// Bassin en hauteur au-dessus du joueur : rien d'autre de la carte ne gêne.
		const FVector Origin = C->GetActorLocation() + FVector(0.f, 0.f, 2500.f - C->GetDefaultHalfHeight());
		ASelvaSwimPool* PoolActor = ASelvaSwimPool::Spawn(World, Origin, 0.f);
		R->Pool = PoolActor;
		auto P = [R]() { return R->Pool.Get(); };
		auto Feet = [C]() { return C->GetActorLocation().Z - C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(); };
		auto Local = [C, P]() { return P()->GetActorTransform().InverseTransformPosition(C->GetActorLocation()); };
		auto Swimming = [Swim]() { return Swim->IsSwimming(); };
		auto Walking = [C]() { return C->GetCharacterMovement()->MovementMode == MOVE_Walking; };

		// --- Préparation : hache en main, bûches à l'épaule, briquet allumé, frontale ---------------
		R->Do(TEXT("préparation"), [C, PS, S, Swim, Move, Light]()
		{
			USelvaInventoryComponent* Inv = C->GetInventory();
			Inv->AddItem(SelvaItems::Ids::Axe, 1);
			Inv->AddItem(SelvaItems::Ids::Lighter, 1);
			Inv->AddItem(SelvaItems::Ids::Headlamp, 1);
			Inv->AddItem(SelvaItems::Ids::Battery, 2);
			C->GetCombat()->ServerEquip(SelvaItems::Ids::Axe);
			PS->AddLogs(2);
			UseItem(C, SelvaItems::Ids::Lighter);
			UseItem(C, SelvaItems::Ids::Headlamp);
			if (Light)
			{
				Light->RequestMode(ESelvaPlayerLightMode::Headlamp);
			}
			S->Sounds = Swim->SoundEvents;
			S->Entries = Swim->ServerWaterEntries;
			S->Hoists = Move->GetHoistCount();
		});
		R->Now(TEXT("préparation : hache en main, 2 bûches, briquet allumé, frontale allumée"), [C, PS, Light]()
		{
			return C->GetCombat()->GetEquippedId() == SelvaItems::Ids::Axe && PS->GetLogCount() == 2 && C->GetCombat()->IsLighterOn()
				&& Light && Light->GetMode() == ESelvaPlayerLightMode::Headlamp;
		});

		// --- Entrée -----------------------------------------------------------------------------------
		R->Add(TEXT("entrée : tombé dans l'eau, on nage"), [C, P]()
		{
			C->GetCharacterMovement()->StopMovementImmediately();
			C->SetActorLocation(P()->ToWorld(FVector(0.f, 0.f, ASelvaSwimPool::WaterTop + 200.f)), false, nullptr, ETeleportType::TeleportPhysics);
			C->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			Face(C, P()->ToWorldYaw(0.f));
		}, Swimming, 4.f);
		R->Now(TEXT("entrée : le serveur l'a vue (une entrée)"), [Swim, S]() { return Swim->ServerWaterEntries == S->Entries + 1; });
		R->Now(TEXT("entrée : les bûches tombent à l'eau"), [PS]() { return PS->GetLogCount() == 0; });
		R->Now(TEXT("entrée : la hache est rangée"), [C]() { return C->GetCombat()->GetEquippedId().IsNone(); });
		R->Now(TEXT("entrée : arme rangée, pas d'étiquette d'arme à l'écran"), [Swim]() { return Swim->IsWeaponStowed(); });
		R->Now(TEXT("entrée : vitesse de nage plus lente qu'à pied"), [C]() { return C->GetCharacterMovement()->MaxSwimSpeed < C->GetCharacterMovement()->MaxWalkSpeed * 0.7f; });

		// --- Flottaison -------------------------------------------------------------------------------
		R->Add(TEXT("flottaison : la poussée ramène la poitrine à fleur d'eau"), nullptr, [Move]() { return FMath::Abs(Move->GetFloatDepth()) < 6.f; }, 8.f);
		R->Wait(TEXT("flotte"), 1.5f);
		R->Now(TEXT("flottaison : tête hors de l'eau, pas d'apnée"), [Swim, Breath]() { return Swim->GetHeadDepth() < -8.f && !Breath->IsUnderwater() && !Swim->IsCameraUnderwater(); });
		R->Now(TEXT("flottaison : immobile (ni coule ni s'envole)"), [C]() { return FMath::Abs(C->GetVelocity().Z) < 8.f; });
		R->Now(TEXT("flottaison : bras de brasse en vue subjective"), [Swim]()
		{
			FVector A, B;
			FRotator RA, RB;
			return Swim->GetArmStroke(A, B, RA, RB) > 0.9f;
		});
		R->Now(TEXT("flottaison : bras de la vue subjective animés (AS_BrasNage_*)"), [Swim]() { return Swim->AreAnimatedArmsShown(); });
		R->Now(TEXT("flottaison : yeux 8 à 20 cm au-dessus de l'eau"), [C, Move]()
		{
			const float Depth = Move->GetDepthOf(C->GetFirstPersonCamera()->GetComponentLocation());
			UE_LOG(LogSelva, Log, TEXT("[Nage] test : yeux à %.1f cm au-dessus de l'eau"), -Depth);
			return Depth < -8.f && Depth > -20.f;
		});
		// Corps vu des autres : une caméra de spectateur fait poser son propre corps (sans changer la vue).
		R->Do(TEXT("pose vue de l'extérieur"), [C, Swim]()
		{
			Swim->ExternalCamera = C->GetWorld()->SpawnActor<ACameraActor>(C->GetActorLocation() + FVector(300.f, 0.f, 200.f), FRotator::ZeroRotator);
		});
		R->Wait(TEXT("pose"), 2.5f);
		R->Now(TEXT("corps vu des autres : tête et haut des épaules hors de l'eau en surface"), [Swim]()
		{
			UE_LOG(LogSelva, Log, TEXT("[Nage] test : tête du corps %.1f cm au-dessus de l'eau, bascule %.1f°"), Swim->GetBodyHeadAboveWater(), Swim->GetBodyPitch());
			return Swim->IsSwimPoseActive() && Swim->GetBodyHeadAboveWater() > 6.f && Swim->GetBodyHeadAboveWater() < 24.f;
		});
		R->Now(TEXT("corps vu des autres : presque droit sur place"), [Swim]() { return Swim->GetBodyPitch() < 25.f; });
		R->Now(TEXT("corps vu des autres : animations du pack jouées (s'il est installé)"), [Swim]()
		{
			return !Swim->HasSwimAnims() || Swim->IsSwimAnimActive();
		});
		R->Do(TEXT("fin de la pose vue de l'extérieur"), [Swim]()
		{
			if (AActor* Cam = Swim->ExternalCamera.Get())
			{
				Cam->Destroy();
			}
			Swim->ExternalCamera.Reset();
		});
		// Le plongeon de l'entrée a pu l'éteindre : on le rallume, il tient tant que la tête est dehors.
		R->Do(TEXT("rallume le briquet"), [C]()
		{
			if (!C->GetCombat()->IsLighterOn())
			{
				UseItem(C, SelvaItems::Ids::Lighter);
			}
		});
		R->Wait(TEXT("flotte, briquet allumé"), 1.5f);
		R->Now(TEXT("flottaison : briquet encore allumé tête hors de l'eau"), [C]() { return C->GetCombat()->IsLighterOn(); });

		// --- Nage en surface ---------------------------------------------------------------------------
		R->Add(TEXT("surface : en avançant le regard un peu bas, on reste en surface"), [C, Swim, S]()
		{
			S->ZMark = C->GetActorLocation().X;
			const FRotator View(-20.f, C->GetControlRotation().Yaw, 0.f);
			Face(C, View.Yaw, View.Pitch);
			Swim->SetTestInput(Swim->GetSwimForward(View), 2.f);
		}, [C, S, Move]() { return C->GetActorLocation().X - S->ZMark > 250.f && Move->GetFloatDepth() < 12.f; }, 3.f);
		R->Now(TEXT("surface : vitesse de nage sous la vitesse de marche"), [C]() { return C->GetVelocity().Size() < C->GetCharacterMovement()->MaxWalkSpeed * 0.7f; });
		R->Add(TEXT("surface : inertie, on glisse encore après avoir lâché"), [Swim]() { Swim->SetTestInput(FVector::ZeroVector, 0.f); },
			[C]() { return C->GetVelocity().Size2D() > 40.f; }, 0.4f);
		R->Add(TEXT("surface : puis on s'arrête"), nullptr, [C]() { return C->GetVelocity().Size2D() < 15.f; }, 5.f);

		// --- Plongée (Ctrl) et remontée (Espace) -------------------------------------------------------
		R->Add(TEXT("plongée : Ctrl fait descendre, tête sous l'eau"), [Swim, C]() { Face(C, C->GetControlRotation().Yaw, 0.f); Swim->HandleDivePressed(); },
			[Swim]() { return Swim->IsHeadUnderwater() && Swim->GetHeadDepth() > 80.f; }, 4.f);
		R->Now(TEXT("plongée : apnée, l'air baisse"), [Breath]() { return Breath->IsUnderwater(); });
		R->Now(TEXT("plongée : la caméra voit sous l'eau"), [Swim]() { return Swim->IsCameraUnderwater(); });
		R->Now(TEXT("plongée : le briquet s'éteint"), [C]() { return !C->GetCombat()->IsLighterOn(); });
		R->Now(TEXT("plongée : la frontale reste allumée"), [Light]() { return Light && Light->GetMode() == ESelvaPlayerLightMode::Headlamp; });
		R->Add(TEXT("remontée : Espace fait remonter à la surface"), [Swim]() { Swim->HandleDiveReleased(); Swim->HandleJumpPressed(); },
			[Move]() { return Move->GetFloatDepth() < 4.f; }, 5.f);
		R->Do(TEXT("lâche Espace"), [Swim]() { Swim->HandleJumpReleased(); });
		R->Add(TEXT("plongée : relâchée au fond, la poussée remonte seule"), [Swim]() { Swim->HandleDivePressed(); },
			[Swim]() { return Swim->GetHeadDepth() > 120.f; }, 5.f);
		R->Add(TEXT("poussée : retour à la surface sans rien toucher"), [Swim]() { Swim->HandleDiveReleased(); },
			[Move]() { return Move->GetFloatDepth() < 5.f; }, 12.f);

		// --- Plongée au regard ------------------------------------------------------------------------
		R->Add(TEXT("regard : regarder vers le bas en avançant fait plonger"), [C, Swim, P]()
		{
			FloatAt(C, P(), FVector2D(-100.f, 0.f), 0.f);
			const FRotator View(-60.f, P()->ToWorldYaw(0.f), 0.f);
			Face(C, View.Yaw, View.Pitch);
			Swim->SetTestInput(Swim->GetSwimForward(View), 2.5f);
		}, [Swim]() { return Swim->GetHeadDepth() > 60.f; }, 3.f);
		R->Add(TEXT("regard : regarder vers le haut en avançant fait remonter"), [C, Swim, P]()
		{
			const FRotator View(55.f, P()->ToWorldYaw(0.f), 0.f);
			Face(C, View.Yaw, View.Pitch);
			Swim->SetTestInput(Swim->GetSwimForward(View), 3.f);
		}, [Move]() { return Move->GetFloatDepth() < 5.f; }, 4.f);

		// --- Apnée et noyade ------------------------------------------------------------------------
		R->Add(TEXT("apnée : au fond"), [C, Swim, P]()
		{
			Swim->SetTestInput(FVector::ZeroVector, 0.f);
			FloatAt(C, P(), FVector2D(200.f, 0.f), 0.f);
			Swim->HandleDivePressed();
		}, [Swim]() { return Swim->GetHeadDepth() > 120.f; }, 5.f);
		R->Do(TEXT("air presque vide"), [Breath, C, S]()
		{
			Breath->SetAirForTest(1.5f);
			S->Health = C->GetSurvival()->GetHealth();
		});
		R->Add(TEXT("noyade : sans air, la vie baisse"), nullptr, [C, S]() { return C->GetSurvival()->GetHealth() < S->Health - 1.f; }, 4.f);
		R->Do(TEXT("mesure 1"), [C, S]() { S->Drop1 = C->GetSurvival()->GetHealth(); });
		R->Wait(TEXT("noyade 2 s"), 2.05f);
		R->Do(TEXT("mesure 2"), [C, S]() { S->Drop1 = S->Drop1 - C->GetSurvival()->GetHealth(); S->Health = C->GetSurvival()->GetHealth(); });
		R->Wait(TEXT("noyade 2 s de plus"), 2.05f);
		R->Now(TEXT("noyade : progressive (perte plus forte avec le temps)"), [C, S]()
		{
			const float Drop2 = S->Health - C->GetSurvival()->GetHealth();
			UE_LOG(LogSelva, Log, TEXT("[Nage] noyade : %.1f PV puis %.1f PV en 2 s"), S->Drop1, Drop2);
			return S->Drop1 > 0.f && Drop2 > S->Drop1;
		});
		R->Add(TEXT("reprise : remonte, la tête sort"), [Swim]() { Swim->HandleDiveReleased(); Swim->HandleJumpPressed(); },
			[Breath]() { return !Breath->IsUnderwater(); }, 8.f);
		R->Add(TEXT("reprise : l'air revient vite à la surface"), [Swim]() { Swim->HandleJumpReleased(); },
			[Breath]() { return Breath->GetAirPct() > 0.6f; }, 3.f);
		R->Now(TEXT("reprise : halètement en sortant la tête"), [Swim, S]() { return SoundsSince(Swim, *S, TEXT("Halete")) > 0; });
		R->Do(TEXT("soins"), [C]()
		{
			USelvaSurvivalComponent* Sv = C->GetSurvival();
			Sv->RestoreFromSave(Sv->GetMaxHealth(), Sv->GetHunger(), Sv->GetThirst(), Sv->GetStamina(), Sv->GetRest());
		});

		// --- Sorties --------------------------------------------------------------------------------
		R->Add(TEXT("berge : en nageant vers le bord (80 cm), on se hisse dessus"), [C, Swim, P]()
		{
			FloatAt(C, P(), FVector2D(ASelvaSwimPool::InnerX - 160.f, 0.f), 0.f);
			Swim->SetTestInput(Horizontal(P()->ToWorldYaw(0.f)), 4.f);
		}, [Walking, Feet, P]() { return Walking() && Feet() > P()->GetActorLocation().Z + ASelvaSwimPool::BankTop - 5.f; }, 5.f);
		R->Now(TEXT("berge : une sortie par le haut du bord"), [Move, S]() { return Move->GetHoistCount() == S->Hoists + 1; });
		R->Now(TEXT("berge : éclaboussure de sortie"), [Swim, S]() { return SoundsSince(Swim, *S, TEXT("Sortie")) > 0; });
		R->Now(TEXT("berge : écran mouillé en sortant"), [Swim]() { return Swim->GetWetAlpha() > 0.3f; });
		R->Add(TEXT("mur : face au mur haut (2,10 m), pas de sortie"), [C, Swim, P, S, Move]()
		{
			S->Hoists = Move->GetHoistCount();
			FloatAt(C, P(), FVector2D(0.f, ASelvaSwimPool::InnerY - 160.f), 90.f);
			Swim->SetTestInput(Horizontal(P()->ToWorldYaw(90.f)), 3.f);
		}, nullptr, 3.f);
		R->Now(TEXT("mur : toujours à la nage, contre le mur"), [Swimming, Move, S]() { return Swimming() && Move->GetHoistCount() == S->Hoists; });
		R->Add(TEXT("rebord : rebord bas (50 cm), on se hisse dessus"), [C, Swim, P]()
		{
			FloatAt(C, P(), FVector2D(0.f, -ASelvaSwimPool::InnerY + 160.f), -90.f);
			Swim->SetTestInput(Horizontal(P()->ToWorldYaw(-90.f)), 4.f);
		}, [Walking, Feet, P]() { return Walking() && Feet() > P()->GetActorLocation().Z + ASelvaSwimPool::LowLedgeTop - 5.f; }, 5.f);
		R->Add(TEXT("plage : on nage vers la pente et on reprend pied"), [C, Swim, P]()
		{
			FloatAt(C, P(), FVector2D(ASelvaSwimPool::BeachBottomX + 150.f, 0.f), 180.f);
			Swim->SetTestInput(Horizontal(P()->ToWorldYaw(180.f)), 9.f);
		}, [Walking, Local]() { return Walking() && Local().X < -450.f; }, 9.f);
		R->Add(TEXT("plage : on sort de l'eau à pied jusqu'à la terrasse"), nullptr, [Walking, Local]() { return Walking() && Local().X < -ASelvaSwimPool::InnerX - 40.f; }, 6.f);
		R->Do(TEXT("stop"), [Swim]() { Swim->SetTestInput(FVector::ZeroVector, 0.f); });

		// --- Torche, sprint ---------------------------------------------------------------------------
		R->Add(TEXT("torche : allumée, puis éteinte sous l'eau"), [C, Swim, P]()
		{
			C->GetInventory()->AddItem(SelvaItems::Ids::Torch, 1);
			UseItem(C, SelvaItems::Ids::Torch);
			FloatAt(C, P(), FVector2D(300.f, 200.f), 0.f);
			Swim->HandleDivePressed();
		}, [C, Swim]() { return Swim->IsHeadUnderwater() && !C->GetCrafting()->IsTorchLit(); }, 4.f);
		R->Add(TEXT("torche : remonte"), [Swim]() { Swim->HandleDiveReleased(); }, [Move]() { return Move->GetFloatDepth() < 5.f; }, 10.f);
		R->Add(TEXT("sprint : la nage rapide coûte de l'endurance"), [C, Swim, S, P]()
		{
			FloatAt(C, P(), FVector2D(-100.f, -300.f), 0.f);
			S->Stamina = C->GetSurvival()->GetStamina();
			C->GetSurvival()->RequestSprint(true);
			Swim->SetTestInput(Horizontal(P()->ToWorldYaw(0.f)), 2.5f);
		}, [C, S]()
		{
			return C->GetCharacterMovement()->MaxSwimSpeed > 300.f && C->GetSurvival()->GetStamina() < S->Stamina - 3.f && C->GetVelocity().Size2D() > 280.f;
		}, 3.f);
		R->Do(TEXT("fin du sprint"), [C, Swim]()
		{
			C->GetSurvival()->RequestSprint(false);
			Swim->SetTestInput(FVector::ZeroVector, 0.f);
		});

		// --- Points d'accroche des sons -------------------------------------------------------------
		R->Now(TEXT("sons : entrée, brasse, plongeon, bulles, sortie déclenchés"), [Swim, S]()
		{
			const int32 E = SoundsSince(Swim, *S, TEXT("Entree")), B = SoundsSince(Swim, *S, TEXT("Brasse")), D = SoundsSince(Swim, *S, TEXT("Plonge"));
			const int32 U = SoundsSince(Swim, *S, TEXT("Bulles")), X = SoundsSince(Swim, *S, TEXT("Sortie"));
			UE_LOG(LogSelva, Log, TEXT("[Nage] sons : entrée %d, brasse %d, sous l'eau %d, plongeon %d, bulles %d, sortie %d, halètement %d"),
				E, B, SoundsSince(Swim, *S, TEXT("BrasseSous")), D, U, X, SoundsSince(Swim, *S, TEXT("Halete")));
			return E > 0 && B > 0 && D > 0 && U > 0 && X > 0;
		});

		Runner->Start();
	}
}

namespace SelvaSwimTests
{
	bool HandleDebugCommand(ASelvaCharacter* Character, const TArray<FString>& Parts)
	{
#if UE_BUILD_SHIPPING
		return false;
#else
		if (!Character || Parts.Num() == 0)
		{
			return false;
		}
		if (Parts[0] == TEXT("nagetest"))
		{
			RunSuite(Character);
			return true;
		}
		if (Parts[0] != TEXT("nage") || Parts.Num() < 2)
		{
			return false;
		}
		UWorld* World = Character->GetWorld();
		const FString& Verb = Parts[1];
		if (Verb == TEXT("bassin"))
		{
			// Devant soi, posé au sol (trace vers le bas).
			const float Yaw = Character->GetControlRotation().Yaw;
			FVector At = Character->GetActorLocation() + Horizontal(Yaw) * 2200.f;
			FHitResult Hit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SelvaPool), false, Character);
			if (World->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 3000.f), At - FVector(0.f, 0.f, 6000.f), ECC_WorldStatic, Params))
			{
				At = Hit.ImpactPoint;
			}
			ASelvaSwimPool* Pool = ASelvaSwimPool::Spawn(World, At, Yaw);
			UE_LOG(LogSelva, Log, TEXT("[Nage] bassin posé : %s"), Pool ? *Pool->GetName() : TEXT("échec"));
			return true;
		}
		if (Verb == TEXT("tp"))
		{
			ASelvaSwimPool* Pool = NearestPool(Character);
			if (!Pool)
			{
				UE_LOG(LogSelva, Warning, TEXT("[Nage] pas de bassin (Selva nage bassin)"));
				return true;
			}
			const FString Where = Parts.Num() > 2 ? Parts[2] : TEXT("centre");
			if (Where == TEXT("berge"))
			{
				FloatAt(Character, Pool, FVector2D(ASelvaSwimPool::InnerX - 180.f, 150.f), 0.f);
			}
			else if (Where == TEXT("plage"))
			{
				FloatAt(Character, Pool, FVector2D(ASelvaSwimPool::BeachBottomX + 200.f, 0.f), 180.f);
			}
			else if (Where == TEXT("mur"))
			{
				FloatAt(Character, Pool, FVector2D(0.f, ASelvaSwimPool::InnerY - 200.f), 90.f);
			}
			else if (Where == TEXT("fond"))
			{
				FloatAt(Character, Pool, FVector2D(300.f, 0.f), 0.f);
				Character->SetActorLocation(Pool->ToWorld(FVector(300.f, 0.f, ASelvaSwimPool::FloorTop + 120.f)), false, nullptr, ETeleportType::TeleportPhysics);
			}
			else if (Where == TEXT("bord"))
			{
				// Debout sur la berge, face à l'eau.
				Character->GetCharacterMovement()->StopMovementImmediately();
				Character->SetActorLocation(Pool->ToWorld(FVector(ASelvaSwimPool::InnerX + 120.f, 0.f, ASelvaSwimPool::BankTop + 100.f)), false, nullptr, ETeleportType::TeleportPhysics);
				Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
				Face(Character, Pool->ToWorldYaw(180.f));
			}
			else
			{
				const float Y = Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : 0.f;
				FloatAt(Character, Pool, FVector2D(Parts.Num() > 2 && Where.IsNumeric() ? FCString::Atof(*Where) : 0.f, Y), 0.f);
			}
			return true;
		}
		if (Verb == TEXT("etat"))
		{
			for (TActorIterator<ASelvaCharacter> It(World); It; ++It)
			{
				const USelvaSwimComponent* Swim = USelvaSwimComponent::Get(*It);
				const USelvaCharacterMovement* Move = MoveOf(*It);
				const USelvaBreathComponent* Breath = It->FindComponentByClass<USelvaBreathComponent>();
				UE_LOG(LogSelva, Log, TEXT("[Nage] état %s : nage %d, poitrine %.0f cm, tête %.0f cm, apnée %d, air %.1f/%.0f, entrées %d, sorties par un bord %d, z %.0f"),
					*It->GetName(), Swim && Swim->IsSwimming() ? 1 : 0, Move ? Move->GetFloatDepth() : -1.f, Swim ? Swim->GetHeadDepth() : -1.f,
					Breath && Breath->IsUnderwater() ? 1 : 0, Breath ? Breath->GetAir() : -1.f, Breath ? Breath->GetMaxAir() : -1.f,
					Swim ? Swim->ServerWaterEntries : -1, Move ? Move->GetHoistCount() : -1, It->GetActorLocation().Z);
			}
			return true;
		}
		if (Verb == TEXT("air") && Parts.Num() > 2)
		{
			if (USelvaBreathComponent* Breath = Character->FindComponentByClass<USelvaBreathComponent>())
			{
				Breath->SetAirForTest(FCString::Atof(*Parts[2]));
			}
			return true;
		}
		if (Verb == TEXT("plonge") || Verb == TEXT("monte") || Verb == TEXT("avance") || Verb == TEXT("lache"))
		{
			// Côté serveur (l'hôte, ou un invité via sa commande) : appuis Ctrl / Espace / avance.
			if (USelvaSwimComponent* Swim = USelvaSwimComponent::Get(Character))
			{
				const float Seconds = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 2.f;
				if (Verb == TEXT("lache"))
				{
					Swim->HandleDiveReleased();
					Swim->HandleJumpReleased();
					Swim->SetTestInput(FVector::ZeroVector, 0.f);
				}
				else if (Verb == TEXT("avance"))
				{
					Swim->SetTestInput(Horizontal(Character->GetControlRotation().Yaw), Seconds);
				}
				else
				{
					Swim->SetTestInput(FVector(0.f, 0.f, Verb == TEXT("monte") ? 1.f : -1.f), Seconds);
				}
			}
			return true;
		}
		return false;
#endif
	}
}
