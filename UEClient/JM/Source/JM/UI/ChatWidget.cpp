#include "ChatWidget.h"
#include "UI/UIStyle.h"
#include "Components/Border.h"
#include "Components/EditableText.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Fonts/SlateFontInfo.h"
#include "Network/JMNetworkManager.h"
#include "UI/JMUIManager.h"
#include "Player/GameplayInputMode.h"
#include "Managers/JMPartyManager.h"

void UChatWidget::FocusChatInput(APlayerController* PC)
{
	if (ChatInput && PC)
	{
		// 1. 키보드 입력을 이 텍스트 박스로 가져옵니다.
		ChatInput->SetKeyboardFocus();

		// 2. 입력 모드를 UI 전용(또는 GameAndUI)으로 바꿔서 WASD로 캐릭터가 움직이지 않게 합니다.
		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(ChatInput->TakeWidget());
		PC->SetInputMode(InputMode);
		ShowCursorCentered(PC);   // 커서가 새로 나타날 때는 화면 가운데에서
	}
}

void UChatWidget::AddChatMessage(const FString& SenderName, const FString& Message)
{
	if (!ChatHistoryBox) return;

	// 맨 아래를 보고 있을 때만 새 줄을 따라 내려간다(위로 올려 읽는 중이면 그 자리를 지킨다)
	const bool bFollow = ScrollToEndFrames > 0 || ChatHistoryBox->GetScrollOffset() >= ChatHistoryBox->GetScrollOffsetOfEnd() - 1.f;

	// 오래된 줄부터 지워 기록이 끝없이 쌓이지 않게 한다.
	while (MaxHistoryLines > 0 && ChatHistoryBox->GetChildrenCount() >= MaxHistoryLines)
	{
		ChatHistoryBox->RemoveChildAt(0);
	}

	FString FormattedString = FString::Printf(TEXT("%s: %s"), *SenderName, *Message);

	UTextBlock* NewChatBlock = NewObject<UTextBlock>(ChatHistoryBox);
	if (NewChatBlock)
	{
		NewChatBlock->SetText(FText::FromString(FormattedString));
		NewChatBlock->SetAutoWrapText(true);   // 긴 경매·퀘스트 알림 끝이 잘리지 않게(U6)

		// 1. 폰트 정보 가져오기
		FSlateFontInfo FontInfo = NewChatBlock->GetFont();
		JMUIStyle::ApplyFont(this, FontInfo, JMUIStyle::Body);   // 공용 글꼴(D-270)

		// 2. 글씨 크기(토큰 FontSize_Chat)
		FontInfo.Size = FMath::RoundToInt(JMUIStyle::Value(this, JMUIStyle::Token::FontSizeChat, 18.f));

		// 3. 글씨 윤곽선(Outline) 설정
		FontInfo.OutlineSettings.OutlineSize = 1; // 윤곽선 두께 (1~2 추천)
		FontInfo.OutlineSettings.OutlineColor = FLinearColor::Black; // 윤곽선 색상

		// 4. 변경된 폰트 정보 및 글씨 색상 적용
		NewChatBlock->SetFont(FontInfo);
		// 글씨 색(UI11 채널 색): 경매·퀘스트 알림 줄은 Chat_System, 사람의 말은 Chat_Normal
		const bool bSystemLine = SenderName == TEXT("경매") || SenderName == TEXT("퀘스트");
		NewChatBlock->SetColorAndOpacity(FSlateColor(JMUIStyle::Color(this, bSystemLine ? JMUIStyle::Token::ChatSystem : JMUIStyle::Token::ChatNormal, FLinearColor::White)));

		// (선택 사항) 가독성을 극대화하기 위해 글씨 뒤에 옅은 그림자 추가
		NewChatBlock->SetShadowOffset(FVector2D(1.0f, 1.0f));
		NewChatBlock->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.8f)); // 반투명 검은색 그림자

		// 스크롤 박스에 추가 및 맨 아래로 스크롤
		ChatHistoryBox->AddChild(NewChatBlock);
		if (!bFollow) return;
		ChatHistoryBox->ScrollToEnd();
		ScrollToEndFrames = 3;   // 자동 줄바꿈은 한 프레임 늦게 폭을 받아 높이가 1~2 프레임 뒤에 늘어나므로 몇 프레임 동안 더 내린다
	}
}

void UChatWidget::OnHistoryUserScrolled(float CurrentOffset)
{
	ScrollToEndFrames = 0;   // 사용자가 스크롤하면 남은 자동 내림을 멈춘다
	// ScrollToEnd가 Slate에 걸어 둔 내림 예약도 지운다(SetScrollOffset이 예약을 해제함) — 사용자 위치가 이긴다
	if (ChatHistoryBox) ChatHistoryBox->SetScrollOffset(CurrentOffset);
}

void UChatWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ScrollToEndFrames > 0 && ChatHistoryBox)
	{
		--ScrollToEndFrames;
		ChatHistoryBox->ScrollToEnd();
	}
}

void UChatWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ChatHistoryBox) ChatHistoryBox->OnUserScrolled.AddDynamic(this, &UChatWidget::OnHistoryUserScrolled);
	// 받침(UI11): 기록·입력 묶음 뒤에 왼쪽이 진하고 오른쪽으로 옅어지는 판, 입력칸은 칸 틀로 감싼다
	if (ChatHistoryBox)
	{
		// 늘 떠 있는 판이라 반쯤만 진하게(게임 화면을 덜 가림)
		if (UBorder* Back = JMUIStyle::WrapInBorder(this, ChatHistoryBox->GetParent(), JMUIStyle::Token::FadePanel, FMargin(10.f, 8.f, 40.f, 8.f)))
		{
			// FadePanel은 오른쪽이 진한 그림 — 채팅은 글이 왼쪽이라 좌우를 뒤집어 왼쪽을 진하게
			FSlateBrush Brush;
			if (JMUIStyle::MakeBrush(this, JMUIStyle::Token::FadePanel, Brush))
			{
				Brush.Mirroring = ESlateBrushMirrorType::Horizontal;
				Back->SetBrush(Brush);
			}
			Back->SetBrushColor(FLinearColor(1.f, 1.f, 1.f, 0.6f));
		}
	}
	if (ChatInput) JMUIStyle::WrapInBorder(this, ChatInput, JMUIStyle::Token::KeyCap, FMargin(8.f, 4.f));   // 어두운 판 + 금 테두리
}

void UChatWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ChatInput)
	{
		// 텍스트 박스에서 엔터를 치거나 포커스를 잃었을 때 OnChatTextCommitted 함수가 실행되도록 연결
		ChatInput->OnTextCommitted.AddDynamic(this, &UChatWidget::OnChatTextCommitted);
	}

	// 받은 채팅·경매·퀘스트 알림 줄(CC9, D-327 — 보내는 쪽은 UJMUIManager::AddChatLine)
	if (UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr)
	{
		ChatLineHandle = UIManager->OnChatLine.AddUObject(this, &UChatWidget::AddChatMessage);
	}
}

void UChatWidget::NativeDestruct()
{
	if (UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr)
	{
		UIManager->OnChatLine.Remove(ChatLineHandle);
	}
	Super::NativeDestruct();
}

bool UChatWidget::HandleCommand(const FString& Input)
{
	// "/"로 시작하면 채팅으로 보내지 않는다(DG2). 지금 있는 명령: "/파티초대 이름"(다른 Room에 있는 사람도 됨), "/파티탈퇴".
	if (!Input.StartsWith(TEXT("/"))) return false;

	UGameInstance* GameInstance = GetGameInstance();
	UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
	UJMPartyManager* Party = GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr;

	FString Command, Argument;
	if (!Input.Split(TEXT(" "), &Command, &Argument)) Command = Input;
	Argument = Argument.TrimStartAndEnd();

	if (Command == TEXT("/파티초대"))
	{
		if (Argument.IsEmpty())
		{
			if (UIManager) UIManager->ShowSystemMessage(FText::FromString(TEXT("초대할 캐릭터 이름을 입력하세요.\n/파티초대 김모험")));
		}
		else if (Party) Party->InviteByName(Argument);
	}
	else if (Command == TEXT("/파티탈퇴"))
	{
		if (Party) Party->Leave();
	}
	else if (UIManager)
	{
		UIManager->ShowSystemMessage(FText::FromString(TEXT("알 수 없는 명령어입니다.")));
	}
	return true;
}

void UChatWidget::OnChatTextCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	// 1. 엔터키를 쳤을 때만 전송 로직 수행
	if (CommitMethod == ETextCommit::OnEnter)
	{
		const FString ChatString = Text.ToString().TrimStartAndEnd();

		// 내가 보낸 채팅도 서버가 방송한 SC_CHAT으로 기록에 표시된다.
		if (!ChatString.IsEmpty() && !HandleCommand(ChatString))
		{
			if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this))
			{
				NetManager->SendChat(ChatString);
			}
		}
		ChatInput->SetText(FText::GetEmpty());
	}

	// 2. 입력이 어떤 식으로든 종료되었다면 게임 입력으로 복귀 (if문 밖으로 분리)
	if (CommitMethod == ETextCommit::OnEnter ||
		CommitMethod == ETextCommit::OnUserMovedFocus ||
		CommitMethod == ETextCommit::OnCleared)
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();

		// 시스템 메시지 창 등이 떠 있으면 커서를 유지하도록 입력 모드는 UIManager가 정한다.
		UGameInstance* GameInstance = GetGameInstance();
		if (UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr)
		{
			UIManager->UpdateInputMode();
		}
	}
}
