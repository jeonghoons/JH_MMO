#include "Debug/JMCheatManager.h"
#include "Debug/JMDebugDrawSubsystem.h"
#include "JMLog.h"
#include "Player/JMPlayerController.h"
#include "Player/JMMyPlayer.h"
#include "Character/JMCharacterBase.h"
#include "Network/NetMoveStats.h"
#include "Network/JMNetworkManager.h"
#include "UI/JMUIManager.h"
#include "UI/WidgetNames.h"
#include "UI/AuctionWidget.h"
#include "UI/PlayerMenuWidget.h"
#include "Managers/JMInventoryManager.h"
#include "Managers/JMObjectManager.h"
#include "Managers/JMShopManager.h"
#include "Managers/JMTradeManager.h"
#include "Managers/JMPartyManager.h"
#include "Managers/JMAuctionManager.h"
#include "Managers/JMQuestManager.h"
#include "Engine/GameInstance.h"

AJMPlayerController* UJMCheatManager::GetJMController() const
{
	return Cast<AJMPlayerController>(GetOuterAPlayerController());
}

UGameInstance* UJMCheatManager::GetGI() const
{
	const APlayerController* PC = GetOuterAPlayerController();
	return PC ? PC->GetGameInstance() : nullptr;
}

APawn* UJMCheatManager::GetMyPawn() const
{
	const APlayerController* PC = GetOuterAPlayerController();
	return PC ? PC->GetPawn() : nullptr;
}

// ---- 개발용 상점 명령(L4): 상점 창이 보내는 것과 같은 요청을 콘솔로 보낸다(마우스 없이 확인할 때). 검증은 모두 서버가 한다. ----
// Portal [id] (DG3b): id를 주면 그 포털, 생략(0)하면 범위 안의 가장 가까운 포털로 사용 요청을 보낸다.
// ---- 퀘스트 개발용 콘솔 명령(Q1): 퀘스트 창·F 키·L 키가 보내는 것과 같은 요청 ----
namespace
{
	// 시야 안의 가장 가까운 퀘스트 NPC(거리 제한 없이 고른다 — 멀면 서버가 TOO_FAR로 거부한다)
	int32 FindQuestNpc(const UGameInstance* GameInstance, const APawn* MyPawn)
	{
		const UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
		float DistSq = 0.f;
		const int32 NpcId = (ObjectManager && MyPawn) ? ObjectManager->FindNearestNpc(MyPawn->GetActorLocation(), 1000000.f, DistSq, static_cast<int32>(Protocol::NPC_KIND_QUEST)) : 0;
		if (NpcId == 0)
		{
			UE_LOG(LogJMCheat, Warning, TEXT("Quest: 시야 안에 퀘스트 NPC가 없습니다."));
		}
		else
		{
			UE_LOG(LogJMCheat, Log, TEXT("Quest: npc=%d dist=%.0fcm"), NpcId, FMath::Sqrt(DistSq));
		}
		return NpcId;
	}

	UJMQuestManager* GetQuestManager(const UGameInstance* GameInstance)
	{
		return GameInstance ? GameInstance->GetSubsystem<UJMQuestManager>() : nullptr;
	}
}

void UJMCheatManager::QuestTalk()
{
	UJMQuestManager* Quest = GetQuestManager(GetGI());
	const int32 NpcId = FindQuestNpc(GetGI(), GetMyPawn());
	if (Quest && NpcId != 0) Quest->OpenForNpc(NpcId);
}

void UJMCheatManager::QuestRequest(int32 QuestId)
{
	UJMQuestManager* Quest = GetQuestManager(GetGI());
	const int32 NpcId = FindQuestNpc(GetGI(), GetMyPawn());
	if (Quest && NpcId != 0) Quest->Request(NpcId, QuestId);
}

void UJMCheatManager::QuestLog()
{
	if (UJMQuestManager* Quest = GetQuestManager(GetGI())) Quest->OpenLog();
}

