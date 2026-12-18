// Selva - GPS tenu dans la main gauche (équipement de départ).
//
// M (appui court) lève ou baisse le GPS : il monte dans la main gauche, son écran montre la carte
// autour du joueur (nord en haut), les coéquipiers, les lieux découverts et les marqueurs partagés.
// On marche, on court et on se bat d'une main pendant qu'on le tient. M maintenu ouvre la carte
// détaillée (plein écran) pour poser des marqueurs ; molette, GPS levé : zoom de l'écran.
//
// Réseau : l'état levé / baissé est répliqué (les autres voient l'appareil dans la main gauche du
// corps) ; le joueur qui le tient l'applique tout de suite chez lui (pas d'attente du serveur).
// L'écran est une cible de rendu (UCanvasRenderTarget2D) dessinée par ASelvaHUD::DrawGpsScreen et
// posée sur le maillage par le matériau du moteur Widget3DPassThrough (paramètre « SlateUI »).
//
// Forme provisoire : boîtier en formes de base du moteur, en attendant un modèle validé.
// La main gauche est prise : le briquet s'éteint quand on lève le GPS, et le GPS se baisse quand on
// allume le briquet ; avec une torche allumée, le GPS ne se lève pas.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SelvaGpsComponent.generated.h"

class UCanvas;
class UTexture;
class UCanvasRenderTarget2D;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class USelvaItemDefinition;

UCLASS(ClassGroup = (Selva), meta = (BlueprintSpawnableComponent))
class SELVA_API USelvaGpsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USelvaGpsComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** GPS levé (état voulu, immédiat chez le joueur qui le tient). */
	bool IsRaised() const { return bRaised; }
	/** 0 = baissé, 1 = levé, entre les deux pendant le geste (vue subjective). */
	float GetRaiseAlpha() const { return RaiseAlpha; }
	/** Le joueur a un GPS sur lui. */
	bool HasGps() const;

	/** Joueur local : lève / baisse (refusé sans GPS, avec une torche allumée, mort). */
	void SetRaised(bool bWant);
	void ToggleRaised() { SetRaised(!bRaised); }

	/** Main gauche de la vue subjective : vrai si le GPS la tient (geste compris). */
	bool IsHoldingLeftHand() const { return RaiseAlpha > 0.01f; }

	/**
	 * Vue subjective : où doit être l'appareil (repère caméra, avant le balancement et la remontée
	 * des bras), écran tourné vers l'œil. OutAlpha = avancement du geste (0 baissé, 1 levé).
	 */
	bool GetWantedDeviceInCamera(FTransform& OutDevice, float& OutAlpha) const;

	/** Appareil dans le repère de l'os hand_l, d'après le repère de la paume (ASelvaCharacter::GetLeftPalmFrame). */
	FTransform GetDeviceInHand(const FTransform& PalmFrame) const;

	/** Doigts et pouce de la main gauche refermés sur l'appareil (rotation ajoutée à chaque phalange). */
	/** Phalange Joint (0 = 1re, 1-2 = suivantes) du doigt Finger (0 index ... 3 auriculaire). */
	FRotator GetFingerCurl(int32 Finger, int32 Joint) const
	{
		const int32 F = FMath::Clamp(Finger, 0, 3);
		if (Joint == 0) { return GripFingerCurl + GripFingerBase[F]; }
		return (Joint == 1 ? GripFingerCurlTip : GripFingerCurlEnd) + GripFingerTip[F];
	}
	FRotator GetThumbCurl() const { return GripThumbCurl; }
	FRotator GetThumbCurlTip() const { return GripThumbCurlTip; }

	/** Image de l'écran (nulle quand le GPS est baissé ou chez les autres joueurs). */
	UTexture* GetScreenTexture() const;
	/** Coins de l'écran dans le monde, vus par le porteur : haut gauche, haut droit, bas droit, bas gauche. */
	bool GetScreenCorners(FVector OutCorners[4]) const;

	/** Zoom de l'écran (pixels par mètre, avant l'échelle de l'écran). */
	float GetScreenZoom() const { return ScreenZoom; }
	void ZoomStep(int32 Direction);
	void SetScreenZoom(float Zoom);

	/** Réglage en jeu (commande « Selva gps set <nom> <valeurs> ») ; journal des valeurs. */
	bool DebugSet(const TArray<FString>& Args);
	void DebugLog() const;

	/** Repère caméra (cm) : où se tient le GPS levé (centre de l'appareil). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector HeldLocation = FVector(23.f, -7.5f, -5.5f);

	/** Biais ajouté à l'appareil levé (l'écran regarde l'œil, puis ce biais). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator HeldRotation = FRotator(0.f, 0.f, -8.f);

	/** Position baissée (hors de l'image) d'où part le geste. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector LoweredLocation = FVector(22.f, -22.f, -50.f);

	/**
	 * Appareil dans le repère de la paume (cm) : X = hors de la paume, Y = vers le poignet,
	 * Z = vers l'index. Le dos de l'appareil repose dans la paume, les doigts passent le bord droit.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector GripOffset = FVector(3.3f, -2.3f, 5.f);

	/** -45 : la main monte en biais derrière l'appareil, du coin bas gauche vers le bord droit. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripRotation = FRotator(0.f, 0.f, -10.f);

	/**
	 * Doigts : 1re phalange, puis les deux suivantes. Au repos, les doigts du personnage sont pliés d'environ
	 * 45° vers la paume : la 1re phalange est dépliée (+45) pour longer le dos de l'appareil, les suivantes
	 * se referment (-45) autour du bord droit.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripFingerCurl = FRotator(0.f, 45.f, 0.f);

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripFingerCurlTip = FRotator(0.f, -60.f, 0.f);

	/** Dernière phalange : presque droite pour que le bout du doigt se pose à plat le long de la tranche. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripFingerCurlEnd = FRotator(0.f, -15.f, 0.f);

	/**
	 * Ajout par doigt (0 index, 1 majeur, 2 annulaire, 3 auriculaire), sur la 1re phalange puis sur les
	 * suivantes (pitch + : vers l'auriculaire). Comme un téléphone tenu d'une main : doigts à l'horizontale
	 * posés le long de la tranche droite, index plus haut et à part, les trois autres étagés en dessous.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripFingerBase[4] = { FRotator(-15.f, 10.f, 0.f), FRotator(8.f, 0.f, 0.f), FRotator(-5.f, 0.f, 0.f), FRotator(-18.f, 0.f, 0.f) };

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripFingerTip[4] = { FRotator::ZeroRotator, FRotator::ZeroRotator, FRotator::ZeroRotator, FRotator(0.f, 30.f, 0.f) }; // auriculaire moins replié : il est plus court

	/** Pouce : la base (thumb_01) l'amène devant l'appareil, sur les boutons ; les deux phalanges suivantes le referment. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripThumbCurl = FRotator(0.f, -30.f, 15.f);

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator GripThumbCurlTip = FRotator(0.f, -10.f, 0.f);

	/** Modèle (GPS Tripo validé le 5 déc.) : hauteur voulue, antenne comprise (cm). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float DeviceHeight = 20.f;

	/**
	 * Le maillage Tripo est penché dans son propre repère. Axes principaux mesurés sur ses 17 001 sommets
	 * (8 déc.) : épaisseur 3,9, largeur 8,0, longueur 17,55 unités (antenne comprise), écran du côté +Y.
	 * MeshRotation met l'écran vers +X (vers l'œil) et l'antenne vers +Z ; MeshPivot = centre de la boîte
	 * de ces axes, dans le repère du maillage.
	 */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FRotator MeshRotation = FRotator(21.27f, -116.45f, 15.72f);

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector MeshPivot = FVector(0.592f, -0.173f, 8.725f);

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float MeshLength = 17.55f;

	/** Épaisseur, largeur, longueur du maillage (unités du maillage). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector MeshSize = FVector(3.92f, 7.98f, 17.55f);

	/** Écran vert du modèle, en unités du maillage redressé : centre (Y, Z) et taille (largeur, hauteur). Mesuré le 9 déc. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector2D ScreenCenter = FVector2D(-0.05f, 0.15f);

	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FVector2D ScreenSize = FVector2D(4.45f, 4.05f);

	/** Avancée de l'image devant la face avant (cm), pour qu'elle couvre l'écran du modèle. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float ScreenDepth = 0.f;

	/** Durée du geste (s). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float RaiseTime = 0.25f;

	/** Taille de la cible de rendu de l'écran (pixels). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	FIntPoint ScreenResolution = FIntPoint(480, 436);

	/** Images de l'écran par seconde. */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float ScreenRate = 20.f;

	/** Luminosité du rétroéclairage (1 = plein ; la nuit l'écran ne doit pas éclairer la scène). */
	UPROPERTY(EditAnywhere, Category = "Selva|GPS")
	float ScreenBrightness = 0.85f;

	/** Image de la carte posée sur l'écran (0 = on voit l'écran nu du modèle, pour les réglages). */
	bool bShowScreenImage = true;

	/** Réglages : l'appareil flotte devant la caméra, sans la main (pour voir le modèle seul). */
	bool bDebugFloat = false;
	bool UsesHand() const { return !bDebugFloat; }

