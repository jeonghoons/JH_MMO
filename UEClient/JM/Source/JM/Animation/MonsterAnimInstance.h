#pragma once

#include "CoreMinimal.h"
#include "Animation/JMAnimInstance.h"
#include "MonsterAnimInstance.generated.h"

class UBlendSpace;

// 몬스터 공용 애님 인스턴스(GP1, D-344): 공용 템플릿 ABP_MonsterBase의 부모.
// 이동 블렌드스페이스는 몬스터마다 뼈대가 달라 MonsterTable.Locomotion에서 받는다(ANpcCharacter가 넘김).
// 템플릿 그래프 = BlendSpacePlayer(LocomotionBlendSpace, X = GroundSpeed) → Slot DefaultSlot → 결과.
UCLASS()
class JM_API UMonsterAnimInstance : public UJMAnimInstance
{
	GENERATED_BODY()
public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	// 대기·걷기·달리기를 속도(GroundSpeed, cm/s)로 섞는 1D 블렌드스페이스. 없으면 참조 자세로 선다.
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

private:
	void PullFromOwner();
};
