#include "UI/NameplateOverlapSubsystem.h"
#include "JMLog.h"
#include "UI/NameplateComponent.h"
#include "UI/NameplateWidget.h"
#include "UI/UIStyle.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
	struct FNameplateSlot
	{
		UNameplateComponent* Nameplate = nullptr;
		FBox2D Rect;
		double Order = 0.0;   // 작을수록 먼저 자리를 잡는다
	};
}

void UNameplateOverlapSubsystem::Register(UNameplateComponent* Nameplate)
{
	Nameplates.AddUnique(Nameplate);
}

void UNameplateOverlapSubsystem::Unregister(UNameplateComponent* Nameplate)
{
	Nameplates.RemoveSwap(Nameplate);
}

bool UNameplateOverlapSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UNameplateOverlapSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UNameplateOverlapSubsystem, STATGROUP_Tickables);
}

void UNameplateOverlapSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (Viewer == nullptr || Viewer->PlayerCameraManager == nullptr) return;
	const FVector CameraLocation = Viewer->PlayerCameraManager->GetCameraLocation();
	const float GapPx = JMUIStyle::Value(this, JMUIStyle::Token::NameOverlapGapPx, 4.f);
	const float SwitchRatio = JMUIStyle::Value(this, JMUIStyle::Token::NameOverlapSwitchRatio, 0.1f);

	TArray<FNameplateSlot> Entries;
	for (const TWeakObjectPtr<UNameplateComponent>& Weak : Nameplates)
	{
		UNameplateComponent* Nameplate = Weak.Get();
		FNameplateSlot Entry;
		if (Nameplate == nullptr || !Nameplate->IsPlateShown() || !Nameplate->GetNameRect(Viewer, Entry.Rect)) continue;
		Entry.Nameplate = Nameplate;
		Entry.Order = FVector::Dist(CameraLocation, Nameplate->GetComponentLocation());
		// 숨은 이름은 조금 더 멀고 조금 더 큰 것으로 친다 — 경계에서 두 이름이 번갈아 깜빡이지 않게
		if (Nameplate->IsOverlapped())
		{
			Entry.Order *= 1.0 + SwitchRatio;
			Entry.Rect = Entry.Rect.ExpandBy(GapPx);
		}
		Entries.Add(Entry);
	}
	Entries.Sort([](const FNameplateSlot& A, const FNameplateSlot& B) { return A.Order < B.Order; });

	// 가까운 이름부터 자리를 잡고, 이미 잡힌 자리와 겹치는 이름은 숨긴다
	TArray<const FNameplateSlot*> Placed;
	for (const FNameplateSlot& Entry : Entries)
	{
		const FNameplateSlot* const* Blocker = Placed.FindByPredicate([&Entry](const FNameplateSlot* Other) { return Entry.Rect.Intersect(Other->Rect); });
		if (Blocker == nullptr) Placed.Add(&Entry);

		const bool bOverlapped = Blocker != nullptr;
		if (Entry.Nameplate->IsOverlapped() == bOverlapped) continue;
		Entry.Nameplate->SetOverlapped(bOverlapped);
		UE_LOG(LogJMUI, Verbose, TEXT("이름 겹침: '%s' %s%s"), *Entry.Nameplate->GetPlate()->GetNameText(),
			bOverlapped ? TEXT("숨김, 앞의 이름 ") : TEXT("다시 보임"),
			bOverlapped ? *(*Blocker)->Nameplate->GetPlate()->GetNameText() : TEXT(""));
	}
}
