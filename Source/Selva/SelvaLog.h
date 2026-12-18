// Selva - bûche ramassable (prototype S0), répliquée.
//
// Apparaît (côté serveur) quand un arbre est abattu. Un joueur la vise et appuie sur E :
// RPC serveur (ASelvaCharacter::Server_PickupLog) -> le serveur valide la portée,
// ajoute 1 bûche au PlayerState du joueur et détruit la bûche chez tout le monde.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SelvaLog.generated.h"

class UStaticMeshComponent;

UCLASS()
class SELVA_API ASelvaLog : public AActor
{
	GENERATED_BODY()

public:
	ASelvaLog();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Serveur uniquement : marque la bûche comme prise (évite un double ramassage) et la détruit. */
	bool TryConsume();

protected:
	UPROPERTY(VisibleAnywhere, Category = "Selva|Bûche")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** Vrai modèle de bûche (visuel seul). S'il est absent du projet, le cylindre coloré reste visible. */
	UPROPERTY(VisibleAnywhere, Category = "Selva|Bûche")
	TObjectPtr<UStaticMeshComponent> Model;

private:
	void ApplyModel();

	bool bConsumed = false;
};
