#include "UI/LoginWidget.h"
#include "JMLog.h"
#include "Components/EditableText.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/WidgetSwitcher.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Network/JMNetworkManager.h"
#include "Managers/JMDataManager.h"
#include "Protocol/JMProtocol.h"
#include "UI/JMUIManager.h"
#include "UI/UIStyle.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"

namespace
{
	// 가입 시 고를 수 있는 체형(가입 후 바꿀 수 없음). 버튼·콤보박스 순서와 같다. 서버는 MALE/FEMALE 외에는 거부한다.
	struct FHeroOption
	{
		const TCHAR* Label;
		Protocol::PlayerType Type;
	};
	const FHeroOption HeroOptions[] = {
		{ TEXT("남성"), Protocol::PLAYER_TYPE_MALE },
		{ TEXT("여성"), Protocol::PLAYER_TYPE_FEMALE },
	};

	FString GetText(const UEditableText* Edit)
	{
		return Edit ? Edit->GetText().ToString().TrimStartAndEnd() : FString();
	}
}

void ULoginWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ComboHero)
	{
		ComboHero->ClearOptions();
		for (const FHeroOption& Option : HeroOptions)
		{
			ComboHero->AddOption(Option.Label);
		}
		ComboHero->SetSelectedIndex(0);
	}

	if (BtnLogin)		BtnLogin->OnClicked.AddDynamic(this, &ULoginWidget::OnLoginButtonClicked);
	if (BtnSignUp)		BtnSignUp->OnClicked.AddDynamic(this, &ULoginWidget::OnSignUpButtonClicked);
	if (BtnGoSignUp)	BtnGoSignUp->OnClicked.AddDynamic(this, &ULoginWidget::OnGoSignUpClicked);
	if (BtnBack)		BtnBack->OnClicked.AddDynamic(this, &ULoginWidget::OnBackClicked);
	if (BtnBodyMale)	BtnBodyMale->OnClicked.AddDynamic(this, &ULoginWidget::OnBodyMaleClicked);
	if (BtnBodyFemale)	BtnBodyFemale->OnClicked.AddDynamic(this, &ULoginWidget::OnBodyFemaleClicked);
	if (BtnReconnect)	BtnReconnect->OnClicked.AddDynamic(this, &ULoginWidget::OnReconnectClicked);

	// Enter = 그 창의 확정 버튼
	for (UEditableText* Edit : { EditAccountId.Get(), EditAccountPassword.Get() })
	{
		if (Edit) Edit->OnTextCommitted.AddDynamic(this, &ULoginWidget::OnLoginTextCommitted);
	}
	for (UEditableText* Edit : { EditSignUpId.Get(), EditSignUpPassword.Get(), EditSignUpPasswordConfirm.Get() })
	{
		if (Edit) Edit->OnTextCommitted.AddDynamic(this, &ULoginWidget::OnSignUpTextCommitted);
	}
	// 글자 수 상한(SV1)
	for (UEditableText* Edit : { EditAccountId.Get(), EditSignUpId.Get() })
	{
		if (Edit) Edit->OnTextChanged.AddDynamic(this, &ULoginWidget::OnIdTextChanged);
	}
	for (UEditableText* Edit : { EditAccountPassword.Get(), EditSignUpPassword.Get(), EditSignUpPasswordConfirm.Get() })
	{
		if (Edit) Edit->OnTextChanged.AddDynamic(this, &ULoginWidget::OnPwTextChanged);
	}

	SetMode(0);
	SelectBody(0);
	LastServerState = -1;

	if (UWorld* World = GetWorld())
	{
		// 접속 상태를 주기적으로 다시 그린다. 연결됨으로 바뀌는 순간 시험용 자동 로그인을 시도한다.
		World->GetTimerManager().SetTimer(ServerStatusTimer, this, &ULoginWidget::RefreshServerStatus, FMath::Max(0.1f, ServerStatusIntervalSec), true);
		// 화면이 그려진 뒤에 포커스를 줘야 입력칸이 받는다.
		World->GetTimerManager().SetTimerForNextTick(this, &ULoginWidget::FocusFirstField);
	}
	RefreshServerStatus();
}

void ULoginWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ServerStatusTimer);
	}
	Super::NativeDestruct();
}

void ULoginWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 배경을 1 → 1 + Amount → 1로 천천히 확대·축소(코사인이라 끝에서 부드럽게 멈췄다 돌아감)
	if (ImgBackground && BackgroundZoomAmount > 0.0f && BackgroundZoomPeriodSec > 0.0f)
	{
		BackgroundTime = FMath::Fmod(BackgroundTime + InDeltaTime, BackgroundZoomPeriodSec);
		const float Phase = 0.5f - 0.5f * FMath::Cos(2.0f * PI * BackgroundTime / BackgroundZoomPeriodSec);
		const float Scale = 1.0f + BackgroundZoomAmount * Phase;
		ImgBackground->SetRenderScale(FVector2D(Scale, Scale));
	}
}

void ULoginWidget::TryTestAutoLogin()
{
#if !UE_BUILD_SHIPPING
	UJMNetworkManager* NetManager = GetConnectedNetManager();
	if (NetManager == nullptr || NetManager->bTestAutoLoginTried) return;

	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectSavedDir() / TEXT("TestLogin.txt")))) return;   // 파일이 없으면 평소대로 손으로 로그인

	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	const int32 PieIndex = GetWorld() ? FMath::Max(0, GetWorld()->GetOutermost()->GetPIEInstanceID()) : 0;
	if (!Lines.IsValidIndex(PieIndex)) return;

	FString AccountId, AccountPw;
	if (!Lines[PieIndex].TrimStartAndEnd().Split(TEXT(" "), &AccountId, &AccountPw)) return;
	AccountPw.TrimStartAndEndInline();

	NetManager->bTestAutoLoginTried = true;
	UE_LOG(LogJMUI, Log, TEXT("[Login] test auto login: %s (Saved/TestLogin.txt line %d)"), *AccountId, PieIndex + 1);
	NetManager->SendLogin(AccountId, AccountPw);
#endif
}

void ULoginWidget::OnLoginButtonClicked()
{
	UJMNetworkManager* NetManager = GetConnectedNetManager();
	if (NetManager == nullptr) return;		// 연결 전에는 버튼이 꺼져 있고, Enter로 들어와도 아무것도 하지 않는다

	const FString AccountId = GetText(EditAccountId);
	const FString AccountPw = EditAccountPassword ? EditAccountPassword->GetText().ToString() : FString();
	NetManager->SendLogin(AccountId, AccountPw);
}

void ULoginWidget::OnSignUpButtonClicked()
{
	UJMNetworkManager* NetManager = GetConnectedNetManager();
	if (NetManager == nullptr) return;		// 연결 전에는 아무것도 하지 않는다

	// 가입 창이 있으면 가입 창의 칸, 없으면(옛 배치) 로그인 칸의 값으로 가입한다.
	const bool bSignUpPanel = EditSignUpId != nullptr;
	const FString AccountId = bSignUpPanel ? GetText(EditSignUpId) : GetText(EditAccountId);
	UEditableText* PwEdit = bSignUpPanel ? EditSignUpPassword.Get() : EditAccountPassword.Get();
	const FString AccountPw = PwEdit ? PwEdit->GetText().ToString() : FString();

	UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr;
	if (AccountId.IsEmpty() || AccountPw.IsEmpty())
	{
		if (UIManager) UIManager->ShowSystemMessage(FText::FromString(TEXT("아이디와 비밀번호를 입력해 주세요.")));
		return;
	}
	if (EditSignUpPasswordConfirm && !EditSignUpPasswordConfirm->GetText().ToString().Equals(AccountPw, ESearchCase::CaseSensitive))		// FString !=는 대소문자를 무시한다
	{
		if (UIManager) UIManager->ShowSystemMessage(FText::FromString(TEXT("비밀번호 확인이 일치하지 않습니다.")));
		return;
	}
	const FString RuleError = CheckSignUpRules(AccountId, AccountPw);
	if (!RuleError.IsEmpty())
	{
		if (UIManager) UIManager->ShowSystemMessage(FText::FromString(RuleError));
		return;
	}

	PendingSignUpId = AccountId;
	NetManager->SendSignUp(AccountId, AccountPw, GetSelectedHeroType());
}

