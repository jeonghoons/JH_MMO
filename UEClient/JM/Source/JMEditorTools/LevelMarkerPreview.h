#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "LevelMarkerPreview.generated.h"

class ALevelMarker;
class APlayerController;
class UCanvas;

// 레벨 마커 미리보기(ED1, 에디터 전용): 마커마다 반경 원·방향선(이 부품), 몬스터·NPC 외형(스켈레탈 메시 부품),
// 이름표·포털 연결선(에디터 뷰포트 캔버스)을 그린다. 값은 서버와 같은 표에서 읽는다 — SpawnTable.csv(직접), MonsterTable·NpcTable(DT).
// 켜고 끄기: 콘솔 변수 jm.MarkerPreview (0 끔, 1 원·선·이름표, 2 외형까지). 표를 고친 뒤 jm.MarkerPreview.Refresh로 다시 그린다.
// 부품은 모두 Transient·에디터 전용이라 레벨에 저장되지 않고, PIE·커맨드렛에서는 만들지 않는다.

// 반경 원·방향선을 그리는 부품. 원은 부품 원점(마커 위치)을 중심으로 수평으로 그린다.
UCLASS(NotBlueprintable)
class JMEDITORTOOLS_API ULevelMarkerShapeComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	ULevelMarkerShapeComponent();

	struct FCircle
	{
		float Radius = 0.f;
		FColor Color = FColor::White;
	};
	TArray<FCircle> Circles;
	// 부품 기준 선분(시작, 끝)
	TArray<TPair<FVector, FVector>> Lines;
	FColor LineColor = FColor::White;

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};

namespace LevelMarkerPreview
{
	// 마커의 미리보기 부품과 이름표 줄을 지우고 지금 표 값으로 다시 만든다(에디터 월드에서만)
	void Rebuild(ALevelMarker* Marker);
	// 미리보기 부품을 모두 지운다
	void Clear(ALevelMarker* Marker);
	// 에디터 월드의 모든 마커를 다시 만든다
	void RefreshAll();
	// UDebugDrawService "Editor" 채널 — 이름표와 포털 연결선
	void DrawCanvas(UCanvas* Canvas, APlayerController* PC);
}
