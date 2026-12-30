#include "UI/CombatHudWidget.h"
#include "UI/SkillSlotWidget.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Managers/JMDataManager.h"
#include "Managers/JMObjectManager.h"
#include "Player/JMMyPlayer.h"
#include "Managers/JMInventoryManager.h"
#include "Network/JMNetworkManager.h"
#include "Managers/JMQuestManager.h"
#include "Managers/JMAuctionManager.h"
#include "Components/Button.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/JMUIManager.h"
#include "UI/UIStyle.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"

void UCombatHudWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();	// 공용 글꼴·버튼·그림자(ApplyTree)

	// 상태 바: 틀 + 2단 채움, HP는 지연 바
	HpTrail.Attach(this, HpBar);
	JMUIStyle::StyleBar(this, MpBar);
	JMUIStyle::StyleBar(this, ExpBar);

	// 퀘스트 추적기: 오른쪽이 어둡고 왼쪽으로 사라지는 받침
	TrackerBg = JMUIStyle::WrapInBorder(this, TxtQuestTracker, JMUIStyle::Token::FadePanel, FMargin(48.f, 8.f, 14.f, 10.f));

	// 상호작용 안내: [키 상자 F] + 글 — 안내 문구 앞의 "[F] "는 SetInteractPrompt가 떼어 키 상자에 넣는다
	if (TxtInteract && WidgetTree)
	{
		UHorizontalBox* Box = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (JMUIStyle::ReplaceInParent(TxtInteract, Box))
		{
			FSlateBrush KeyBrush;
			if (JMUIStyle::MakeBrush(this, JMUIStyle::Token::KeyCap, KeyBrush))
			{
				UBorder* KeyCap = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
				KeyCap->SetBrush(KeyBrush);
				KeyCap->SetPadding(FMargin(9.f, 3.f, 9.f, 5.f));
				KeyCap->SetHorizontalAlignment(HAlign_Center);
				TxtInteractKey = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
				FSlateFontInfo Info = TxtInteract->GetFont();
				JMUIStyle::ApplyFont(this, Info, JMUIStyle::Body);
				TxtInteractKey->SetFont(Info);
				TxtInteractKey->SetColorAndOpacity(FSlateColor(JMUIStyle::Color(this, JMUIStyle::Token::TextHighlight, FLinearColor(1.f, 0.85f, 0.3f))));
				KeyCap->SetContent(TxtInteractKey);
				if (UHorizontalBoxSlot* KeySlot = Box->AddChildToHorizontalBox(KeyCap))
				{
					KeySlot->SetVerticalAlignment(VAlign_Center);
					KeySlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
				}
			}
			if (UHorizontalBoxSlot* TextSlot = Box->AddChildToHorizontalBox(TxtInteract)) TextSlot->SetVerticalAlignment(VAlign_Center);
			InteractBox = Box;
		}
	}

	// 메뉴 버튼: 글 옆에 단축키를 작게(UI8 버튼 + Docs/Client/Architecture.md "키 배치")
	AddMenuKey(BtnMenuInventory, TEXT("I"));
	AddMenuKey(BtnMenuQuest, TEXT("L"));
	AddMenuKey(BtnMenuParty, TEXT("P"));
	AddMenuKey(BtnMenuAuction, TEXT("K"));
	AddMenuKey(BtnMenuSystem, TEXT("Esc"));
}

void UCombatHudWidget::AddMenuKey(UButton* Button, const TCHAR* Key)
{
	UTextBlock* Label = Button ? Cast<UTextBlock>(Button->GetContent()) : nullptr;
	if (Label == nullptr || WidgetTree == nullptr) return;
	UHorizontalBox* Box = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Button->SetContent(Box);	// 글자는 버튼에서 빠지고 상자 안으로 옮긴다
	if (UHorizontalBoxSlot* LabelSlot = Box->AddChildToHorizontalBox(Label)) LabelSlot->SetVerticalAlignment(VAlign_Center);
	UTextBlock* KeyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	KeyText->SetText(FText::FromString(Key));
	FSlateFontInfo Info = Label->GetFont();
	JMUIStyle::ApplyTextStyle(this, Info, JMUIStyle::Body, JMUIStyle::Token::FontSizeSmall);
	KeyText->SetFont(Info);
	KeyText->SetColorAndOpacity(FSlateColor(JMUIStyle::Color(this, JMUIStyle::Token::TextMuted, FLinearColor(0.6f, 0.6f, 0.6f))));
	JMUIStyle::ApplyShadow(this, KeyText, true);
	if (UHorizontalBoxSlot* KeySlot = Box->AddChildToHorizontalBox(KeyText))
	{
		KeySlot->SetVerticalAlignment(VAlign_Center);
		KeySlot->SetPadding(FMargin(6.f, 1.f, 0.f, 0.f));
	}
}