const FAccountTableRow* ULoginWidget::GetAccountRules() const
{
	const UGameInstance* GI = GetGameInstance();
	const UJMDataManager* Data = GI ? GI->GetSubsystem<UJMDataManager>() : nullptr;
	return Data ? Data->GetAccountRules() : nullptr;
}

FString ULoginWidget::CheckSignUpRules(const FString& AccountId, const FString& AccountPw) const
{
	const FAccountTableRow* Rules = GetAccountRules();
	if (Rules == nullptr) return FString();		// 표가 없으면 서버 판정에 맡긴다

	// 서버 AccountRules와 같은 규칙: 아이디는 영문·숫자·밑줄, 비밀번호는 출력 가능한 ASCII(0x20~0x7E)
	bool bIdOk = AccountId.Len() >= Rules->IdMinLen && AccountId.Len() <= Rules->IdMaxLen;
	for (const TCHAR C : AccountId)
	{
		bIdOk &= (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_';
	}
	if (!bIdOk)
	{
		return FString::Printf(TEXT("아이디는 영문, 숫자, 밑줄로\n%d~%d자입니다."), Rules->IdMinLen, Rules->IdMaxLen);
	}
	bool bPwOk = AccountPw.Len() >= Rules->PwMinLen && AccountPw.Len() <= Rules->PwMaxLen;
	for (const TCHAR C : AccountPw)
	{
		bPwOk &= C >= 0x20 && C <= 0x7E;
	}
	if (!bPwOk)
	{
		return FString::Printf(TEXT("비밀번호는 영문, 숫자, 기호, 공백으로\n%d~%d자입니다."), Rules->PwMinLen, Rules->PwMaxLen);
	}
	return FString();
}

void ULoginWidget::ClipEdits(std::initializer_list<UEditableText*> Edits, int32 MaxLen)
{
	if (MaxLen <= 0) return;
	for (UEditableText* Edit : Edits)
	{
		if (Edit == nullptr) continue;
		const FString Text = Edit->GetText().ToString();
		if (Text.Len() > MaxLen) Edit->SetText(FText::FromString(Text.Left(MaxLen)));		// SetText가 다시 부르지만 그때는 상한 안이라 멈춘다
	}
}

void ULoginWidget::OnIdTextChanged(const FText& Text)
{
	if (const FAccountTableRow* Rules = GetAccountRules()) ClipEdits({ EditAccountId.Get(), EditSignUpId.Get() }, Rules->IdMaxLen);
}

void ULoginWidget::OnPwTextChanged(const FText& Text)
{
	if (const FAccountTableRow* Rules = GetAccountRules())
	{
		ClipEdits({ EditAccountPassword.Get(), EditSignUpPassword.Get(), EditSignUpPasswordConfirm.Get() }, Rules->PwMaxLen);
	}
}

void ULoginWidget::OnSignUpResult(bool bSuccess)
{
	if (!bSuccess || PendingSignUpId.IsEmpty()) return;

	if (EditAccountId) EditAccountId->SetText(FText::FromString(PendingSignUpId));
	if (EditAccountPassword) EditAccountPassword->SetText(FText::GetEmpty());
	for (UEditableText* Edit : { EditSignUpId.Get(), EditSignUpPassword.Get(), EditSignUpPasswordConfirm.Get() })
	{
		if (Edit) Edit->SetText(FText::GetEmpty());
	}
	PendingSignUpId.Reset();
	SetMode(0);
	if (EditAccountPassword) EditAccountPassword->SetKeyboardFocus();
}

void ULoginWidget::OnGoSignUpClicked()
{
	SetMode(1);
	// 로그인 칸에 적어 둔 아이디가 있으면 가입 칸에 옮겨 준다.
	if (EditSignUpId && GetText(EditSignUpId).IsEmpty())
	{
		EditSignUpId->SetText(FText::FromString(GetText(EditAccountId)));
	}
	if (EditSignUpId) EditSignUpId->SetKeyboardFocus();
}

void ULoginWidget::OnBackClicked()
{
	SetMode(0);
	FocusFirstField();
}

void ULoginWidget::OnBodyMaleClicked()		{ SelectBody(0); }
void ULoginWidget::OnBodyFemaleClicked()	{ SelectBody(1); }

void ULoginWidget::OnReconnectClicked()
{
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this))
	{
		NetManager->ConnectToServer();		// 백그라운드 접속. 결과는 RefreshServerStatus가 다음 주기에 그린다
	}
	RefreshServerStatus();
}

