#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_WeaponTrail.generated.h"

class UNiagaraSystem;

// 공격 몽타주의 검 궤적. 칼 밑동 소켓에 나이아가라를 붙이고, 칼끝 위치(밑동 소켓 기준)를 User.BladeTip으로 넘긴다.
// 날 길이와 방향을 소켓에서 재므로 무기·체형마다 값을 따로 두지 않는다. 구간이 끝나면 새 입자만 멈추고 남은 꼬리는 스스로 사라진다.
UCLASS(meta = (DisplayName = "Weapon Trail"))
class JM_API UAnimNotifyState_WeaponTrail : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "WeaponTrail")
	TObjectPtr<UNiagaraSystem> System;
	UPROPERTY(EditAnywhere, Category = "WeaponTrail", meta = (AnimNotifyBoneName = "true"))
	FName BottomSocket;
	UPROPERTY(EditAnywhere, Category = "WeaponTrail", meta = (AnimNotifyBoneName = "true"))
	FName TopSocket;

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override { return TEXT("WeaponTrail"); }
};
