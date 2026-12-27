#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TelegraphDecal.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UFXSystemAsset;

// SC_MONSTER_ATTACK의 경고 칸(보스 전투, D-338). telegraph_ms가 0이면 경고 없는 일반 공격이다.
struct FMonsterTelegraphInfo
{
	int32 TelegraphMs = 0;
	bool bRect = false;                 // false = 원(Points마다 Radius), true = 직사각형(시전자 → DashEnd, 폭 Width)
	float Radius = 0.f;
	float Width = 0.f;
	TArray<FVector2D> Points;
	FVector2D DashEnd = FVector2D::ZeroVector;
	int32 DashMs = 0;                   // 경고가 끝난 뒤 돌진 이동 시간
};

// 바닥 경고 모양 하나(월드 좌표). 원은 HalfF = HalfS = 반지름
struct FTelegraphShape
{
	bool bRect = false;
	FVector Center = FVector::ZeroVector;   // 원 중심 / 직사각형 가운데(Z = 바닥)
	float Yaw = 0.f;
	float HalfF = 0.f;
	float HalfS = 0.f;
};

// 몬스터 경고 장판·돌진 경로 표시(보스 전투, D-338). 모양마다 바닥 데칼 하나(내 범위 표시와 같은 M_SkillIndicator 계열 머티리얼 — 모양은 파라미터로 계산)를 두고,
// FillSec 동안 안쪽이 0에서 1로 찬 뒤(판정 순간) 잠깐 보이고 사라진다. 판정은 서버가 하고 이 액터는 보이기만 한다.
UCLASS()
class JM_API ATelegraphDecal : public AActor
{
	GENERATED_BODY()
public:
	ATelegraphDecal();
	void Init(UMaterialInterface* Material, const TArray<FTelegraphShape>& Shapes, float FillSec);
	// 경고가 끝나는 순간(서버 판정 순간) 재생할 이펙트. 원은 지점마다 바닥에, 돌진은 DashSec 동안 DashOwner 발밑에 붙여 재생한다.
	// 시전자가 죽어 이 액터가 먼저 지워지면 재생하지 않는다.
	void SetImpactFx(UFXSystemAsset* Fx, float Scale, AActor* DashOwner, float DashSec);
	virtual void Tick(float DeltaTime) override;

private:
	void PlayImpactFx();

	UPROPERTY() TArray<TObjectPtr<UDecalComponent>> Decals;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Mids;
	double FillStart = 0.0;
	double FillEnd = 0.0;
	float HoldSec = 0.15f;   // 판정 순간 꽉 찬 모습을 보여 주는 시간

	UPROPERTY() TObjectPtr<UFXSystemAsset> ImpactFx;   // 없거나 이미 재생했으면 null
	TArray<FTransform> ImpactPoints;
	TWeakObjectPtr<AActor> ImpactDashOwner;
	float ImpactScale = 1.f;
	float ImpactDashSec = 0.f;
};