void UJMCheatManager::QuestShow()
{
	const UJMQuestManager* Quest = GetQuestManager(GetGI());
	if (Quest == nullptr) return;
	const TArray<int32> Active = Quest->GetActiveQuestIds();
	UE_LOG(LogJMCheat, Log, TEXT("QuestShow: active=%d window=%d atNpc=%d selected=%d"), Active.Num(), Quest->IsOpen() ? 1 : 0, Quest->IsAtNpc() ? 1 : 0, Quest->GetSelectedQuestId());
	for (int32 QuestId = 1; QuestId <= 20; ++QuestId)
	{
		const Protocol::QuestState State = Quest->GetState(QuestId);
		if (State == Protocol::QUEST_STATE_NONE) continue;
		UE_LOG(LogJMCheat, Log, TEXT("  quest=%d state=%d progress=%d ready=%d"), QuestId, static_cast<int32>(State), Quest->GetProgress(QuestId), Quest->IsReadyToComplete(QuestId) ? 1 : 0);
	}
}

void UJMCheatManager::QuestClose()
{
	if (UJMQuestManager* Quest = GetQuestManager(GetGI())) Quest->Close();
}

void UJMCheatManager::Portal(int32 PortalId)
{
	UGameInstance* GameInstance = GetGI();
	const UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
	const APawn* MyPawn = GetMyPawn();
	if (ObjectManager == nullptr || MyPawn == nullptr) return;

	if (PortalId == 0)
	{
		float DistSq = 0.f;
		PortalId = ObjectManager->FindNearestPortal(MyPawn->GetActorLocation(), DistSq);
		if (PortalId == 0)
		{
			UE_LOG(LogJMCheat, Warning, TEXT("Portal: 범위 안에 포털이 없습니다."));
			return;
		}
		UE_LOG(LogJMCheat, Log, TEXT("Portal: nearest id=%d dist=%.0fcm"), PortalId, FMath::Sqrt(DistSq));
	}
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(GetGI())) NetManager->SendPortal(PortalId);
}

void UJMCheatManager::ShopOpen()
{
	UGameInstance* GameInstance = GetGI();
	const UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
	UJMShopManager* Shop = GameInstance ? GameInstance->GetSubsystem<UJMShopManager>() : nullptr;
	const APawn* MyPawn = GetMyPawn();
	if (ObjectManager == nullptr || Shop == nullptr || MyPawn == nullptr) return;

	// 시야 안의 가장 가까운 NPC(거리 제한 없이 고른다 — 멀면 서버가 TOO_FAR로 거부한다).
	float DistSq = 0.f;
	const int32 NpcId = ObjectManager->FindNearestNpc(MyPawn->GetActorLocation(), 1000000.f, DistSq, static_cast<int32>(Protocol::NPC_KIND_SHOP));
	if (NpcId == 0)
	{
		UE_LOG(LogJMCheat, Warning, TEXT("ShopOpen: 시야 안에 NPC가 없습니다."));
		return;
	}
	UE_LOG(LogJMCheat, Log, TEXT("ShopOpen: npc=%d dist=%.0fcm"), NpcId, FMath::Sqrt(DistSq));
	Shop->RequestOpen(NpcId);
}

void UJMCheatManager::ShopBuy(int32 ItemId, int32 Count)
{
	UJMShopManager* Shop = GetGI() ? GetGI()->GetSubsystem<UJMShopManager>() : nullptr;
	if (Shop == nullptr) return;
	if (!Shop->IsOpen())
	{
		UE_LOG(LogJMCheat, Warning, TEXT("ShopBuy: 상점이 열려 있지 않습니다. 먼저 ShopOpen"));
		return;
	}
	UE_LOG(LogJMCheat, Log, TEXT("ShopBuy: item=%d count=%d"), ItemId, Count);
	Shop->Buy(ItemId, Count);
}

