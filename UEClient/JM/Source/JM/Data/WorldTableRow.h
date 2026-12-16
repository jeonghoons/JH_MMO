#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "WorldTableRow.generated.h"

// Common/DataTable/WorldTable.csv 의 한 행(레벨별 시야·부활·던전 수치). 컬럼명은 CSV 헤더와 1:1이다. RowName = 행 번호, 레벨은 MapName으로 찾는다.
// 수치의 권위는 서버다. 클라이언트는 개발 표시(ED2 ShowView — 서버 시야 원 R·R+H)에만 읽는다.
USTRUCT(BlueprintType)
struct FWorldTableRow : public FTableRowBase
{
	GENERATED_BODY()

	// 레벨 이름(= 서버 맵 리소스 이름, 클라이언트 레벨 짧은 이름)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString MapName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 CellSizeCm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 QuadSplitCount = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 QuadMinSizeCm = 0;
	// 시야 반경 R: 수평 거리가 R 이하면 서버가 보여 준다
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ViewRadiusCm = 0;
	// 히스테리시스 H: 수평 거리가 R + H를 넘어야 사라진다
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ViewHysteresisCm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ReviveDelaySec = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ReviveHpPercent = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ChannelCapacity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PortalCooldownMs = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString LevelKind;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 DungeonClearExitSec = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 AiDecisionMs = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 AggroSwitchPct = 0;
};