void ULoginWidget::OnLoginTextCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter) OnLoginButtonClicked();
}

void ULoginWidget::OnSignUpTextCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter) OnSignUpButtonClicked();
}

void ULoginWidget::SetMode(int32 Mode)
{
	if (SwitchMode) SwitchMode->SetActiveWidgetIndex(Mode);
}

void ULoginWidget::SelectBody(int32 Index)
{
	SelectedBody = FMath::Clamp(Index, 0, static_cast<int32>(UE_ARRAY_COUNT(HeroOptions)) - 1);
	if (BtnBodyMale)	BtnBodyMale->SetRenderOpacity(SelectedBody == 0 ? 1.0f : BodyUnselectedOpacity);
	if (BtnBodyFemale)	BtnBodyFemale->SetRenderOpacity(SelectedBody == 1 ? 1.0f : BodyUnselectedOpacity);
}

void ULoginWidget::RefreshServerStatus()
{
	const UJMNetworkManager* NetManager = UJMNetworkManager::Get(this);
	const int32 State = NetManager == nullptr ? 0 : NetManager->IsConnected() ? 1 : NetManager->IsConnecting() ? 2 : 0;
	if (State == LastServerState) return;
	LastServerState = State;

	if (ImgServerDot)
	{
		ImgServerDot->SetColorAndOpacity(
			State == 1 ? JMUIStyle::Color(this, JMUIStyle::Token::ServerOnline, FLinearColor(0.1f, 0.8f, 0.2f))
			: State == 2 ? JMUIStyle::Color(this, JMUIStyle::Token::ServerConnecting, FLinearColor(0.95f, 0.6f, 0.1f))
			: JMUIStyle::Color(this, JMUIStyle::Token::ServerOffline, FLinearColor(0.85f, 0.15f, 0.1f)));
	}
	if (TxtServerStatus)
	{
		TxtServerStatus->SetText(FText::FromString(State == 1 ? TEXT("서버 연결됨") : State == 2 ? TEXT("서버 접속 중") : TEXT("서버 연결 안 됨")));
	}
	if (BtnReconnect)
	{
		BtnReconnect->SetVisibility(State == 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	// 연결되지 않은 동안에는 로그인·가입을 보낼 수 없다(CC2, D-326)
	if (BtnLogin)	BtnLogin->SetIsEnabled(State == 1);
	if (BtnSignUp)	BtnSignUp->SetIsEnabled(State == 1);

	if (State == 1)
	{
		TryTestAutoLogin();
	}
}

void ULoginWidget::FocusFirstField()
{
	if (EditAccountId) EditAccountId->SetKeyboardFocus();
}

UJMNetworkManager* ULoginWidget::GetConnectedNetManager() const
{
	UJMNetworkManager* NetManager = UJMNetworkManager::Get(this);
	return (NetManager && NetManager->IsConnected()) ? NetManager : nullptr;
}

int32 ULoginWidget::GetSelectedHeroType() const
{
	// 체형 버튼이 있으면 버튼, 없으면 옛 콤보박스
	const int32 Index = (BtnBodyMale || BtnBodyFemale) ? SelectedBody : (ComboHero ? ComboHero->GetSelectedIndex() : 0);
	return HeroOptions[FMath::Clamp(Index, 0, static_cast<int32>(UE_ARRAY_COUNT(HeroOptions)) - 1)].Type;
}