void UJMCheatManager::ShopSell(int32 ItemId, int32 Count)
{
	UGameInstance* GameInstance = GetGI();
	UJMShopManager* Shop = GameInstance ? GameInstance->GetSubsystem<UJMShopManager>() : nullptr;
	const UJMInventoryManager* Inventory = GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	if (Shop == nullptr || Inventory == nullptr) return;
	if (!Shop->IsOpen())
	{
		UE_LOG(LogJMCheat, Warning, TEXT("ShopSell: 상점이 열려 있지 않습니다. 먼저 ShopOpen"));
		return;
	}
	const int64 ItemDbId = Inventory->FindBagItemDbId(ItemId);
	if (ItemDbId == 0)
	{
		UE_LOG(LogJMCheat, Warning, TEXT("ShopSell: 인벤토리에 item=%d 이(가) 없습니다."), ItemId);
		return;
	}
	UE_LOG(LogJMCheat, Log, TEXT("ShopSell: item=%d dbId=%lld count=%d"), ItemId, ItemDbId, Count);
	// 창에서 하는 것과 같은 순서: 판매 후보로 고른 뒤 판다.
	Shop->SetSellCandidate(ItemDbId);
	Shop->SellSelected(Count);
}

void UJMCheatManager::ShopClose()
{
	if (UJMShopManager* Shop = GetGI() ? GetGI()->GetSubsystem<UJMShopManager>() : nullptr) Shop->Close();
}

// ---- 경매장 개발용 콘솔 명령(A6.3b): 경매 창이 보내는 것과 같은 요청 ----
void UJMCheatManager::AuctionOpen(int32 AtNpc)
{
	UGameInstance* GameInstance = GetGI();
	UJMAuctionManager* Auction = GameInstance ? GameInstance->GetSubsystem<UJMAuctionManager>() : nullptr;
	if (Auction == nullptr) return;
	int32 NpcId = 0;
	if (AtNpc != 0)
	{
		// 시야 안의 가장 가까운 경매 NPC(거리 제한 없이 고른다 — 멀면 서버가 TOO_FAR로 거부하고, 창은 0.1초 뒤 거리 검사로 닫힌다).
		const UJMObjectManager* ObjectManager = GameInstance->GetSubsystem<UJMObjectManager>();
		const APawn* MyPawn = GetMyPawn();
		float DistSq = 0.f;
		if (ObjectManager && MyPawn) NpcId = ObjectManager->FindNearestNpc(MyPawn->GetActorLocation(), 1000000.f, DistSq, static_cast<int32>(Protocol::NPC_KIND_AUCTION));
		if (NpcId == 0)
		{
			UE_LOG(LogJMCheat, Warning, TEXT("AuctionOpen: 시야 안에 경매 NPC가 없습니다."));
			return;
		}
		UE_LOG(LogJMCheat, Log, TEXT("AuctionOpen: npc=%d dist=%.0fcm"), NpcId, FMath::Sqrt(DistSq));
	}
	Auction->Open(NpcId);
}

void UJMCheatManager::AuctionSearch(const FString& Keyword, int32 Sort, int32 Desc)
{
	if (UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr)
	{
		const bool bSent = Auction->Search(Keyword, Sort, Desc != 0);
		UE_LOG(LogJMCheat, Log, TEXT("AuctionSearch: keyword='%s' sort=%d desc=%d sent=%d wait=%.1f"), *Keyword, Sort, Desc, bSent ? 1 : 0, Auction->SearchWaitSec());
	}
}

void UJMCheatManager::AuctionSort(int32 Sort, int32 Desc)
{
	if (UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr)
	{
		const bool bSent = Auction->Sort(Sort, Desc != 0);
		UE_LOG(LogJMCheat, Log, TEXT("AuctionSort: sort=%d desc=%d sent=%d"), Sort, Desc, bSent ? 1 : 0);
	}
}

void UJMCheatManager::AuctionPage(int32 Page)
{
	if (UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr) Auction->SetPage(Page);
}

void UJMCheatManager::AuctionMy()
{
	if (UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr) Auction->RequestMy();
}

void UJMCheatManager::AuctionRegister(int32 ItemId, int32 Count, int32 UnitPrice)
{
	UGameInstance* GameInstance = GetGI();
	UJMAuctionManager* Auction = GameInstance ? GameInstance->GetSubsystem<UJMAuctionManager>() : nullptr;
	const UJMInventoryManager* Inventory = GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	if (Auction == nullptr || Inventory == nullptr) return;
	const int64 ItemDbId = Inventory->FindBagItemDbId(ItemId);
	if (ItemDbId == 0)
	{
		UE_LOG(LogJMCheat, Warning, TEXT("AuctionRegister: 인벤토리에 item=%d 이(가) 없습니다."), ItemId);
		return;
	}
	UE_LOG(LogJMCheat, Log, TEXT("AuctionRegister: item=%d dbId=%lld count=%d unitPrice=%d"), ItemId, ItemDbId, Count, UnitPrice);
	Auction->SetRegisterCandidate(ItemDbId);
	Auction->Register(ItemDbId, Count, UnitPrice);
}