void UCombatHudWidget::NativeConstruct()
{
	Super::NativeConstruct();

	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		SlotWidget->OnItemDropped.BindUObject(this, &UCombatHudWidget::OnSlotItemDropped);
		SlotWidget->OnRightClicked.BindUObject(this, &UCombatHudWidget::OnSlotRightClicked);
	}

	// 메뉴 버튼 줄·시스템 메뉴(UI8, D-277)
	if (BtnMenuInventory) BtnMenuInventory->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnMenuInventoryClicked);
	if (BtnMenuQuest) BtnMenuQuest->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnMenuQuestClicked);
	if (BtnMenuParty) BtnMenuParty->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnMenuPartyClicked);
	if (BtnMenuAuction) BtnMenuAuction->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnMenuAuctionClicked);
	if (BtnMenuSystem) BtnMenuSystem->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnMenuSystemClicked);
	if (BtnSysSettings) BtnSysSettings->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnSysSettingsClicked);
	if (BtnSysLogin) BtnSysLogin->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnSysLoginClicked);
	if (BtnSysQuit) BtnSysQuit->OnClicked.AddUniqueDynamic(this, &UCombatHudWidget::OnSysQuitClicked);
	if (SystemMenu) SystemMenu->SetVisibility(ESlateVisibility::Collapsed);
	if (UJMInventoryManager* Inventory = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMInventoryManager>() : nullptr)
	{
		InventoryChangedHandle = Inventory->OnInventoryChanged.AddUObject(this, &UCombatHudWidget::OnInventoryChanged);
	}

	UJMObjectManager* ObjectManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
	// 내 캐릭터 HUD 이벤트(CC9, D-327): 패킷 처리·시전·상호작용은 HUD를 직접 찾지 않고 이 델리게이트로 알린다.
	if (ObjectManager)
	{
		MyStatsHandle = ObjectManager->OnMyStatsChanged.AddUObject(this, &UCombatHudWidget::OnMyStatsChanged);
		MyQuickSlotsHandle = ObjectManager->OnMyQuickSlotsChanged.AddUObject(this, &UCombatHudWidget::SetQuickSlots);
		MyCooldownHandle = ObjectManager->OnMyCooldown.AddUObject(this, &UCombatHudWidget::OnMyCooldown);
		DungeonStateHandle = ObjectManager->OnDungeonStateChanged.AddUObject(this, &UCombatHudWidget::SetDungeonState);
		InteractPromptHandle = ObjectManager->OnInteractPromptChanged.AddUObject(this, &UCombatHudWidget::SetInteractPrompt);
	}
	if (ObjectManager && ObjectManager->GetMyPlayer())
	{
		AJMMyPlayer* MyPlayer = ObjectManager->GetMyPlayer();
		const Protocol::ObjectInfo& Info = MyPlayer->GetObjectInfo();
		SetIdentity(UTF8_TO_TCHAR(Info.name().c_str()), Info.level());
		SetQuickSlots(MyPlayer->GetQuickSlots(), MyPlayer->GetWeaponType());
		SetHp(Info.stat().hp(), Info.stat().max_hp());
		SetMp(Info.stat().mp(), Info.stat().max_mp());
		SetExp(Info.exp(), Info.level());
	}
	else
	{
		SetIdentity(FString(), 0);
		SetQuickSlots(TArray<FQuickSlot>(), EWeaponType::None);
		SetHp(0, 0);
		SetMp(0, 0);
		SetExp(0, 0);
	}

	// 던전 상태: 패킷은 HUD가 만들어진 뒤에 오지만, 순서가 바뀌어도 지금 값으로 시작한다.
	if (ObjectManager) SetDungeonState(ObjectManager->GetDungeonState(), ObjectManager->GetDungeonClearEndSec());
	else SetDungeonState(0, 0.0);

	// 퀘스트 추적 줄·수령함 알림(Q1, D-265·D-266 — WBP_CombatHud의 TxtQuestTracker·TxtMail)
	Notices.Reset();
	RefreshNotice();
	if (UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr)
	{
		QuestChangedHandle = Quest->OnQuestChanged.AddUObject(this, &UCombatHudWidget::RefreshQuestTracker);
	}
	if (UJMAuctionManager* Auction = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMAuctionManager>() : nullptr)
	{
		AuctionChangedHandle = Auction->OnAuctionChanged.AddUObject(this, &UCombatHudWidget::RefreshMailNotice);
	}
	RefreshQuestTracker();
	RefreshMailNotice();
}

