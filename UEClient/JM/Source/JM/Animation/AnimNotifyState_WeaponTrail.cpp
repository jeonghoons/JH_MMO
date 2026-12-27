#include "Animation/AnimNotifyState_WeaponTrail.h"
#include "Components/SkeletalMeshComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

void UAnimNotifyState_WeaponTrail::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (MeshComp == nullptr || System == nullptr || !MeshComp->DoesSocketExist(BottomSocket) || !MeshComp->DoesSocketExist(TopSocket)) return;

	UNiagaraComponent* Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(System, MeshComp, BottomSocket, FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
	if (Trail == nullptr) return;
	const FTransform Bottom = MeshComp->GetSocketTransform(BottomSocket);
	Trail->SetVariableVec3(TEXT("BladeTip"), Bottom.InverseTransformPosition(MeshComp->GetSocketLocation(TopSocket)));
}

void UAnimNotifyState_WeaponTrail::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (MeshComp == nullptr) return;

	// 노티파이 객체는 몽타주를 쓰는 모든 캐릭터가 함께 쓰므로 컴포넌트를 멤버에 담지 않고 이 메시에 붙은 것에서 찾는다
	// 끄는 즉시 지워지면 자식 목록이 바뀌므로 사본으로 돈다
	const TArray<TObjectPtr<USceneComponent>> Children = MeshComp->GetAttachChildren();
	for (USceneComponent* Child : Children)
	{
		UNiagaraComponent* Trail = Cast<UNiagaraComponent>(Child);
		if (Trail && Trail->GetAsset() == System && Trail->GetAttachSocketName() == BottomSocket) Trail->Deactivate();
	}
}