void UJMCheatManager::AuctionBuy(int32 ListingId, int32 Count)
{
	UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr;
	if (Auction == nullptr) return;
	int64 Target = ListingId;
	if (Target == 0)
	{
		// 지금 쪽에서 내 것이 아니고 끝나지 않은 첫 등록
		int32 First = 0, Num = 0;
		Auction->GetPageRange(First, Num);
		for (int32 Index = First; Index < First + Num; ++Index)
		{
			const FJMAuctionListing& Listing = Auction->GetListings()[Index];
			if (!Listing.bMine && !Listing.bClosed) { Target = Listing.ListingId; break; }
		}
	}
	UE_LOG(LogJMCheat, Log, TEXT("AuctionBuy: listing=%lld count=%d"), Target, Count);
	Auction->Buy(Target, Count);
}

void UJMCheatManager::AuctionCancel(int32 ListingId)
{
	UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr;
	if (Auction == nullptr) return;
	int64 Target = ListingId;
	if (Target == 0 && Auction->GetMyListings().Num() > 0) Target = Auction->GetMyListings()[0].ListingId;
	UE_LOG(LogJMCheat, Log, TEXT("AuctionCancel: listing=%lld"), Target);
	Auction->Cancel(Target);
}

void UJMCheatManager::MailClaim(int32 MailId)
{
	UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr;
	if (Auction == nullptr) return;
	int64 Target = MailId;
	if (Target == 0 && Auction->GetMails().Num() > 0) Target = Auction->GetMails()[0].MailId;
	UE_LOG(LogJMCheat, Log, TEXT("MailClaim: mail=%lld"), Target);
	Auction->Claim(Target);
}

void UJMCheatManager::AuctionShow()
{
	const UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr;
	const UJMInventoryManager* Inventory = GetGI() ? GetGI()->GetSubsystem<UJMInventoryManager>() : nullptr;
	if (Auction == nullptr) return;
	UE_LOG(LogJMCheat, Log, TEXT("AuctionShow: open=%d atNpc=%d gold=%lld keyword='%s' sort=%d desc=%d page=%d/%d rows=%d cache=%d total=%d waitMore=%d searchWait=%.1f canAct=%d status='%s'"),
		Auction->IsOpen() ? 1 : 0, Auction->IsAtNpc() ? 1 : 0, Inventory ? Inventory->GetGold() : 0, *Auction->GetKeyword(), Auction->GetSort(), Auction->IsSortDesc() ? 1 : 0,
		Auction->GetPage(), Auction->GetPageCount(), Auction->GetPageRows(), Auction->GetListings().Num(), Auction->GetSearchTotal(), Auction->IsWaitingMore() ? 1 : 0,
		Auction->SearchWaitSec(), Auction->CanAct() ? 1 : 0, *Auction->GetStatusText());
	int32 PageFirst = 0, PageNum = 0;
	Auction->GetPageRange(PageFirst, PageNum);
	int32 RowIndex = 0;
	for (const FJMAuctionListing& Listing : Auction->GetListings())
	{
		UE_LOG(LogJMCheat, Log, TEXT("AuctionShow: list[%d]%s listing=%lld item=%d count=%lld unit=%lld total=%lld remain=%d mine=%d closed=%d"), RowIndex,
			RowIndex >= PageFirst && RowIndex < PageFirst + PageNum ? TEXT("*") : TEXT(""), Listing.ListingId, Listing.ItemId, Listing.Count, Listing.UnitPrice, Listing.TotalPrice(),
			Listing.RemainSec, Listing.bMine ? 1 : 0, Listing.bClosed ? 1 : 0);
		++RowIndex;
	}
	for (const FJMAuctionListing& Listing : Auction->GetMyListings())
		UE_LOG(LogJMCheat, Log, TEXT("AuctionShow: my listing=%lld item=%d count=%lld unit=%lld remain=%d"), Listing.ListingId, Listing.ItemId, Listing.Count, Listing.UnitPrice, Listing.RemainSec);
	for (const FJMAuctionMail& Mail : Auction->GetMails())
		UE_LOG(LogJMCheat, Log, TEXT("AuctionShow: mail=%lld kind=%d gold=%lld item=%d count=%lld listing=%lld"), Mail.MailId, Mail.Kind, Mail.Gold, Mail.ItemId, Mail.Count, Mail.ListingId);
}