bool UCombatHudWidget::ShowNotice(const FText& Message)
{
	if (TxtNotice == nullptr || Message.IsEmpty()) return false;
	const FString Text = Message.ToString();
	Notices.RemoveAll([&Text](const FNoticeLine& N) { return N.Text == Text; });
	// 새 알림은 아래에 붙이고, 줄 수가 넘치면 가장 오래된 것부터 뺀다.
	FNoticeLine& Line = Notices.AddDefaulted_GetRef();
	Line.Text = Text;
	Line.EndSec = FPlatformTime::Seconds() + FMath::Max(0.5f, NoticeDurationSec);
	// 알림 하나가 여러 줄일 수 있으므로(퀘스트 이름 + 문장, U6) 건수가 아니라 실제 줄 수로 자른다. 가장 새 알림은 남긴다
	auto LineCount = [](const FNoticeLine& N) { int32 C = 1; for (TCHAR Ch : N.Text) if (Ch == TEXT('\n')) ++C; return C; };
	int32 Total = 0;
	for (const FNoticeLine& N : Notices) Total += LineCount(N);
	while (Notices.Num() > 1 && Total > FMath::Max(1, NoticeMaxLines)) { Total -= LineCount(Notices[0]); Notices.RemoveAt(0); }
	RefreshNotice();
	return true;
}

