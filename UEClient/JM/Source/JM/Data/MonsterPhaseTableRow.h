#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MonsterPhaseTableRow.generated.h"

// Common/DataTable/MonsterPhaseTable.csv 의 한 행(보스 전투, D-338). 컬럼명은 CSV 헤더와 1:1이다. RowName = 행 번호 = SC_BOSS_PHASE.phase_row_id.
// 단계 전환은 서버가 정하고(HP 기준), 클라이언트는 단계가 바뀌었을 때 띄울 알림 문구만 읽는다.
USTRUCT(BlueprintType)
struct FMonsterPhaseTableRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MonsterId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Phase = 1;
	// Start(1단계) · HpBelowPct(HP가 TriggerValue% 아래) — 서버 판정용
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Trigger;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TriggerValue = 0;
	// 단계에 들어설 때 바로 쓰는 스킬(SkillTable ID, 0 = 없음) — 서버 판정용
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 EnterSkillId = 0;
	// 단계에 들어설 때 화면 알림(비면 띄우지 않음)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString NoticeText;
};