void UJMCheatManager::AuctionTab(int32 TabIndex)
{
	UJMUIManager* UIManager = GetGI() ? GetGI()->GetSubsystem<UJMUIManager>() : nullptr;
	if (UAuctionWidget* Widget = UIManager ? Cast<UAuctionWidget>(UIManager->GetWidget(WidgetNames::Auction)) : nullptr) Widget->ShowTab(TabIndex);
}

void UJMCheatManager::AuctionClose()
{
	if (UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr) Auction->Close();
}

void UJMCheatManager::Equip(int32 Part, int32 ItemId)
{
	// 요청만 보낸다. 슬롯·보유 검증과 결과(성공 방송·거부 문구)는 서버가 정한다.
	// 장착은 아이템 종류가 아니라 내 인벤토리의 아이템(item_db_id)으로 요청하므로(A3.3) 그 종류를 인벤토리에서 찾는다.
	UGameInstance* GameInstance = GetGI();
	UJMNetworkManager* NetManager = GameInstance ? GameInstance->GetSubsystem<UJMNetworkManager>() : nullptr;
	UJMInventoryManager* Inventory = GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	if (NetManager == nullptr || Inventory == nullptr) return;

	int64 ItemDbId = 0;
	if (ItemId != 0)
	{
		ItemDbId = Inventory->FindBagItemDbId(ItemId);
		if (ItemDbId == 0)
		{
			UE_LOG(LogJMCheat, Warning, TEXT("Equip: 인벤토리에 item=%d 이(가) 없습니다. 먼저 Give %d 1 로 받으세요."), ItemId, ItemId);
			return;
		}
	}
	UE_LOG(LogJMCheat, Log, TEXT("Equip: part=%d item=%d dbId=%lld"), Part, ItemId, ItemDbId);
	NetManager->SendChangeEquip(Part, ItemDbId);
}

void UJMCheatManager::Interact()
{
	// F 키와 같은 처리(A7.4 시연 자동 플레이, D-311) — 대상 선택과 요청은 AJMMyPlayer::OnInteractInput, 검증은 서버.
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn())) MyPlayer->DevInteract();
}

void UJMCheatManager::QuickSlotSet(int32 Slot, int32 ItemId)
{
	// HUD 칸에 아이템을 끌어 놓은 것과 같은 요청(UCombatHudWidget::OnSlotItemDropped). 칸 번호는 1부터, 스킬이 있는 칸은 서버가 거부한다.
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(GetGI()))
	{
		UE_LOG(LogJMCheat, Log, TEXT("QuickSlotSet: slot=%d item=%d"), Slot, ItemId);
		NetManager->SendSetQuickSlot(Slot, ItemId);
	}
}

void UJMCheatManager::QuickSlot(int32 Slot)
{
	// 숫자 키 N과 같은 처리.
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn())) MyPlayer->DevQuickSlot(Slot - 1);
}

void UJMCheatManager::TradeOffer(int32 ItemId, int32 Count)
{
	// 제시 단계에서 인벤토리 아이템을 우클릭한 것과 같은 처리(UInventoryWidget::OnSlotRightClicked → UJMTradeManager::AddItem).
	UGameInstance* GameInstance = GetGI();
	UJMInventoryManager* Inventory = GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	UJMTradeManager* Trade = GameInstance ? GameInstance->GetSubsystem<UJMTradeManager>() : nullptr;
	if (Inventory == nullptr || Trade == nullptr) return;
	const int64 ItemDbId = Inventory->FindBagItemDbId(ItemId);
	UE_LOG(LogJMCheat, Log, TEXT("TradeOffer: item=%d count=%d dbId=%lld offering=%d"), ItemId, Count, ItemDbId, Trade->IsOffering() ? 1 : 0);
	if (ItemDbId != 0) Trade->AddItem(ItemDbId, Count);
}

