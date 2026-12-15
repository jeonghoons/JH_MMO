#pragma once

#include "CoreMinimal.h"
#include "Animation/JMAnimInstance.h"
#include "MonsterAnimInstance.generated.h"

class UBlendSpace;

// 몬스터 공용 애님 인스턴스(GP1, D-344): 공용 템플릿 ABP_MonsterBase의 부모.
// 이동 블렌드스페이스는 몬스터마다 뼈대가 달라 MonsterTable.Locomotion에서 받는다(ANpcCharacter가 넘김).
// 템플릿 그래프 = BlendSpacePlayer(LocomotionBlendSpace, X = LocomotionSpeed, PlayRate = LocomotionPlayRate) → Slot DefaultSlot → 결과.
// 재생 배율(D-346): 블렌드스페이스 샘플은 동작별 자연 속도(크기 1·배율 1, jm_kit mn_fit_locomotion이 놓음)에 있고,
// 여기서 '실제 속도 ÷ 크기'가 가장 빠른 샘플을 넘는 만큼 재생을 빠르게 한다 — 서버 MoveSpeed·Scale이 바뀌어도 발이 미끄러지지 않는다.
UCLASS()
class JM_API UMonsterAnimInstance : public UJMAnimInstance
{
	GENERATED_BODY()
public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	// 대기·걷기·달리기를 속도로 섞는 1D 블렌드스페이스. 없으면 참조 자세로 선다.
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<UBlendSpace> LocomotionBlendSpace;

	// 블렌드스페이스 X 입력 = 크기 1 기준 속도(cm/s) = GroundSpeed ÷ 액터 크기, 가장 빠른 샘플에서 멈춘다
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float LocomotionSpeed = 0.f;

	// 블렌드스페이스 재생 배율 = 크기 1 기준 속도 ÷ 가장 빠른 샘플 속도(1 이상)
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float LocomotionPlayRate = 1.f;

	// 재생 배율이 이 값을 넘으면 한 번 경고한다 — 더 빠른 걸음 동작(구보·질주)을 블렌드스페이스에 넣을 때라는 신호
	UPROPERTY(EditDefaultsOnly, Category = "Locomotion")
	float WarnPlayRate = 3.f;

private:
	void PullFromOwner();
	void UpdateLocomotionRate();

	// 가장 빠른 샘플의 X(크기 1 기준 자연 속도) — 블렌드스페이스가 바뀔 때만 다시 찾는다
	const UBlendSpace* CachedBlendSpace = nullptr;   // 비교만 한다(수명은 LocomotionBlendSpace가 잡음)
	float TopSampleSpeed = 0.f;
	bool bWarnedPlayRate = false;
};
