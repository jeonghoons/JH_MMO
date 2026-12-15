#include "Animation/MonsterAnimInstance.h"
#include "Animation/BlendSpace.h"
#include "Character/NpcCharacter.h"

void UMonsterAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	PullFromOwner();
}

void UMonsterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	// 애님 인스턴스는 메시 교체 등으로 다시 만들어질 수 있어 매번 주인에게서 읽는다(포인터 하나라 싸다)
	PullFromOwner();
}

void UMonsterAnimInstance::PullFromOwner()
{
	if (const ANpcCharacter* Npc = Cast<ANpcCharacter>(TryGetPawnOwner()))
		LocomotionBlendSpace = Npc->GetLocomotionBlendSpace();
}