void UJMCheatManager::Give(int32 ItemId, int32 Count)
{
	// 요청만 보낸다. 서버가 [Debug] DevCommands를 켜지 않았으면 거부 문구가 온다.
	if (UJMNetworkManager* NetManager = GetGI() ? GetGI()->GetSubsystem<UJMNetworkManager>() : nullptr)
	{
		UE_LOG(LogJMCheat, Log, TEXT("Give: item=%d count=%d"), ItemId, Count);
		NetManager->SendDevGive(ItemId, Count);
	}
}

void UJMCheatManager::DevMonster(int32 ObjectId, int32 HpPct, int32 PatternRow)
{
	if (UJMNetworkManager* NetManager = GetGI() ? GetGI()->GetSubsystem<UJMNetworkManager>() : nullptr)
	{
		UE_LOG(LogJMCheat, Log, TEXT("DevMonster: id=%d hp=%d%% row=%d"), ObjectId, HpPct, PatternRow);
		NetManager->SendDevMonster(ObjectId, HpPct, PatternRow);
	}
}

void UJMCheatManager::NetMoveStats(int32 Reset)
{
	// 원격 플레이어 이동 표시 측정 결과(MC4.1b). 로그로만 남긴다.
	UE_LOG(LogJMCheat, Log, TEXT("%s"), *FNetMoveStats::Get().Report(Reset != 0));
}

void UJMCheatManager::CursorMode(int32 Enable)
{
	if (UJMUIManager* UIManager = GetGI()->GetSubsystem<UJMUIManager>()) UIManager->SetCursorMode(Enable != 0);
	InteractShow();
}

void UJMCheatManager::FreeLook(int32 Enable)
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn())) MyPlayer->SetFreeLook(Enable != 0);
	InteractShow();
}

namespace
{
	// 개발용 클릭 좌표: 음수면 화면 가운데
	FVector2D DevClickPos(const APlayerController* PC, float X, float Y)
	{
		if (X >= 0.f && Y >= 0.f) return FVector2D(X, Y);
		int32 ViewX = 0, ViewY = 0;
		PC->GetViewportSize(ViewX, ViewY);
		return FVector2D(ViewX * 0.5f, ViewY * 0.5f);
	}
}

void UJMCheatManager::RClick(float X, float Y)
{
	// 실제 우클릭(AJMMyPlayer::OnRightClickInput)과 같이: 커서가 보일 때만 상호작용한다.
	AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn());
	const UJMUIManager* UIManager = GetGI()->GetSubsystem<UJMUIManager>();
	if (MyPlayer == nullptr || UIManager == nullptr) return;
	if (!UIManager->IsCursorShown())
	{
		UE_LOG(LogJMCheat, Log, TEXT("RClick: cursor hidden — ignored (camera mode)"));
		return;
	}
	const FVector2D Pos = DevClickPos(GetJMController(), X, Y);
	const FPickResult Pick = MyPlayer->PickAtScreen(Pos);
	UE_LOG(LogJMCheat, Log, TEXT("RClick (%.0f, %.0f): pick kind=%d id=%d"), Pos.X, Pos.Y, static_cast<int32>(Pick.Kind), Pick.Id);
	MyPlayer->HandleCursorClick(true, Pos);
	InteractShow();
}

void UJMCheatManager::LClick(float X, float Y)
{
	AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn());
	const UJMUIManager* UIManager = GetGI()->GetSubsystem<UJMUIManager>();
	if (MyPlayer == nullptr || UIManager == nullptr) return;
	if (!UIManager->IsCursorShown())
	{
		UE_LOG(LogJMCheat, Log, TEXT("LClick: cursor hidden — this would attack (use the attack input instead)"));
		return;
	}
	MyPlayer->HandleCursorClick(false, DevClickPos(GetJMController(), X, Y));
	InteractShow();
}

