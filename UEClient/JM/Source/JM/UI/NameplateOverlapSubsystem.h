#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "NameplateOverlapSubsystem.generated.h"

class UNameplateComponent;

/**
 * 화면에서 이름끼리 겹치면 카메라에 가까운 이름만 남긴다(규칙은 Docs/Design/UI.md "이름표").
 * 숨기는 것은 이름 줄뿐이다 — 퀘스트 표식과 몬스터 HP 바는 건드리지 않는다.
 * 이름표 컴포넌트가 스스로 등록하고, 게임·PIE 월드에만 만들어진다.
 */
UCLASS()
class JM_API UNameplateOverlapSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(UNameplateComponent* Nameplate);
	void Unregister(UNameplateComponent* Nameplate);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<TWeakObjectPtr<UNameplateComponent>> Nameplates;
};
