#include "UI/WindowFrame.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "UI/JMUIManager.h"
#include "UI/UIStyle.h"

void UWindowFrame::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴·브러시(ApplyTree)

	if (TxtTitle)
	{
		FSlateFontInfo Info = TxtTitle->GetFont();
		JMUIStyle::ApplyTextStyle(this, Info, JMUIStyle::Title, JMUIStyle::Token::FontSizeTitle);
		TxtTitle->SetFont(Info);
		if (!Title.IsEmpty()) TxtTitle->SetText(Title);
	}
	if (Panel)
	{
		const float Pad = JMUIStyle::Value(this, JMUIStyle::Token::PadWindow, -1.f);
		if (Pad >= 0.f) Panel->SetPadding(FMargin(Pad));
	}
	if (USizeBox* Bar = Cast<USizeBox>(TitleBar))
	{
		const float Height = JMUIStyle::Value(this, JMUIStyle::Token::TitleBarHeight, 0.f);
		if (Height > 0.f) Bar->SetHeightOverride(Height);
	}
	if (BtnClose) BtnClose->OnClicked.AddUniqueDynamic(this, &UWindowFrame::HandleCloseClicked);
}

void UWindowFrame::NativeConstruct()
{
	Super::NativeConstruct();
	// 레벨 전환으로 창이 다시 만들어지면 옮겨 둔 자리로
	const UUserWidget* Owner = GetOwnerWindow();
	const UGameInstance* GameInstance = GetGameInstance();
	const UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
	FVector2D Saved;
	if (Owner && UIManager && UIManager->FindWindowOffset(Owner->GetClass()->GetFName(), Saved)) SetRenderTranslation(Saved);
	// 배치 전이라 여기서는 자를 수 없다 — 크기가 생긴 뒤 NativeTick이 고정한다
}

void UWindowFrame::NativeDestruct()
{
	// 끄는 중에 사라지면(로그인 화면 복귀 등) 더 저장하지 않는다
	bDragging = false;
	Super::NativeDestruct();
}

void UWindowFrame::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 창·틀 크기나 배치 기준점이 바뀌면(첫 배치·해상도 변경·내용 변화) 화면 밖으로 밀려날 수 있으므로 매 틱 범위만 본다.
	// 크기 변화만 감지하면 기준점만 움직인 경우를 놓친다. 벗어났을 때만 고정·저장하고, 캐시가 한 프레임 늦어도 다음 틱에 바로잡힌다
	if (bDragging) return;
	const FVector2D Current = GetRenderTransform().Translation;
	const FVector2D Clamped = ClampOffset(Current);
	if (!Clamped.Equals(Current, 0.1f)) ApplyOffset(Current, true);
}

void UWindowFrame::SetTitle(const FText& InTitle)
{
	Title = InTitle;
	if (TxtTitle) TxtTitle->SetText(InTitle);
}

void UWindowFrame::HandleCloseClicked()
{
	OnCloseClicked.Broadcast();
}

void UWindowFrame::CloseByButton()
{
	HandleCloseClicked();
}

UUserWidget* UWindowFrame::GetOwnerWindow() const
{
	// 틀의 Outer = 창의 WidgetTree, 그 Outer = 창 위젯
	return GetTypedOuter<UUserWidget>();
}

FReply UWindowFrame::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// 닫기 버튼은 버튼이 먼저 처리하므로 여기 오지 않는다. 제목줄 위 왼쪽 버튼만 끌기, 나머지는 그대로 흘려보낸다(지금 창 바탕과 같음)
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && TitleBar
		&& TitleBar->GetCachedGeometry().IsUnderLocation(InMouseEvent.GetScreenSpacePosition()))
	{
		bDragging = true;
		DragStartScreen = InMouseEvent.GetScreenSpacePosition();
		DragStartOffset = GetRenderTransform().Translation;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UWindowFrame::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bDragging) return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
	// 화면 픽셀 → 위젯 단위(DPI 배율)
	const float Scale = InGeometry.Scale > 0.f ? InGeometry.Scale : 1.f;
	ApplyOffset(DragStartOffset + (InMouseEvent.GetScreenSpacePosition() - DragStartScreen) / Scale, false);
	return FReply::Handled();
}

FReply UWindowFrame::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bDragging || InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
	bDragging = false;
	ApplyOffset(GetRenderTransform().Translation, true);
	return FReply::Handled().ReleaseMouseCapture();
}

void UWindowFrame::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	// 끌기만 멈추고 저장하지 않는다 — 캡처는 창이 사라지는 도중(로그인 화면 복귀로 위치를 비운 뒤)에도 잃을 수 있다.
	// 옮긴 자리는 이 위젯에 그대로 남고, 다음 끌기·고정 때 저장된다
	bDragging = false;
}

void UWindowFrame::MoveBy(FVector2D Delta)
{
	ApplyOffset(GetRenderTransform().Translation + Delta, true);
}

FVector2D UWindowFrame::ClampOffset(const FVector2D& Offset) const
{
	const UUserWidget* Owner = GetOwnerWindow();
	if (Owner == nullptr) return Offset;
	const FGeometry& OwnerGeo = Owner->GetCachedGeometry();
	const FGeometry& MyGeo = GetCachedGeometry();
	const FVector2D Area = OwnerGeo.GetLocalSize();
	const FVector2D Size = MyGeo.GetLocalSize();
	if (Area.X <= 0.f || Area.Y <= 0.f || Size.X <= 0.f || Size.Y <= 0.f) return Offset;	// 아직 배치 전
	// 옮기기 전(배치) 자리: GetAbsolutePosition은 RenderTransform을 포함하므로 배치 변환(Layout)의 위치를 쓴다
	const FVector2D Base = OwnerGeo.AbsoluteToLocal(FVector2D(MyGeo.GetAccumulatedLayoutTransform().GetTranslation()));
	const FVector2D Min = -Base;
	const FVector2D Max(FMath::Max(Min.X, Area.X - Size.X - Base.X), FMath::Max(Min.Y, Area.Y - Size.Y - Base.Y));
	return FVector2D(FMath::Clamp(Offset.X, Min.X, Max.X), FMath::Clamp(Offset.Y, Min.Y, Max.Y));
}

void UWindowFrame::ApplyOffset(const FVector2D& Offset, bool bSave)
{
	const FVector2D Clamped = ClampOffset(Offset);
	SetRenderTranslation(Clamped);
	if (!bSave) return;
	const UUserWidget* Owner = GetOwnerWindow();
	const UGameInstance* GameInstance = GetGameInstance();
	UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
	if (Owner && UIManager) UIManager->SetWindowOffset(Owner->GetClass()->GetFName(), Clamped);
}

void UWindowFrame::SetCloseVisible(bool bVisible)
{
	if (BtnClose) BtnClose->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}