void UJMCheatManager::RClickObject(int32 ObjectId, int32 bPortal)
{
	// 그 대상의 몸 가운데(포털은 지면 1m 위)를 화면에 투영한 자리를 우클릭한다.
	const UJMObjectManager* ObjectManager = GetGI()->GetSubsystem<UJMObjectManager>();
	if (ObjectManager == nullptr) return;
	FVector World = FVector::ZeroVector;
	bool bFound = false;
	if (bPortal != 0)
	{
		if (const UJMObjectManager::FPortalEntry* Portal = ObjectManager->FindPortal(ObjectId))
		{
			World = Portal->Location + FVector(0.f, 0.f, 100.f); bFound = true;
		}
	}
	else if (ObjectManager->GetNpcLocation(ObjectId, World))
	{
		bFound = true;
	}
	else if (const AJMCharacterBase* Obj = ObjectManager->FindObject(ObjectId))
	{
		World = Obj->GetActorLocation(); bFound = true;
	}
	FVector2D Screen;
	AJMPlayerController* PC = GetJMController();
	if (!bFound || PC == nullptr || !PC->ProjectWorldLocationToScreen(World, Screen, true))
	{
		UE_LOG(LogJMCheat, Warning, TEXT("RClickObject: %d (portal=%d) not found or off screen"), ObjectId, bPortal);
		return;
	}
	RClick(Screen.X, Screen.Y);
}

void UJMCheatManager::PlayerMenu(const FString& Action)
{
	UJMUIManager* UIManager = GetGI()->GetSubsystem<UJMUIManager>();
	UPlayerMenuWidget* Menu = UIManager ? Cast<UPlayerMenuWidget>(UIManager->GetWidget(WidgetNames::PlayerMenu)) : nullptr;
	if (Menu == nullptr)
	{
		UE_LOG(LogJMCheat, Warning, TEXT("PlayerMenu: widget not registered (BP_GameMode.PlayerMenuWidgetClass)"));
		return;
	}
	UE_LOG(LogJMCheat, Log, TEXT("PlayerMenu %s: target=%d"), *Action, Menu->GetTargetId());
	if (Action == TEXT("trade")) Menu->OnTradeClicked();
	else if (Action == TEXT("party")) Menu->OnPartyClicked();
	else Menu->OnCloseClicked();
}

void UJMCheatManager::InteractShow()
{
	if (const AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn()))
		UE_LOG(LogJMCheat, Log, TEXT("InteractShow: %s"), *MyPlayer->DevInteractState());
}
// ---- 개발용 파티 명령(DG2): 파티 창·플레이어 메뉴·채팅 명령이 보내는 것과 같은 요청을 콘솔로 보낸다. 검증은 모두 서버가 한다. ----
void UJMCheatManager::PartyInvite(const FString& Name)
{
	UGameInstance* GameInstance = GetGI();
	if (UJMPartyManager* Party = GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr)
	{
		Party->InviteByName(Name);
		UE_LOG(LogJMCheat, Log, TEXT("PartyInvite: %s"), *Name);
	}
}

void UJMCheatManager::PartyRespond(int32 Accept)
{
	UGameInstance* GameInstance = GetGI();
	if (UJMPartyManager* Party = GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr)
	{
		UE_LOG(LogJMCheat, Log, TEXT("PartyRespond: accept=%d hasInvite=%d"), Accept, Party->HasInvite() ? 1 : 0);
		Party->Respond(Accept != 0);
	}
}

void UJMCheatManager::PartyLeave()
{
	UGameInstance* GameInstance = GetGI();
	if (UJMPartyManager* Party = GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr)
	{
		Party->Leave();
	}
}

void UJMCheatManager::PartyShow()
{
	UGameInstance* GameInstance = GetGI();
	const UJMPartyManager* Party = GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr;
	if (Party == nullptr) return;

	FString Line = FString::Printf(TEXT("PartyShow: me=%d leader=%d members=%d invite=%s"), Party->GetMyId(), Party->GetLeaderId(), Party->GetMembers().Num(),
		Party->HasInvite() ? *Party->GetInviteFromName() : TEXT("-"));
	for (const FJMPartyMember& Member : Party->GetMembers())
	{
		Line += FString::Printf(TEXT(" [%d %s Lv.%d kind=%d]"), Member.ObjectId, *Member.Name, Member.Level, static_cast<int32>(Member.Kind));
	}
	UE_LOG(LogJMCheat, Log, TEXT("%s"), *Line);
}

