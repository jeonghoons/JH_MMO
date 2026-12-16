#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MonsterSkillTableRow.generated.h"

// MonsterSkillTable.Aim — 원 패턴의 지점을 고르는 방식(서버 ServerData.h의 MonsterSkillAim과 이름이 같아야 한다)
UENUM(BlueprintType)
enum class EMonsterSkillAim : uint8
{
	Target,   // 대상 발밑
	Self,     // 시전자 자리
	Spread    // 대상 + 시야 안 다른 플레이어(가까운 순)로 TargetCount개, 모자라면 대상 둘레
};

// Common/DataTable/MonsterSkillTable.csv 의 한 행(보스 전투, D-338). 컬럼명은 CSV 헤더와 1:1이다. RowName = 행 번호(서버 MonsterSkillData.id).
// 패턴 선택·조준·판정은 서버가 한다. 클라이언트는 서버 없는 보스 패턴 미리보기(ED4, ATestPlayer::TestMonster pattern)에만 읽는다.
USTRUCT(BlueprintType)
struct FMonsterSkillTableRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MonsterId = 0;
	// 이 행을 쓰는 단계(0 = 모든 단계)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Phase = 0;
	// SkillTable ID
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SkillId = 0;
	// 고를 수 있는 행들 사이의 가중치
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Weight = 1;
	// 대상과의 거리가 이 사이일 때만 고른다
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MinRangeCm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxRangeCm = 0;
	// 이 행의 재사용 대기
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 CooldownMs = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EMonsterSkillAim Aim = EMonsterSkillAim::Target;
	// Spread의 지점 수
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TargetCount = 1;
	// 연속 시전 횟수(1 = 한 번)와 앞 시전의 행동 잠금이 끝난 뒤 다음 시전까지 간격
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Repeat = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 RepeatGapMs = 0;
};
