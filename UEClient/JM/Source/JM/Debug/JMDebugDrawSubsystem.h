#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "JMDebugDrawSubsystem.generated.h"

/**
 * 개발 표시(ED2): 서버 시야와 몬스터 AI 반경을 PIE 화면에 그린다. 켜고 끄기는 UJMCheatManager의 ShowView·ShowMonsterAi.
 * 값은 모두 표에서 읽는다 — 시야 R·H는 WorldTable(지금 레벨의 MapName 행), AI 반경은 MonsterTable. 서버 사본은 읽기만 한다.
 *  - ShowView: 내 발밑에 R 원(들어오는 거리)과 R+H 원(나가는 거리), 화면 왼쪽 위에 받은 오브젝트 수.
 *    켜져 있는 동안 캐릭터가 시야 목록에 들어오고 나갈 때 그 순간 나와의 수평 거리를 LogJMCheat에 남긴다(죽어서 사라진 것도 나감으로 찍힘).
 *  - ShowMonsterAi: 몬스터마다 어그로·무리 호출·거리 유지 원은 몬스터 자리, 배회·추격 제한 원은 처음 받은 자리(서버 홈의 추정, D-373).
 * 게임·PIE 월드에만 만들어지고, 출시 빌드에서는 그리기가 빠진다(ENABLE_DRAW_DEBUG).
 */
UCLASS()
class JM_API UJMDebugDrawSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void SetShowView(bool bShow);
	void SetShowMonsterAi(bool bShow);
	bool IsShowView() const { return bShowView; }
	bool IsShowMonsterAi() const { return bShowMonsterAi; }

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void DrawView();
	void DrawMonsterAi();

	bool bShowView = false;
	bool bShowMonsterAi = false;

	// ShowView가 켜진 동안 지난 프레임의 시야 목록(id → 마지막 자리) — 들어옴·나감 거리 로그용
	TMap<int32, FVector> LastSeen;
	bool bLastSeenValid = false;
};
