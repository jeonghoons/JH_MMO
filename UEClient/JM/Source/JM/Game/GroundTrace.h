#pragma once

#include "CoreMinimal.h"

class AActor;
struct FHitResult;

namespace JMGround
{
	// 서버 좌표 위아래에서 클라이언트 지면(고정 지형·충돌 도형만 — 시체·플레이어 캡슐은 보지 않음)을 찾는다. 드랍과 몬스터 표시가 함께 쓴다.
	// 서버 z는 내비메시 높이라 비탈에서 화면 지면과 수십 cm까지 어긋난다. 못 찾으면 false — 부르는 쪽이 서버 z를 쓴다.
	bool Trace(const AActor* Owner, const FVector& At, FHitResult& OutHit);
}