void UCombatHudWidget::RefreshNotice()
{
	if (TxtNotice == nullptr) return;
	const double Now = FPlatformTime::Seconds();
	Notices.RemoveAll([Now](const FNoticeLine& Line) { return Line.EndSec <= Now; });
	if (Notices.Num() == 0)
	{
		TxtNotice->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	FString Text;
	for (const FNoticeLine& Line : Notices)
	{
		if (!Text.IsEmpty()) Text += TEXT("\n");
		Text += Line.Text;
	}
	TxtNotice->SetText(FText::FromString(Text));
	// 마지막 0.5초는 흐려진다(가장 새 알림 기준 — 남은 줄이 함께 사라진다)
	const double Remain = Notices.Last().EndSec - Now;
	TxtNotice->SetRenderOpacity(static_cast<float>(FMath::Clamp(Remain / 0.5, 0.0, 1.0)));
	TxtNotice->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UCombatHudWidget::RefreshQuestTracker()
{
	if (TxtQuestTracker == nullptr) return;
	const UGameInstance* GameInstance = GetGameInstance();
	const UJMQuestManager* Quest = GameInstance ? GameInstance->GetSubsystem<UJMQuestManager>() : nullptr;
	const UJMDataManager* DataManager = GameInstance ? GameInstance->GetSubsystem<UJMDataManager>() : nullptr;
	FString Text;
	if (Quest && DataManager)
	{
		for (const int32 QuestId : Quest->GetActiveQuestIds())
		{
			const FQuestTableRow* Row = DataManager->FindQuest(QuestId);
			if (Row == nullptr) continue;
			if (!Text.IsEmpty()) Text += TEXT("\n");
			Text += Quest->IsReadyToComplete(QuestId)
				? FString::Printf(TEXT("%s  완료 가능"), *Row->DisplayName)
				: FString::Printf(TEXT("%s  %d/%d"), *Row->DisplayName, Quest->GetProgress(QuestId), Row->Count);
		}
	}
	if (!Text.IsEmpty()) Text = FString(TEXT("퀘스트\n")) + Text;
	TxtQuestTracker->SetText(FText::FromString(Text));
	UWidget* Shown = TrackerBg ? static_cast<UWidget*>(TrackerBg) : static_cast<UWidget*>(TxtQuestTracker);
	Shown->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UCombatHudWidget::RefreshMailNotice()
{
	if (TxtMail == nullptr) return;
	const UJMAuctionManager* Auction = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMAuctionManager>() : nullptr;
	const bool bShow = Auction && Auction->HasMailNotice();
	TxtMail->SetText(FText::FromString(TEXT("경매장 수령함을 확인하세요.")));
	TxtMail->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UCombatHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	HpTrail.Tick(InDeltaTime);
	// 클리어 뒤 남은 시간만 시간이 흐르면 바뀐다.
	if (DungeonStateValue == Protocol::DUNGEON_STATE_CLEARED) RefreshDungeonText();
	// 알림 줄은 떠 있는 동안만 시간에 따라 흐려지고 사라진다.
	if (Notices.Num() > 0) RefreshNotice();
	// 커서가 사라지면(Ctrl로 커서 모드 끔) 누를 수 없으니 시스템 메뉴를 닫는다.
	if (SystemMenu && SystemMenu->GetVisibility() != ESlateVisibility::Collapsed)
	{
		const UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr;
		if (UIManager && !UIManager->IsCursorShown()) CloseSystemMenu();
	}
}

namespace
{
	AJMMyPlayer* FindMyPlayer(const UUserWidget* Widget)
	{
		const UJMObjectManager* ObjectManager = Widget->GetGameInstance() ? Widget->GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
		return ObjectManager ? ObjectManager->GetMyPlayer() : nullptr;
	}
}

bool UCombatHudWidget::CloseSystemMenu()
{
	if (SystemMenu == nullptr || SystemMenu->GetVisibility() == ESlateVisibility::Collapsed) return false;
	SystemMenu->SetVisibility(ESlateVisibility::Collapsed);
	return true;
}

void UCombatHudWidget::OnMenuInventoryClicked()
{
	CloseSystemMenu();
	if (AJMMyPlayer* MyPlayer = FindMyPlayer(this)) MyPlayer->ToggleInventoryWindow();
}

void UCombatHudWidget::OnMenuQuestClicked()
{
	CloseSystemMenu();
	if (AJMMyPlayer* MyPlayer = FindMyPlayer(this)) MyPlayer->ToggleQuestWindow();
}

void UCombatHudWidget::OnMenuPartyClicked()
{
	CloseSystemMenu();
	if (AJMMyPlayer* MyPlayer = FindMyPlayer(this)) MyPlayer->TogglePartyWindow();
}

void UCombatHudWidget::OnMenuAuctionClicked()
{
	CloseSystemMenu();
	if (AJMMyPlayer* MyPlayer = FindMyPlayer(this)) MyPlayer->ToggleAuctionWindow();
}

void UCombatHudWidget::OnMenuSystemClicked()
{
	if (SystemMenu == nullptr) return;
	if (!CloseSystemMenu()) SystemMenu->SetVisibility(ESlateVisibility::Visible);
}

void UCombatHudWidget::OnSysSettingsClicked()
{
	CloseSystemMenu();
	if (UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr)
		UIManager->ShowNotice(FText::FromString(TEXT("설정은 준비 중입니다.")));
}

void UCombatHudWidget::OnSysLoginClicked()
{
	CloseSystemMenu();
	// 접속을 끊으면 서버가 로그아웃 처리를 한다(연결 끊김과 같은 경로). 확인 메시지는 띄우지 않는다.
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this)) NetManager->ReturnToLogin(FText::GetEmpty());
}

void UCombatHudWidget::OnSysQuitClicked()
{
	CloseSystemMenu();
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

void UCombatHudWidget::SetDungeonState(int32 State, double ClearEndSec)
{
	DungeonStateValue = State;
	DungeonClearEndSec = ClearEndSec;
	ShownDungeonSec = -1;
	RefreshDungeonText();
}

void UCombatHudWidget::RefreshDungeonText()
{
	if (TxtDungeon == nullptr) return;

	if (DungeonStateValue == Protocol::DUNGEON_STATE_CLEARED)
	{
		const int32 Remain = FMath::Max(FMath::CeilToInt32(DungeonClearEndSec - FPlatformTime::Seconds()), 0);
		if (Remain == ShownDungeonSec) return;
		ShownDungeonSec = Remain;
		TxtDungeon->SetText(FText::FromString(FString::Printf(TEXT("던전 클리어\n%d초 후 마을로 이동합니다."), Remain)));
		TxtDungeon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else if (DungeonStateValue == Protocol::DUNGEON_STATE_IN_PROGRESS)
	{
		TxtDungeon->SetText(FText::FromString(TEXT("던전 진행 중")));
		TxtDungeon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		TxtDungeon->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UCombatHudWidget::NativeDestruct()
{
	if (UJMInventoryManager* Inventory = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMInventoryManager>() : nullptr)
	{
		Inventory->OnInventoryChanged.Remove(InventoryChangedHandle);
	}
	if (UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr)
	{
		Quest->OnQuestChanged.Remove(QuestChangedHandle);
	}
	if (UJMAuctionManager* Auction = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMAuctionManager>() : nullptr)
	{
		Auction->OnAuctionChanged.Remove(AuctionChangedHandle);
	}
	if (UJMObjectManager* ObjectManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr)
	{
		ObjectManager->OnMyStatsChanged.Remove(MyStatsHandle);
		ObjectManager->OnMyQuickSlotsChanged.Remove(MyQuickSlotsHandle);
		ObjectManager->OnMyCooldown.Remove(MyCooldownHandle);
		ObjectManager->OnDungeonStateChanged.Remove(DungeonStateHandle);
		ObjectManager->OnInteractPromptChanged.Remove(InteractPromptHandle);
	}
	Super::NativeDestruct();
}

void UCombatHudWidget::OnMyStatsChanged(const FJMMyStats& Stats)
{
	// 보낸 항목만 반영한다(정체 → HP → MP → 경험치, 예전 호출 순서)
	if (Stats.Fields & FJMMyStats::Identity) SetIdentity(Stats.Name, Stats.Level);
	if (Stats.Fields & FJMMyStats::Hp) SetHp(Stats.HpValue, Stats.MaxHp);
	if (Stats.Fields & FJMMyStats::Mp) SetMp(Stats.MpValue, Stats.MaxMp);
	if (Stats.Fields & FJMMyStats::Exp) SetExp(Stats.ExpValue, Stats.ExpLevel);
}

void UCombatHudWidget::OnMyCooldown(const FJMCooldownEvent& Event)
{
	switch (Event.Kind)
	{
	case EJMCooldownEvent::SkillStart: StartCooldown(Event.Id, Event.RemainMs); break;
	case EJMCooldownEvent::SkillRemain: SetCooldownRemain(Event.Id, Event.RemainMs, Event.TotalMs); break;
	case EJMCooldownEvent::ItemStart: StartItemCooldown(Event.Id, Event.RemainMs); break;
	case EJMCooldownEvent::ItemRemain: SetItemCooldownRemain(Event.Id, Event.RemainMs, Event.TotalMs); break;
	}
}

void UCombatHudWidget::OnInventoryChanged()
{
	UJMObjectManager* ObjectManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
	AJMMyPlayer* MyPlayer = ObjectManager ? ObjectManager->GetMyPlayer() : nullptr;
	if (MyPlayer == nullptr) return;
	MyPlayer->RebuildQuickSlots();
	SetQuickSlots(MyPlayer->GetQuickSlots(), MyPlayer->GetWeaponType());
}

void UCombatHudWidget::OnSlotItemDropped(USkillSlotWidget* SlotWidget, int32 ItemId)
{
	if (SlotWidget == nullptr || ItemId == 0) return;
	// 검증(사용할 수 있는 종류인지, 스킬이 있는 칸인지)은 서버가 하고 거부는 시스템 메시지로 온다.
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this))
	{
		NetManager->SendSetQuickSlot(SlotWidget->GetSkillSlot(), ItemId);
	}
}

void UCombatHudWidget::OnSlotRightClicked(USkillSlotWidget* SlotWidget)
{
	if (SlotWidget == nullptr) return;
	// 아이템이 든 칸만 비운다(스킬 칸·빈 칸은 그대로).
	const int32 Index = SlotWidget->GetSkillSlot() - 1;
	if (!CurrentQuickSlots.IsValidIndex(Index) || CurrentQuickSlots[Index].Kind != EQuickSlotKind::Item) return;
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this))
	{
		NetManager->SendSetQuickSlot(SlotWidget->GetSkillSlot(), 0);
	}
}

void UCombatHudWidget::StartItemCooldown(int32 ItemId, int32 CooldownMs)
{
	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		const int32 Index = SlotWidget->GetSkillSlot() - 1;
		if (!CurrentQuickSlots.IsValidIndex(Index)) continue;
		const FQuickSlot& QuickSlot = CurrentQuickSlots[Index];
		if (QuickSlot.Kind == EQuickSlotKind::Item && QuickSlot.Value == ItemId) SlotWidget->StartCooldown(CooldownMs);
	}
}

