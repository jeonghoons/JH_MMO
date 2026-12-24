#include "Game/GroundTrace.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	// 찾는 범위: 서버 위치(내비메시 — 지면보다 평균 15cm 높음) 위아래로 이만큼
	constexpr float GroundTraceUpCm = 150.f;
	constexpr float GroundTraceDownCm = 300.f;
}

bool JMGround::Trace(const AActor* Owner, const FVector& At, FHitResult& OutHit)
{
	const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (World == nullptr) return false;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(JMGroundTrace), false, Owner);
	// 오브젝트 종류로 고정 지형만 본다 — 채널(ECC_WorldStatic) 트레이스는 이 채널을 막는 캐릭터 캡슐(죽은 몬스터 포함)에도 맞아 공중에 떴다(FP1)
	return World->LineTraceSingleByObjectType(OutHit, At + FVector(0.f, 0.f, GroundTraceUpCm), At - FVector(0.f, 0.f, GroundTraceDownCm),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params);
}
