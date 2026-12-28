#include "UI/NameplateComponent.h"
#include "UI/NameplateOverlapSubsystem.h"
#include "UI/NameplateWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"

UNameplateComponent::UNameplateComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetWidgetSpace(EWidgetSpace::Screen);
	SetWidgetClass(UNameplateWidget::StaticClass());
	// 글자 길이에 맞춘 크기. 아래 가운데를 머리 위 점에 둔다(몬스터는 HP 바 위로 올리려고 피벗을 바꿈)
	SetDrawAtDesiredSize(true);
	SetPivot(FVector2D(0.5f, 1.f));
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	CanCharacterStepUpOn = ECB_No;
}

void UNameplateComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UNameplateOverlapSubsystem* Overlap = UWorld::GetSubsystem<UNameplateOverlapSubsystem>(GetWorld())) Overlap->Register(this);
}

void UNameplateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UNameplateOverlapSubsystem* Overlap = UWorld::GetSubsystem<UNameplateOverlapSubsystem>(GetWorld())) Overlap->Unregister(this);
	Super::EndPlay(EndPlayReason);
}

UNameplateWidget* UNameplateComponent::GetPlate() const
{
	return Cast<UNameplateWidget>(GetUserWidgetObject());
}

void UNameplateComponent::SetWanted(bool bInWanted)
{
	if (bInWanted && !bWanted)
	{
		bOccluded = CheckOccluded();
		OcclusionTimer = OcclusionIntervalSec;
	}
	bWanted = bInWanted;
}

void UNameplateComponent::SetOverlapped(bool bInOverlapped)
{
	bOverlapped = bInOverlapped;
	if (UNameplateWidget* Plate = GetPlate()) Plate->SetNameShown(!bOverlapped);
}

bool UNameplateComponent::GetNameRect(APlayerController* Viewer, FBox2D& OutRect) const
{
	UNameplateWidget* Plate = GetPlate();
	FVector2D Anchor;
	if (Plate == nullptr || !UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Viewer, GetComponentLocation(), Anchor, false)) return false;

	const FVector2D NameSize = Plate->GetNameSize();
	const FVector2D PlateSize = Plate->GetDesiredSize();
	if (NameSize.X <= 0.0 || NameSize.Y <= 0.0) return false;

	// 이름은 이름표의 맨 아랫줄, 가로는 가운데다. 이름표는 피벗이 머리 위 점에 오게 놓인다
	const double CenterX = Anchor.X + (0.5 - GetPivot().X) * PlateSize.X;
	const double Bottom = Anchor.Y + (1.0 - GetPivot().Y) * PlateSize.Y;
	OutRect = FBox2D(FVector2D(CenterX - NameSize.X * 0.5, Bottom - NameSize.Y), FVector2D(CenterX + NameSize.X * 0.5, Bottom));
	return true;
}

void UNameplateComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 카메라와 이름표 사이를 벽·건물(WorldStatic)이 막으면 숨긴다(D-380). 숨길 때는 검사하지 않는다
	if (bWanted)
	{
		OcclusionTimer -= DeltaTime;
		if (OcclusionTimer <= 0.f)
		{
			OcclusionTimer = OcclusionIntervalSec;
			bOccluded = CheckOccluded();
		}
	}

	// 위젯은 컴포넌트 등록 뒤에 생기므로 생길 때까지 매 Tick 맞춘다
	if (UUserWidget* Plate = GetUserWidgetObject())
	{
		const ESlateVisibility Want = IsPlateShown() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (Plate->GetVisibility() != Want) Plate->SetVisibility(Want);
	}
}

bool UNameplateComponent::CheckOccluded() const
{
	UWorld* World = GetWorld();
	const APlayerCameraManager* Camera = World ? UGameplayStatics::GetPlayerCameraManager(World, 0) : nullptr;
	if (Camera == nullptr) return false;

	// 지형·건물·벽(WorldStatic)만 본다 — 캐릭터·몬스터 몸은 이름표를 가리지 않는다
	FCollisionQueryParams Params(SCENE_QUERY_STAT(NameplateOcclusion), false, GetOwner());
	return World->LineTraceTestByObjectType(Camera->GetCameraLocation(), GetComponentLocation(),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}