void UCombatHudWidget::SetItemCooldownRemain(int32 ItemId, int32 RemainMs, int32 TotalMs)
{
	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		const int32 Index = SlotWidget->GetSkillSlot() - 1;
		if (!CurrentQuickSlots.IsValidIndex(Index)) continue;
		const FQuickSlot& QuickSlot = CurrentQuickSlots[Index];
		if (QuickSlot.Kind == EQuickSlotKind::Item && QuickSlot.Value == ItemId) SlotWidget->SetCooldownRemain(RemainMs, TotalMs);
	}
}

void UCombatHudWidget::SetInteractPrompt(const FText& Prompt)
{
	if (TxtInteract == nullptr) return;
	// "[F] 경매장: 이름" → 키 상자 "F" + "경매장: 이름"(키 상자가 있을 때만 뗀다)
	FString Text = Prompt.ToString();
	FString Key;
	if (TxtInteractKey && Text.StartsWith(TEXT("[")))
	{
		const int32 Close = Text.Find(TEXT("]"));
		if (Close > 1)
		{
			Key = Text.Mid(1, Close - 1);
			Text = Text.Mid(Close + 1).TrimStart();
		}
	}
	if (TxtInteractKey)
	{
		TxtInteractKey->SetText(FText::FromString(Key));
		if (UWidget* KeyCap = TxtInteractKey->GetParent()) KeyCap->SetVisibility(Key.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	TxtInteract->SetText(FText::FromString(Text));
	UWidget* Shown = InteractBox ? InteractBox.Get() : static_cast<UWidget*>(TxtInteract);
	Shown->SetVisibility(Prompt.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UCombatHudWidget::SetHp(int32 Hp, int32 MaxHp)
{
	Hp = FMath::Max(Hp, 0);
	HpTrail.SetPercent(MaxHp > 0 ? static_cast<float>(Hp) / MaxHp : 0.f);
	if (TxtHp) TxtHp->SetText(FText::FromString(FString::Printf(TEXT("%s / %s"), *JMUIStyle::GoldText(Hp), *JMUIStyle::GoldText(MaxHp))));
}

void UCombatHudWidget::SetIdentity(const FString& Name, int32 Level)
{
	if (TxtName) TxtName->SetText(FText::FromString(Name));
	if (TxtLevel) TxtLevel->SetText(Level > 0 ? FText::FromString(FString::Printf(TEXT("Lv.%d"), Level)) : FText::GetEmpty());
}

void UCombatHudWidget::SetMp(int32 Mp, int32 MaxMp)
{
	Mp = FMath::Max(Mp, 0);
	if (MpBar) MpBar->SetPercent(MaxMp > 0 ? static_cast<float>(Mp) / MaxMp : 0.f);
	if (TxtMp) TxtMp->SetText(FText::FromString(FString::Printf(TEXT("%s / %s"), *JMUIStyle::GoldText(Mp), *JMUIStyle::GoldText(MaxMp))));
}

void UCombatHudWidget::SetExp(int64 Exp, int32 Level)
{
	if (Level <= 0)
	{
		if (ExpBar) ExpBar->SetPercent(0.f);
		if (TxtExp) TxtExp->SetText(FText::GetEmpty());
		return;
	}

	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const int64 ExpToNext = DataManager ? DataManager->GetExpToNext(Level) : 0;
	if (ExpToNext <= 0)
	{
		// 최대 레벨(서버는 exp 0을 보냄)
		if (ExpBar) ExpBar->SetPercent(1.f);
		if (TxtExp) TxtExp->SetText(FText::FromString(TEXT("MAX")));
		return;
	}

	Exp = FMath::Clamp<int64>(Exp, 0, ExpToNext);
	const float Ratio = static_cast<float>(static_cast<double>(Exp) / static_cast<double>(ExpToNext));
	if (ExpBar) ExpBar->SetPercent(Ratio);
	if (TxtExp) TxtExp->SetText(FText::FromString(FString::Printf(TEXT("%.1f%%"), Ratio * 100.f)));
}

void UCombatHudWidget::SetQuickSlots(const TArray<FQuickSlot>& QuickSlots, EWeaponType WeaponType)
{
	CurrentQuickSlots = QuickSlots;

	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const UJMInventoryManager* Inventory = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMInventoryManager>() : nullptr;
	const UJMObjectManager* ObjectManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
	const AJMMyPlayer* MyPlayer = ObjectManager ? ObjectManager->GetMyPlayer() : nullptr;
	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		const int32 Index = SlotWidget->GetSkillSlot() - 1;   // 위젯의 칸 번호 1~5
		const FQuickSlot QuickSlot = CurrentQuickSlots.IsValidIndex(Index) ? CurrentQuickSlots[Index] : FQuickSlot();

		// 재사용 표시는 칸이 아니라 내용에 딸린 값이다. 내용이 바뀌면 앞 스킬·아이템의 표시가 남지 않게 지금 내용의 남은 시간으로 맞춘다
		int32 RemainMs = 0, TotalMs = 0;
		switch (QuickSlot.Kind)
		{
		case EQuickSlotKind::Skill:
		{
			const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillBySlot(WeaponType, QuickSlot.Value) : nullptr;
			SlotWidget->SetSkill(Skill);
			if (Skill) TotalMs = Skill->CooldownMs;
			if (Skill && MyPlayer) RemainMs = MyPlayer->GetSkillCooldownRemainMs(DataManager->FindSkillIdBySlot(WeaponType, QuickSlot.Value));
			break;
		}
		case EQuickSlotKind::Item:
			if (ObjectManager) RemainMs = ObjectManager->GetMyItemCooldownRemainMs(QuickSlot.Value, TotalMs);
			SlotWidget->SetItem(DataManager ? DataManager->FindItemById(QuickSlot.Value) : nullptr, Inventory ? Inventory->GetBagItemCount(QuickSlot.Value) : 0);
			break;
		default:
			SlotWidget->SetSkill(nullptr);   // 빈 칸: 아이콘 숨김, 키 글자만
			break;
		}
		SlotWidget->SetCooldownRemain(RemainMs, TotalMs);
	}
}

void UCombatHudWidget::StartCooldown(int32 SkillSlot, int32 CooldownMs)
{
	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		const int32 Index = SlotWidget->GetSkillSlot() - 1;
		if (!CurrentQuickSlots.IsValidIndex(Index)) continue;
		const FQuickSlot& QuickSlot = CurrentQuickSlots[Index];
		if (QuickSlot.Kind == EQuickSlotKind::Skill && QuickSlot.Value == SkillSlot) SlotWidget->StartCooldown(CooldownMs);
	}
}

void UCombatHudWidget::SetCooldownRemain(int32 SkillSlot, int32 RemainMs, int32 TotalMs)
{
	for (USkillSlotWidget* SlotWidget : GetSlotWidgets())
	{
		const int32 Index = SlotWidget->GetSkillSlot() - 1;
		if (!CurrentQuickSlots.IsValidIndex(Index)) continue;
		const FQuickSlot& QuickSlot = CurrentQuickSlots[Index];
		if (QuickSlot.Kind == EQuickSlotKind::Skill && QuickSlot.Value == SkillSlot) SlotWidget->SetCooldownRemain(RemainMs, TotalMs);
	}
}

TArray<USkillSlotWidget*, TInlineAllocator<5>> UCombatHudWidget::GetSlotWidgets() const
{
	TArray<USkillSlotWidget*, TInlineAllocator<5>> SlotWidgets;
	for (USkillSlotWidget* SlotWidget : { Slot1.Get(), Slot2.Get(), Slot3.Get(), Slot4.Get(), Slot5.Get() })
	{
		if (SlotWidget) SlotWidgets.Add(SlotWidget);
	}
	return SlotWidgets;
}
