#include "Player/JMPlayerController.h"
#include "Player/JMMyPlayer.h"
#include "Network/JMNetworkManager.h"
#include "UI/JMUIManager.h"
#include "UI/WidgetNames.h"
#include "Blueprint/UserWidget.h"
#include "Player/GameplayInputMode.h"
#include "UI/ChatWidget.h"
#include "Managers/JMDataManager.h"
#include "Managers/JMObjectManager.h"
#include "UI/PlayerMenuWidget.h"
#include "UI/CombatHudWidget.h"
#include "Debug/JMCheatManager.h"

AJMPlayerController::AJMPlayerController()
{
	// 개발용 콘솔 명령(CC7, D-328) — 출시 빌드에서는 엔진이 CheatManager를 만들지 않는다.
	CheatClass = UJMCheatManager::StaticClass();
}

void AJMPlayerController::BeginPlay()
{
	Super::BeginPlay();
	ApplyCombatInputMode(this);

	UJMUIManager* UIManager = GetGameInstance()->GetSubsystem<UJMUIManager>();
	if (UIManager)
	{
		// 블루프린트에서 할당해 둔 클래스들을 이름표와 함께 던져줍니다. 시작부터 보일 UI는 bStartVisible = true.
		// 크로스헤어는 화면 중앙 조준 기준이라 다른 UI보다 위(Z-Order 100)에 둡니다.
		UIManager->RegisterWidget(this, WidgetNames::Crosshair, CrosshairWidgetClass, false, 100, true);
		UIManager->RegisterWidget(this, WidgetNames::Chatting, ChatWidgetClass, false, 0, true);

		// 내 캐릭터가 스폰되면 UJMObjectManager::HandleSpawn이 닫는다.
		UIManager->SetGameplayInput(true);
		// Room 이동으로 레벨이 바뀐 것이면(던전 입장·퇴장, DG3c-2) 문구를 달리한다.
		const UJMObjectManager* ObjectManager = GetGameInstance()->GetSubsystem<UJMObjectManager>();
		const bool bRoomTravel = ObjectManager && ObjectManager->IsRoomTravelActive();
		UIManager->ShowSystemMessage(FText::FromString(bRoomTravel ? TEXT("이동 중") : TEXT("입장 중")), ESystemMessageType::Waiting);
	}

	// 영웅·스킬 에셋을 먼저 로드한 뒤 입장한다. 스폰된 캐릭터가 메시 없이(투명하게) 보이지 않게 하기 위함이다.
	TWeakObjectPtr<AJMPlayerController> WeakThis(this);
	auto SendEnterRoom = [WeakThis]()
	{
		if (UJMNetworkManager* NetManager = WeakThis.IsValid() ? UJMNetworkManager::Get(WeakThis.Get()) : nullptr)
		{
			NetManager->SendEnterRoom();
		}
	};

	if (UJMDataManager* DataManager = GetGameInstance()->GetSubsystem<UJMDataManager>())
	{
		DataManager->PreloadGameAssets(FSimpleDelegate::CreateLambda(SendEnterRoom));
	}
	else
	{
		SendEnterRoom();
	}
}

void AJMPlayerController::OnChatKeyPressed()
{
	UJMUIManager* UIManager = GetGameInstance()->GetSubsystem<UJMUIManager>();
	if (UIManager)
	{
		// 매니저에서 채팅 위젯을 꺼내온 뒤, 우리가 만든 UCChatWidget으로 형변환(Cast)합니다.
		if (UChatWidget* ChatWidget = Cast<UChatWidget>(UIManager->GetWidget(WidgetNames::Chatting)))
		{
			// 포커스를 주는 함수를 실행합니다.
			ChatWidget->FocusChatInput(this);
		}
	}
}

void AJMPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (InputComponent)
	{
		// UI6(D-274): Ctrl = 커서 모드 켜고 끄기, Left Alt를 누르는 동안 = 둘러보기, Esc = 플레이어 메뉴 닫기, 마우스 휠 = 카메라 거리
		InputComponent->BindKey(EKeys::LeftControl, IE_Pressed, this, &AJMPlayerController::OnCursorModeToggle);
		InputComponent->BindKey(EKeys::LeftAlt, IE_Pressed, this, &AJMPlayerController::OnFreeLookPressed);
		InputComponent->BindKey(EKeys::LeftAlt, IE_Released, this, &AJMPlayerController::OnFreeLookReleased);
		InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AJMPlayerController::OnEscapePressed);
		InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AJMPlayerController::OnZoomIn);
		InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AJMPlayerController::OnZoomOut);
	}
}

void AJMPlayerController::OnCursorModeToggle()
{
	if (UJMUIManager* UIManager = GetGameInstance()->GetSubsystem<UJMUIManager>())
	{
		UIManager->SetCursorMode(!UIManager->IsCursorMode());
	}
}

void AJMPlayerController::OnFreeLookPressed()
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetPawn())) MyPlayer->SetFreeLook(true);
}

void AJMPlayerController::OnFreeLookReleased()
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetPawn())) MyPlayer->SetFreeLook(false);
}

void AJMPlayerController::OnZoomIn()
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetPawn())) MyPlayer->ZoomCamera(-1);
}

void AJMPlayerController::OnZoomOut()
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetPawn())) MyPlayer->ZoomCamera(1);
}

void AJMPlayerController::OnEscapePressed()
{
	UJMUIManager* UIManager = GetGameInstance()->GetSubsystem<UJMUIManager>();
	if (UPlayerMenuWidget* Menu = UIManager ? Cast<UPlayerMenuWidget>(UIManager->GetWidget(WidgetNames::PlayerMenu)) : nullptr) Menu->Close();
	// HUD 시스템 메뉴(UI8, D-277)도 닫는다.
	if (UCombatHudWidget* Hud = UIManager ? Cast<UCombatHudWidget>(UIManager->GetWidget(WidgetNames::HUD)) : nullptr) Hud->CloseSystemMenu();
}
