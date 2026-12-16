#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "JMDataSettings.generated.h"

class UDataTable;

// 프로젝트 설정(Project Settings > Game > JM Data)에서 DataTable 애셋을 지정한다. 코드에 애셋 경로를 쓰지 않기 위함이다.
// 값은 Config/DefaultGame.ini 의 [/Script/JM.JMDataSettings] 에 저장된다.
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "JM Data"))
class JM_API UJMDataSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> MovementTable;

	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> SkillTable;

	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> ItemTable;

	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> BodyTable;

	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> WeaponTypeTable;

	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> MonsterTable;

	// 마을 NPC 통짜 외형(GP5, D-351). 클라이언트는 외형 열(Mesh·IdleAnim)만 읽는다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> NpcTable;

	// 레벨별 스탯·다음 레벨 경험치. 클라이언트는 HUD 경험치 바의 분모만 읽는다 (A2.3b)
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> PlayerStatTable;

	// 퀘스트 글자·목표 수(Q1). 판정·보상은 서버가 같은 CSV로 한다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> QuestTable;

	// 보스 단계(보스 전투, D-338). 클라이언트는 단계 알림 문구만 읽는다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> MonsterPhaseTable;

	// 보스 패턴 행(보스 전투, D-338). 선택·조준은 서버, 클라이언트는 서버 없는 패턴 미리보기(ED4 TestMonster pattern)만 읽는다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> MonsterSkillTable;

	// 계정 입력 규칙(SV1, D-372). 클라이언트는 입력칸 글자 수 상한과 가입 전 검사에만 쓴다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> AccountTable;

	// 레벨별 시야 수치(ED2). 수치의 권위는 서버, 클라이언트는 개발 표시(ShowView)에만 읽는다
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> WorldTable;

	// 공용 UI 스타일(글꼴 — D-270). UE 전용(서버는 읽지 않음)
	UPROPERTY(Config, EditAnywhere, Category = "DataTable")
	TSoftObjectPtr<UDataTable> UIStyleTable;
};