protected:
	UFUNCTION(Server, Reliable)
	void Server_SetRaised(bool bWant);

	UFUNCTION(Client, Reliable)
	void Client_Message(const FString& Text);

	/** Le serveur corrige le porteur (refus, briquet allumé, mort). */
	UFUNCTION(Client, Reliable)
	void Client_SetRaised(bool bNow);

	UFUNCTION()
	void HandleItemUsed(const USelvaItemDefinition* Item, AActor* User);

	UFUNCTION()
	void DrawScreen(UCanvas* Canvas, int32 Width, int32 Height);

private:
	/** Serveur : peut-on lever maintenant ? (raison du refus sinon). */
	bool CanRaise(FString& OutWhy) const;
	void ApplyRaised(bool bWant);
	void ShowMessage(const FString& Text) const;
	bool IsLocalOwner() const;

	void UpdateVisual(float DeltaTime);
	void BuildFirstPerson();
	void BuildBody();
	/** Boîtier : le modèle Tripo, ou des formes de base s'il manque ; renvoie la face avant (X). */
	float AddDeviceParts(USceneComponent* Root, bool bFirstPerson);
	void DestroyVisual();

	UPROPERTY(Replicated)
	bool bRaised = false;

	float RaiseAlpha = 0.f;
	float ScreenZoom = 0.6f;
	float ScreenAccum = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> FirstRoot;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> BodyRoot;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> DeviceMesh;

	/** Face avant du modèle (X dans le repère de l'appareil, cm) et échelle du maillage, calculées à la construction. */
	float FrontX = 1.3f;
	float DeviceScale = 1.f;
	/** Accroché à la main gauche des bras (sinon à la caméra). */
	bool bInHand = false;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasRenderTarget2D> ScreenTarget;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenMaterial;
};
