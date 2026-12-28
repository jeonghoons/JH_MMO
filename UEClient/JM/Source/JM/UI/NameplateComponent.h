#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "NameplateComponent.generated.h"

class APlayerController;
class UNameplateWidget;

// 머리 위 이름표를 붙이는 화면 공간 위젯 컴포넌트(NPC Q1 D-265, 플레이어·몬스터 UI12 D-379).
// 화면 공간이라 거리와 관계없이 같은 크기다. 숨긴 채 시작한 화면 공간 위젯 컴포넌트는 나중에 켜도 화면 층에 붙지 않으므로
// 컴포넌트는 켜 두고 위젯 자체의 표시를 바꾼다(몬스터 HP 바와 같은 방식).
// 보임 = 주인이 원함(SetWanted — 몬스터는 HP 바와 같이) && 가리지 않음. 벽·건물 뒤면 NPC·플레이어·몬스터 모두 숨긴다(D-380).
// 이름끼리 겹칠 때 어느 이름을 남길지는 UNameplateOverlapSubsystem이 정해 SetOverlapped로 알린다.
UCLASS()
class JM_API UNameplateComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	UNameplateComponent();

	UNameplateWidget* GetPlate() const;

	// 주인이 이름표를 보이고 싶은가(기본 true)
	// 다시 보이게 되는 순간 가림을 바로 검사한다(숨긴 동안의 옛 결과를 쓰지 않게)
	void SetWanted(bool bInWanted);
	// 지금 벽·건물에 가려 있는가 — 몬스터 HP 바가 같은 결과를 쓴다(D-381)
	bool IsOccluded() const { return bOccluded; }
	// 겹침을 따질 이름표인가(주인이 원하고 가리지 않음)
	bool IsPlateShown() const { return bWanted && !bOccluded; }

	// 더 가까운 이름과 겹쳐 이름 줄을 숨겼는가
	bool IsOverlapped() const { return bOverlapped; }
	void SetOverlapped(bool bInOverlapped);
	// 이름 줄이 화면에서 차지하는 네모(위젯 좌표). 카메라 뒤이거나 이름이 비었으면 false
	bool GetNameRect(APlayerController* Viewer, FBox2D& OutRect) const;

	// 가림 검사 간격
	UPROPERTY(EditAnywhere, Category = "UI")
	float OcclusionIntervalSec = 0.2f;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	bool CheckOccluded() const;

	bool bWanted = true;
	bool bOccluded = false;
	bool bOverlapped = false;
	float OcclusionTimer = 0.f;
};