void UJMCheatManager::AutoAttack(int32 Count, int32 Slot)
{
	// 근소한 거부 측정(CP1, D-213): 시전할 수 있게 되는 첫 프레임마다 시전한다.
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn()))
	{
		MyPlayer->DevAutoAttack(Count, Slot);
		UE_LOG(LogJMCheat, Log, TEXT("AutoAttack: count=%d slot=%d"), Count, Slot);
	}
}

void UJMCheatManager::AttackStats(int32 Reset)
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn()))
		UE_LOG(LogJMCheat, Log, TEXT("%s"), *MyPlayer->DevAttackStats(Reset != 0));
}

void UJMCheatManager::AimProbe(int32 Slot)
{
	if (const AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn()))
		UE_LOG(LogJMCheat, Log, TEXT("%s"), *MyPlayer->DevAimProbe(Slot));
}

void UJMCheatManager::ApproachMonster(int32 ObjectId, float DistCm, int32 Slot)
{
	if (AJMMyPlayer* MyPlayer = Cast<AJMMyPlayer>(GetMyPawn()))
	{
		MyPlayer->DevApproachMonster(ObjectId, DistCm, Slot);
		UE_LOG(LogJMCheat, Log, TEXT("ApproachMonster: id=%d dist=%.0f slot=%d"), ObjectId, DistCm, Slot);
	}
}

void UJMCheatManager::UIToggle(const FString& WidgetName)
{
	// 경매·퀘스트 창은 열림 상태를 매니저가 갖는다. 위젯만 켜면 거래·상점이 열려도 닫히지 않으므로 K·L 키와 같은 길로 여닫는다.
	const FName Name(*WidgetName);
	UJMAuctionManager* Auction = GetGI() ? GetGI()->GetSubsystem<UJMAuctionManager>() : nullptr;
	UJMQuestManager* Quest = GetGI() ? GetGI()->GetSubsystem<UJMQuestManager>() : nullptr;
	if (Name == WidgetNames::Auction && Auction)
	{
		if (Auction->IsOpen()) Auction->Close();
		else Auction->Open(0);
		UE_LOG(LogJMCheat, Log, TEXT("UIToggle: %s open=%d"), *WidgetName, Auction->IsOpen() ? 1 : 0);
		return;
	}
	if (Name == WidgetNames::Quest && Quest)
	{
		if (Quest->IsOpen()) Quest->Close();
		else Quest->OpenLog();
		UE_LOG(LogJMCheat, Log, TEXT("UIToggle: %s open=%d"), *WidgetName, Quest->IsOpen() ? 1 : 0);
		return;
	}
	if (UJMUIManager* UIManager = GetGI() ? GetGI()->GetSubsystem<UJMUIManager>() : nullptr)
	{
		UIManager->ToggleWidget(Name);
		UE_LOG(LogJMCheat, Log, TEXT("UIToggle: %s"), *WidgetName);
	}
}

// ---- 개발 표시(ED2): 서버 시야·몬스터 AI 반경. 그리기와 상태는 UJMDebugDrawSubsystem이 갖는다 ----
void UJMCheatManager::ShowView(int32 Enable)
{
	UJMDebugDrawSubsystem* Draw = GetWorld() ? GetWorld()->GetSubsystem<UJMDebugDrawSubsystem>() : nullptr;
	if (!Draw) return;
	const bool bShow = Enable < 0 ? !Draw->IsShowView() : Enable != 0;
	Draw->SetShowView(bShow);
	UE_LOG(LogJMCheat, Log, TEXT("ShowView: %d"), bShow ? 1 : 0);
}

void UJMCheatManager::ShowMonsterAi(int32 Enable)
{
	UJMDebugDrawSubsystem* Draw = GetWorld() ? GetWorld()->GetSubsystem<UJMDebugDrawSubsystem>() : nullptr;
	if (!Draw) return;
	const bool bShow = Enable < 0 ? !Draw->IsShowMonsterAi() : Enable != 0;
	Draw->SetShowMonsterAi(bShow);
	UE_LOG(LogJMCheat, Log, TEXT("ShowMonsterAi: %d"), bShow ? 1 : 0);
}
