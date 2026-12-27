#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class UFXSystemAsset;
class UFXSystemComponent;
class USceneComponent;
class UWorld;

// 이펙트 재생: Cascade(UParticleSystem)와 나이아가라(UNiagaraSystem)를 구분 없이 받는다.
// 부르는 쪽은 공용 부모(UFXSystemAsset·UFXSystemComponent)만 쓴다. 끌 때는 Deactivate()를 부른다.
namespace JMFx
{
	// 월드 한 지점에 재생하고 끝나면 스스로 사라진다.
	UFXSystemComponent* SpawnAtLocation(UWorld* World, UFXSystemAsset* Fx, const FVector& Location, const FRotator& Rotation, float Scale = 1.f);
	// 부모 컴포넌트의 원점에 붙여 재생한다. bAutoDestroy가 false면 부모 액터가 사라질 때 함께 지워진다.
	UFXSystemComponent* SpawnAttached(UFXSystemAsset* Fx, USceneComponent* Parent, EAttachLocation::Type LocationType, bool bAutoDestroy);
}
