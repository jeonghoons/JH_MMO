#include "Animation/MonsterAnimInstance.h"
#include "Animation/BlendSpace.h"
#include "Character/NpcCharacter.h"
#include "JMLog.h"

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
	UpdateLocomotionRate();
}

void UMonsterAnimInstance::PullFromOwner()
{
	if (const ANpcCharacter* Npc = Cast<ANpcCharacter>(TryGetPawnOwner()))
		LocomotionBlendSpace = Npc->GetLocomotionBlendSpace();
}

void UMonsterAnimInstance::UpdateLocomotionRate()
{
	if (CachedBlendSpace != LocomotionBlendSpace)
	{
		CachedBlendSpace = LocomotionBlendSpace;
		TopSampleSpeed = 0.f;
		if (LocomotionBlendSpace)
			for (const FBlendSample& Sample : LocomotionBlendSpace->GetBlendSamples())
				TopSampleSpeed = FMath::Max(TopSampleSpeed, static_cast<float>(Sample.SampleValue.X));
	}

	const APawn* Owner = TryGetPawnOwner();
	const float Scale = Owner ? FMath::Max(Owner->GetActorScale3D().X, KINDA_SMALL_NUMBER) : 1.f;
	const float UnscaledSpeed = GroundSpeed / Scale;
	if (TopSampleSpeed <= 0.f)
	{
		LocomotionSpeed = UnscaledSpeed;
		LocomotionPlayRate = 1.f;
		return;
	}

	LocomotionSpeed = FMath::Min(UnscaledSpeed, TopSampleSpeed);
	LocomotionPlayRate = FMath::Max(UnscaledSpeed / TopSampleSpeed, 1.f);
	if (!bWarnedPlayRate && LocomotionPlayRate > WarnPlayRate)
	{
		bWarnedPlayRate = true;
		UE_LOG(LogJMGame, Warning, TEXT("MonsterAnim: %s plays %s at x%.2f (speed %.0f, scale %.2f, fastest sample %.0f) - add a faster gait sample"),
			*GetNameSafe(Owner), *GetNameSafe(LocomotionBlendSpace), LocomotionPlayRate, GroundSpeed, Scale, TopSampleSpeed);
	}
}
