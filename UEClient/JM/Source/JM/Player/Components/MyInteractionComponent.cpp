#include "Player/Components/MyInteractionComponent.h"
#include "Player/Components/MyMoveSyncComponent.h"
#include "Player/Components/MyCastComponent.h"
#include "Player/JMMyPlayer.h"
#include "Data/MovementTableRow.h"
#include "Game/DropItemActor.h"
#include "Managers/JMInventoryManager.h"
#include "Managers/JMObjectManager.h"
#include "Managers/JMShopManager.h"
#include "Managers/JMAuctionManager.h"
#include "Managers/JMQuestManager.h"
#include "Network/JMNetworkManager.h"
#include "Protocol/JMProtocol.h"
#include "UI/JMUIManager.h"
#include "UI/WidgetNames.h"
#include "UI/PlayerMenuWidget.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "JMLog.h"
#include "Engine/World.h"

UMyInteractionComponent::UMyInteractionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // AJMMyPlayer::Tick이 순서대로 부른다
}

AJMMyPlayer* UMyInteractionComponent::GetMyPlayer() const
{
	return CastChecked<AJMMyPlayer>(GetOwner());
}

UJMUIManager* UMyInteractionComponent::GetUIManager() const
{
	UGameInstance* GameInstance = GetMyPlayer()->GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
}

void UMyInteractionComponent::Configure(const FMovementTableRow& Row)
{
	AutoWalkTimeoutSec = Row.AutoWalkTimeoutMs / 1000.f;
	AutoWalkStuckSec = Row.AutoWalkStuckMs / 1000.f;
	PickMaxDistCm = Row.PickMaxDistCm;
	PickScreenRadiusPx = Row.PickScreenRadiusPx;
}

void UMyInteractionComponent::TickInteraction(float DeltaTime)
{
	// 줍기 안내는 0.1초마다 맞춘다(드랍 수만큼 거리 비교).
	InteractCheckTimer -= DeltaTime;
	if (InteractCheckTimer <= 0.f)
	{
		InteractCheckTimer = 0.1f;
		UpdateInteractPrompt();
	}

	// 커서 모양(UI6): 커서가 보이는 동안 0.1초마다 마우스 아래 대상을 본다.
	CursorPickTimer -= DeltaTime;
	if (CursorPickTimer <= 0.f)
	{
		CursorPickTimer = 0.1f;
		UpdateHoverCursor();
	}

	// 직선 자동 걷기(UI6): 이동 입력을 대신 넣는다. 서버 이동 검증은 방향키 이동과 같은 경로다.
	if (IsAutoWalking()) TickAutoWalk();
}

void UMyInteractionComponent::UpdateInteractPrompt()
{
	AJMMyPlayer* Me = GetMyPlayer();
	UGameInstance* GameInstance = Me->GetGameInstance();
	if (GameInstance == nullptr) return;
	const bool bIsDead = Me->IsDeadActor();
	const FVector MyLocation = Me->GetActorLocation();

	// 줍기 거리는 서버 값(SC_INVENTORY.pickup_range_cm)이다. 사망 중에는 주울 수 없다(서버도 거부).
	// 상점 NPC(L4)도 같은 F 키다: 이용 거리(SC_INVENTORY.shop_range_cm) 안의 가장 가까운 NPC와 드랍 중 가까운 쪽 하나만 안내한다.
	ADropItemActor* Nearest = nullptr;
	int32 NearestNpcId = 0;
	const UJMObjectManager* ObjectManager = GameInstance->GetSubsystem<UJMObjectManager>();
	UJMShopManager* Shop = GameInstance->GetSubsystem<UJMShopManager>();
	if (!bIsDead)
	{
		const UJMInventoryManager* Inventory = GameInstance->GetSubsystem<UJMInventoryManager>();
		const float Range = Inventory ? static_cast<float>(Inventory->GetPickupRangeCm()) : 0.f;
		if (ObjectManager && Range > 0.f) Nearest = ObjectManager->FindNearestDrop(MyLocation, Range);

		// 경계에서 서버가 TOO_FAR로 거부하지 않게 안내는 이용 거리보다 조금 안쪽에서만 띄운다.
		const float ShopRange = Inventory ? static_cast<float>(Inventory->GetShopRangeCm()) - 30.f : 0.f;
		float NpcDistSq = 0.f;
		// 상점·경매 NPC 모두 같은 이용 거리다(D-234). 하는 일이 없는 NPC는 안내하지 않는다.
		if (ObjectManager && ShopRange > 0.f) NearestNpcId = ObjectManager->FindNearestNpc(MyLocation, ShopRange, NpcDistSq);
		if (NearestNpcId != 0 && ObjectManager->GetNpcKind(NearestNpcId) == static_cast<int32>(Protocol::NPC_KIND_NONE)) NearestNpcId = 0;
		if (NearestNpcId != 0 && Nearest != nullptr)
		{
			if (FVector::DistSquared2D(MyLocation, Nearest->GetActorLocation()) <= NpcDistSq) NearestNpcId = 0;
			else Nearest = nullptr;
		}
	}

	// 포털(L5): 드랍·NPC가 없을 때만. 반경은 서버 값(SC_PORTAL_LIST)이고 시전·이동 잠금 중에는 서버가 받지 않는다.
	int32 NearestPortalId = 0;
	int32 NearestPortalKind = 0;
	if (!bIsDead && ObjectManager && Nearest == nullptr && NearestNpcId == 0)
	{
		float PortalDistSq = 0.f;
		NearestPortalId = ObjectManager->FindNearestPortal(MyLocation, PortalDistSq, &NearestPortalKind);
	}

	// 열려 있는 상점 창: 멀어지거나 죽거나 거래가 시작되면 닫는다.
	if (Shop) Shop->UpdateFromPlayer(MyLocation, bIsDead);
	// 열려 있는 경매 창(A6.3b): 죽거나 거래·상점이 열리면, NPC 앞에서 연 것이면 멀어져도 닫는다.
	if (UJMAuctionManager* Auction = GameInstance->GetSubsystem<UJMAuctionManager>()) Auction->UpdateFromPlayer(MyLocation, bIsDead);
	// 대화 모드 퀘스트 창(Q1): 죽거나 NPC에게서 멀어지면 닫는다.
	if (UJMQuestManager* Quest = GameInstance->GetSubsystem<UJMQuestManager>()) Quest->UpdateFromPlayer(MyLocation, bIsDead);

	const bool bShown = Nearest != nullptr || NearestNpcId != 0 || NearestPortalId != 0;
	if (Nearest == InteractTarget.Get() && NearestNpcId == InteractNpcId && NearestPortalId == InteractPortalId && bInteractPromptShown == bShown) return;
	InteractTarget = Nearest;
	InteractNpcId = NearestNpcId;
	InteractPortalId = NearestPortalId;
	bInteractPromptShown = bShown;

	if (UJMObjectManager* PromptTarget = GameInstance->GetSubsystem<UJMObjectManager>())
	{
		FText Prompt;
		if (Nearest) Prompt = FText::FromString(FString::Printf(TEXT("[F] %s 줍기"), *Nearest->GetDisplayText().ToString()));
		else if (NearestNpcId != 0 && ObjectManager && ObjectManager->GetNpcKind(NearestNpcId) == static_cast<int32>(Protocol::NPC_KIND_AUCTION))
			Prompt = FText::FromString(TEXT("[F] 경매장 이용"));
		else if (NearestNpcId != 0 && ObjectManager && ObjectManager->GetNpcKind(NearestNpcId) == static_cast<int32>(Protocol::NPC_KIND_QUEST))
		{
			// 누구에게 말을 거는지 보이게(퀘스트가 "경비대장에게 돌아가세요"라고 한 이름과 맞춤). 받침에 따라 와/과
			const FString NpcName = ObjectManager->GetNpcName(NearestNpcId);
			const TCHAR Last = NpcName.IsEmpty() ? 0 : NpcName[NpcName.Len() - 1];
			const bool bBatchim = Last >= 0xAC00 && Last <= 0xD7A3 && (Last - 0xAC00) % 28 != 0;
			Prompt = FText::FromString(FString::Printf(TEXT("[F] %s%s 대화"), *NpcName, bBatchim ? TEXT("과") : TEXT("와")));
		}
		else if (NearestNpcId != 0 && ObjectManager) Prompt = FText::FromString(TEXT("[F] 상점 이용"));
		// 포털 종류(SC_PORTAL_LIST의 kind — 서버가 정함, DG3c-2): 던전 입구·출구는 문구를 따로 둔다.
		else if (NearestPortalId != 0 && NearestPortalKind == Protocol::PORTAL_KIND_DUNGEON_ENTER) Prompt = FText::FromString(TEXT("[F] 던전 입장"));
		else if (NearestPortalId != 0 && NearestPortalKind == Protocol::PORTAL_KIND_DUNGEON_EXIT) Prompt = FText::FromString(TEXT("[F] 던전 나가기"));
		else if (NearestPortalId != 0) Prompt = FText::FromString(TEXT("[F] 포털 이동"));
		PromptTarget->OnInteractPromptChanged.Broadcast(Prompt);
	}
}

void UMyInteractionComponent::Interact()
{
	AJMMyPlayer* Me = GetMyPlayer();
	if (Me->IsDeadActor()) return;
	StopAutoWalk();
	// 누르는 순간의 위치로 다시 고른다(안내는 0.1초 전 것일 수 있다). 거리·소유권·빈 칸 검증은 서버가 하고 거부는 시스템 메시지로 온다.
	UpdateInteractPrompt();
	if (InteractNpcId != 0 && InteractWithNpc(InteractNpcId)) return;
	// 포털(L5): 요청만 보낸다. 받아들여지면 같은 Room 안은 SC_TELEPORT, 다른 Room은 SC_ROOM_CHANGE가 온다.
	// 거부는 이동 거부(SC_MOVE_RESULT)만 알려 준다. 시전 중에는 서버가 응답 없이 버리므로 여기서 안내하고 보내지 않는다.
	if (InteractPortalId != 0)
	{
		if (Me->CastComp->IsCasting())
		{
			if (UJMUIManager* UIManager = GetUIManager()) UIManager->ShowSystemMessage(FText::FromString(TEXT("시전 중에는 포털을 이용할 수 없습니다.")));
			return;
		}
		if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me)) NetManager->SendPortal(InteractPortalId);
		return;
	}
	const ADropItemActor* Target = InteractTarget.Get();
	if (Target == nullptr) return;
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me))
	{
		NetManager->SendPickupItem(Target->GetObjectId());
	}
}

bool UMyInteractionComponent::InteractWithNpc(int32 NpcId, bool bToggle)
{
	UGameInstance* GameInstance = GetMyPlayer()->GetGameInstance();
	const UJMObjectManager* NpcObjects = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
	if (NpcId == 0 || NpcObjects == nullptr) return false;
	const int32 Kind = NpcObjects->GetNpcKind(NpcId);
	// 경매 NPC(A6.3b, D-234): 등록·취소·수령까지 되는 NPC 모드로 연다. 이미 NPC 모드로 열려 있으면 닫는다(K 키로 연 조회 모드면 NPC 모드로 바꾼다).
	if (Kind == static_cast<int32>(Protocol::NPC_KIND_AUCTION))
	{
		if (UJMAuctionManager* Auction = GameInstance->GetSubsystem<UJMAuctionManager>())
		{
			if (Auction->IsAtNpc()) { if (bToggle) Auction->Close(); }
			else Auction->Open(NpcId);
		}
		return true;
	}
	// 퀘스트 NPC(Q1, D-265): 대화 모드 퀘스트 창을 연다. 이미 대화 모드로 열려 있으면 닫는다(L 키로 연 목록 모드면 대화 모드로 바꾼다).
	if (Kind == static_cast<int32>(Protocol::NPC_KIND_QUEST))
	{
		if (UJMQuestManager* Quest = GameInstance->GetSubsystem<UJMQuestManager>())
		{
			if (Quest->IsAtNpc()) { if (bToggle) Quest->Close(); }
			else Quest->OpenForNpc(NpcId);
		}
		return true;
	}
	// 상점 NPC(L4): 닫혀 있으면 품목을 요청하고(SC_SHOP_OPEN이 오면 창이 뜬다), 열려 있으면 닫는다. 거리·거래 중 검증은 서버가 한다.
	if (Kind == static_cast<int32>(Protocol::NPC_KIND_SHOP))
	{
		if (UJMShopManager* Shop = GameInstance->GetSubsystem<UJMShopManager>())
		{
			if (Shop->IsOpen()) { if (bToggle) Shop->Close(); }
			else Shop->RequestOpen(NpcId);
		}
		return true;
	}
	return false;
}

void UMyInteractionComponent::ResetForRoomChange()
{
	// 자동 걷기 대상·플레이어 메뉴 대상은 옛 Room의 것이다(UI6).
	StopAutoWalk();
	ClosePlayerMenu();

	// 상호작용 대상(드랍·NPC·포털)은 옛 Room의 것이므로 지우고 안내 문구도 지운다.
	// UpdateInteractPrompt는 대상이 같으면 HUD를 고치지 않으므로 여기서 직접 비워야 한다.
	InteractTarget.Reset();
	InteractNpcId = 0;
	InteractPortalId = 0;
	bInteractPromptShown = false;
	InteractCheckTimer = 0.f;
	UGameInstance* GameInstance = GetMyPlayer()->GetGameInstance();
	if (UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr)
		ObjectManager->OnInteractPromptChanged.Broadcast(FText::GetEmpty());
}

// ---- 커서 모드 상호작용(UI6, D-274) ----

FPickResult UMyInteractionComponent::PickAtScreen(const FVector2D& ScreenPos) const
{
	FPickResult Best;
	const AJMMyPlayer* Me = GetMyPlayer();
	const APlayerController* PC = Cast<APlayerController>(Me->GetController());
	const UGameInstance* GameInstance = Me->GetGameInstance();
	const UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
	if (PC == nullptr || ObjectManager == nullptr) return Best;

	// 허용 화면 거리는 세로 1080 기준 값을 지금 뷰포트 높이에 비례시킨다.
	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);
	const float AllowPx = PickScreenRadiusPx * (ViewY > 0 ? ViewY / 1080.f : 1.f);
	float BestDist = TNumericLimits<float>::Max();
	const FVector MyLocation = Me->GetActorLocation();
	const float MaxDistSq = FMath::Square(PickMaxDistCm);
	const FVector Cursor(ScreenPos.X, ScreenPos.Y, 0.f);
	FVector CamLoc;
	FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector CamRight = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);

	// 몸(발~머리)을 화면에 투영한 선분과 커서의 거리. 키가 큰 대상도 몸 어디를 눌러도 잡힌다(충돌 설정에 기대지 않음).
	// 가까운 대상은 몸 폭이 허용 거리보다 넓어 어깨 끝이 빠지므로, 몸 반경(BodyRadiusCm)이 화면에서 차지하는 만큼 허용 거리를 넓힌다.
	auto Consider = [&](EPickKind Kind, int32 Id, const FVector& Bottom, const FVector& Top, float BodyRadiusCm)
	{
		if (FVector::DistSquared(MyLocation, Bottom) > MaxDistSq) return;
		FVector2D A, B;
		if (!PC->ProjectWorldLocationToScreen(Bottom, A, true) || !PC->ProjectWorldLocationToScreen(Top, B, true)) return;
		const float Dist = FMath::PointDistToSegment(Cursor, FVector(A.X, A.Y, 0.f), FVector(B.X, B.Y, 0.f));
		float BodyPx = 0.f;
		if (BodyRadiusCm > 0.f)
		{
			const FVector Middle = (Bottom + Top) * 0.5f;
			FVector2D M, Side;
			if (PC->ProjectWorldLocationToScreen(Middle, M, true) && PC->ProjectWorldLocationToScreen(Middle + CamRight * BodyRadiusCm, Side, true))
				BodyPx = FVector2D::Distance(M, Side);
		}
		if (Dist <= AllowPx + BodyPx && Dist < BestDist)
		{
			BestDist = Dist;
			Best.Kind = Kind;
			Best.Id = Id;
		}
	};
	auto Body = [](const AJMCharacterBase* Character, FVector& OutBottom, FVector& OutTop, float& OutRadiusCm)
	{
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.f;
		OutBottom = Character->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
		OutTop = Character->GetActorLocation() + FVector(0.f, 0.f, HalfHeight);
		OutRadiusCm = Capsule ? Capsule->GetScaledCapsuleRadius() : 0.f;
	};

	// NPC: 하는 일이 있는 것만(F 안내와 같은 기준)
	for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetNpcs())
	{
		if (Pair.Value == nullptr || ObjectManager->GetNpcKind(Pair.Key) == static_cast<int32>(Protocol::NPC_KIND_NONE)) continue;
		FVector Bottom, Top;
		float RadiusCm = 0.f;
		Body(Pair.Value.Get(), Bottom, Top, RadiusCm);
		Consider(EPickKind::Npc, Pair.Key, Bottom, Top, RadiusCm);
	}
	// 다른 플레이어(살아 있는). 몬스터는 고르지 않는다(D-274)
	for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetObjects())
	{
		const AJMPlayer* Other = Cast<AJMPlayer>(Pair.Value.Get());
		if (Other == nullptr || Other == Me || Other->IsDeadActor()) continue;
		FVector Bottom, Top;
		float RadiusCm = 0.f;
		Body(Other, Bottom, Top, RadiusCm);
		Consider(EPickKind::Player, Pair.Key, Bottom, Top, RadiusCm);
	}
	// 포털: 서버가 준 위치(지면)에서 2m 위까지
	for (const UJMObjectManager::FPortalEntry& Portal : ObjectManager->GetPortals())
	{
		Consider(EPickKind::Portal, Portal.Id, Portal.Location, Portal.Location + FVector(0.f, 0.f, 200.f), 0.f);
	}
	return Best;
}

void UMyInteractionComponent::HandleCursorClick(bool bRightButton, const FVector2D& ScreenPos)
{
	const AJMMyPlayer* Me = GetMyPlayer();
	UJMUIManager* UIManager = GetUIManager();
	const FPickResult Pick = (bRightButton && !Me->IsDeadActor() && !Me->MoveSync->IsTravelLocked()) ? PickAtScreen(ScreenPos) : FPickResult();
	switch (Pick.Kind)
	{
	case EPickKind::Npc:
	case EPickKind::Portal:
		ClosePlayerMenu();
		StartAutoWalk(Pick.Kind, Pick.Id);
		return;
	case EPickKind::Player:
		OpenPlayerMenu(Pick.Id);
		return;
	default:
		break;
	}
	// 결과가 없는 곳(맨땅·몬스터·드랍·빈 곳)이나 좌클릭: 메뉴를 닫고, 열린 창이 없으면 커서를 숨긴다(창이 있으면 커서 유지).
	ClosePlayerMenu();
	if (UIManager && !UIManager->HasOpenWindow()) UIManager->SetCursorMode(false);
}

void UMyInteractionComponent::OpenPlayerMenu(int32 PlayerId)
{
	UJMUIManager* UIManager = GetUIManager();
	if (UPlayerMenuWidget* Menu = UIManager ? Cast<UPlayerMenuWidget>(UIManager->GetWidget(WidgetNames::PlayerMenu)) : nullptr)
		Menu->OpenFor(PlayerId);
}

void UMyInteractionComponent::ClosePlayerMenu()
{
	UJMUIManager* UIManager = GetUIManager();
	if (UPlayerMenuWidget* Menu = UIManager ? Cast<UPlayerMenuWidget>(UIManager->GetWidget(WidgetNames::PlayerMenu)) : nullptr)
		Menu->Close();
}

void UMyInteractionComponent::StartAutoWalk(EPickKind Kind, int32 Id)
{
	AJMMyPlayer* Me = GetMyPlayer();
	if (Me->IsDeadActor() || Me->MoveSync->IsTravelLocked() || Id == 0) return;
	Me->CastComp->EndLocalAim(true);
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	AutoWalk.Kind = Kind;
	AutoWalk.Id = Id;
	AutoWalk.StartTime = Now;
	AutoWalk.CheckTime = Now;
	AutoWalk.CheckLocation = Me->GetActorLocation();
	// 이미 도착 거리 안이면 첫 틱에 바로 도착 처리된다.
}

void UMyInteractionComponent::StopAutoWalk(const TCHAR* Reason)
{
	if (!IsAutoWalking()) return;
	AutoWalk = FAutoWalk();
	GetMyPlayer()->MoveSync->SetDesiredInput(FVector2D::Zero());
	if (Reason)
	{
		if (UJMUIManager* UIManager = GetUIManager()) UIManager->ShowNotice(FText::FromString(Reason));
	}
}

void UMyInteractionComponent::TickAutoWalk()
{
	AJMMyPlayer* Me = GetMyPlayer();
	if (Me->IsDeadActor() || Me->MoveSync->IsTravelLocked())
	{
		StopAutoWalk();
		return;
	}
	UGameInstance* GameInstance = Me->GetGameInstance();
	const UJMObjectManager* ObjectManager = GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
	const UJMInventoryManager* Inventory = GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	if (ObjectManager == nullptr || GetWorld() == nullptr)
	{
		StopAutoWalk();
		return;
	}

	// 목표 위치와 도착 거리: F 안내가 뜨는 거리보다 안쪽(NPC = 안내 거리(이용 거리 − 30cm)에서 30cm 더, 포털 = 반경 − 30cm — 서버가 경계에서 거부하지 않게)
	FVector Target = FVector::ZeroVector;
	float ArriveCm = 0.f;
	if (AutoWalk.Kind == EPickKind::Npc)
	{
		if (!ObjectManager->GetNpcLocation(AutoWalk.Id, Target))
		{
			StopAutoWalk(TEXT("대상을 놓쳐 자동 이동을 멈췄습니다."));
			return;
		}
		ArriveCm = FMath::Max(50.f, (Inventory ? static_cast<float>(Inventory->GetShopRangeCm()) : 300.f) - 30.f - 30.f);
	}
	else if (AutoWalk.Kind == EPickKind::DevMonster)
	{
		const AJMCharacterBase* Monster = ObjectManager->FindObject(AutoWalk.Id);
		if (Monster == nullptr || Monster->IsDeadActor())
		{
			StopAutoWalk(TEXT("대상을 놓쳐 자동 이동을 멈췄습니다."));
			return;
		}
		TickDevApproach(*Monster);
		return;
	}
	else
	{
		const UJMObjectManager::FPortalEntry* Portal = ObjectManager->FindPortal(AutoWalk.Id);
		if (Portal == nullptr)
		{
			StopAutoWalk(TEXT("대상을 놓쳐 자동 이동을 멈췄습니다."));
			return;
		}
		Target = Portal->Location;
		ArriveCm = FMath::Max(30.f, Portal->RadiusCm - 30.f);
	}

	const FVector MyLocation = Me->GetActorLocation();
	const float Dist = FVector::Dist2D(MyLocation, Target);
	if (Dist <= ArriveCm)
	{
		const EPickKind Kind = AutoWalk.Kind;
		const int32 Id = AutoWalk.Id;
		StopAutoWalk();
		// NPC = 바로 F와 같은 동작(이미 열려 있으면 그대로), 포털·던전 입구 = 멈추고 [F] 안내만(D-274)
		if (Kind == EPickKind::Npc) InteractWithNpc(Id, false);
		else InteractCheckTimer = 0.f;
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - AutoWalk.StartTime > AutoWalkTimeoutSec)
	{
		StopAutoWalk(TEXT("제한 시간 안에 도착하지 못해 자동 이동을 멈췄습니다."));
		return;
	}
	// 막힘: 막힘 판정 시간 동안 30cm도 못 갔으면 멈춘다(직선 이동이라 벽·물체를 돌아가지 않음)
	if (Now - AutoWalk.CheckTime >= AutoWalkStuckSec)
	{
		if (FVector::Dist2D(MyLocation, AutoWalk.CheckLocation) < 30.f)
		{
			StopAutoWalk(TEXT("길이 막혀 자동 이동을 멈췄습니다."));
			return;
		}
		AutoWalk.CheckTime = Now;
		AutoWalk.CheckLocation = MyLocation;
	}
	if (Me->CastComp->IsMoveLocked())
	{
		Me->MoveSync->SetDesiredInput(FVector2D::Zero());
		return;
	}
	Me->AddMovementInput((Target - MyLocation).GetSafeNormal2D(), 1.f);
	Me->MoveSync->SetDesiredInput(FVector2D(0.f, 1.f));   // 이동 상태(RUN)·이동 패킷 전송은 방향키 입력과 같은 경로
}

void UMyInteractionComponent::DevApproachMonster(int32 ObjectId, float DistCm, int32 CastSlot)
{
	StartAutoWalk(EPickKind::DevMonster, ObjectId);
	if (!IsAutoWalking()) return;
	AutoWalk.DevDistCm = FMath::Max(DistCm, 0.f);
	AutoWalk.DevCastSlot = CastSlot;
}

void UMyInteractionComponent::TickDevApproach(const AJMCharacterBase& Monster)
{
	AJMMyPlayer* Me = GetMyPlayer();
	const FVector Target = Monster.GetActorLocation();
	if (AutoWalk.bDevFaced)
	{
		// 앞 틱에 돌린 시점(카메라)이 반영된 뒤 조준을 계산한다 — 같은 틱이면 크로스헤어가 옛 방향을 본다
		const int32 Id = AutoWalk.Id;
		const int32 CastSlot = AutoWalk.DevCastSlot;
		StopAutoWalk();
		UE_LOG(LogJMPlayer, Log, TEXT("[ApproachMonster] id=%d 시전 직전 %.1fcm\n%s"), Id, FVector::Dist2D(Me->GetActorLocation(), Target), *Me->CastComp->DevAimProbe(CastSlot));
		Me->CastComp->CastSkillSlot(CastSlot);
		return;
	}
	const bool bWaitStill = AutoWalk.DevCastSlot >= 0;
	const bool bMonsterStill = Monster.GetVelocity().SizeSquared2D() < 1.f;
	const FVector MyLocation = Me->GetActorLocation();
	const float Dist = FVector::Dist2D(MyLocation, Target);
	const float Error = Dist - AutoWalk.DevDistCm;   // 양수 = 더 다가가야 함
	constexpr float ToleranceCm = 3.f;
	constexpr float SlowZoneCm = 60.f;

	const bool bTimeout = GetWorld()->GetTimeSeconds() - AutoWalk.StartTime > AutoWalkTimeoutSec;
	if ((FMath::Abs(Error) <= ToleranceCm && (!bWaitStill || bMonsterStill)) || bTimeout)
	{
		const int32 Id = AutoWalk.Id;
		const float Want = AutoWalk.DevDistCm;
		const int32 CastSlot = AutoWalk.DevCastSlot;
		if (CastSlot >= 0 && !bTimeout)
		{
			AutoWalk.bDevFaced = true;   // 다음 틱에 시전(자동 걷기는 그때 끝냄)
			Me->MoveSync->SetDesiredInput(FVector2D::Zero());
		}
		else
		{
			StopAutoWalk();
		}
		if (UCharacterMovementComponent* MoveComp = Me->GetCharacterMovement()) MoveComp->StopMovementImmediately();
		// 크로스헤어가 몬스터 위에 오게 몸과 카메라를 몬스터 쪽으로(높낮이는 그대로)
		const FVector ToTarget = Target - MyLocation;
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Y, ToTarget.X));
		Me->SetActorRotation(FRotator(0.f, Yaw, 0.f));
		if (AController* Controller = Me->GetController())
		{
			FRotator Control = Controller->GetControlRotation();
			Control.Yaw = Yaw;
			Controller->SetControlRotation(Control);
		}
		Me->SyncTransformToInfo();
		Me->MoveSync->RequestSend();
		UE_LOG(LogJMPlayer, Log, TEXT("[ApproachMonster] id=%d 목표 %.0fcm → 실제 %.1fcm%s"), Id, Want, Dist, bTimeout ? TEXT(" (시간 초과)") : TEXT(""));
		return;
	}
	if (Me->CastComp->IsMoveLocked() || FMath::Abs(Error) <= ToleranceCm)   // 자리에 왔으면 몬스터가 멈출 때까지 선다
	{
		Me->MoveSync->SetDesiredInput(FVector2D::Zero());
		return;
	}
	// 가까우면 물러나고, 마지막 SlowZoneCm는 입력을 줄여 지나치지 않게 한다
	const FVector Dir = (Target - MyLocation).GetSafeNormal2D() * (Error > 0.f ? 1.f : -1.f);
	const float Scale = FMath::Clamp(FMath::Abs(Error) / SlowZoneCm, 0.1f, 1.f);
	Me->AddMovementInput(Dir, Scale);
	Me->MoveSync->SetDesiredInput(FVector2D(0.f, 1.f));
}

void UMyInteractionComponent::UpdateHoverCursor()
{
	APlayerController* PC = Cast<APlayerController>(GetMyPlayer()->GetController());
	if (PC == nullptr) return;
	EMouseCursor::Type Want = EMouseCursor::Default;
	const UJMUIManager* UIManager = GetUIManager();
	float MouseX = 0.f, MouseY = 0.f;
	if (PC->bShowMouseCursor && UIManager && UIManager->IsCursorShown() && PC->GetMousePosition(MouseX, MouseY))
	{
		// 커서 모양(UI2 하드웨어 커서, D-274): NPC = 대화(GrabHand), 플레이어·포털 = 클릭(Hand), 그 밖 = 기본
		const FPickResult Pick = PickAtScreen(FVector2D(MouseX, MouseY));
		if (Pick.Kind == EPickKind::Npc) Want = EMouseCursor::GrabHand;
		else if (Pick.Kind == EPickKind::Player || Pick.Kind == EPickKind::Portal) Want = EMouseCursor::Hand;
	}
	if (PC->CurrentMouseCursor != Want) PC->CurrentMouseCursor = Want;
}

FString UMyInteractionComponent::DevInteractState() const
{
	const AJMMyPlayer* Me = GetMyPlayer();
	const UJMUIManager* UIManager = GetUIManager();
	const APlayerController* PC = Cast<APlayerController>(Me->GetController());
	float MouseX = -1.f, MouseY = -1.f;
	if (PC) PC->GetMousePosition(MouseX, MouseY);
	const FPickResult Pick = PickAtScreen(FVector2D(MouseX, MouseY));
	static const TCHAR* KindNames[] = { TEXT("None"), TEXT("Npc"), TEXT("Player"), TEXT("Portal") };
	const UPlayerMenuWidget* Menu = UIManager ? Cast<UPlayerMenuWidget>(const_cast<UJMUIManager*>(UIManager)->GetWidget(WidgetNames::PlayerMenu)) : nullptr;
	// 화면 안의 고를 수 있는 대상(종류:id@화면 좌표 거리m) — 콘솔 RClick·RClickObject로 시험할 때 쓴다
	FString Candidates;
	if (const UJMObjectManager* ObjectManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr; ObjectManager && PC)
	{
		auto Add = [&](const TCHAR* Kind, int32 Id, const FVector& World)
		{
			FVector2D Screen;
			if (!PC->ProjectWorldLocationToScreen(World, Screen, true)) return;
			Candidates += FString::Printf(TEXT(" %s:%d@(%.0f,%.0f)%.0fm"), Kind, Id, Screen.X, Screen.Y, FVector::Dist(Me->GetActorLocation(), World) / 100.f);
		};
		for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetNpcs())
			if (Pair.Value) Add(TEXT("Npc"), Pair.Key, Pair.Value->GetActorLocation());
		for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetObjects())
			if (Cast<AJMPlayer>(Pair.Value.Get()) && Pair.Value.Get() != Me) Add(TEXT("Player"), Pair.Key, Pair.Value->GetActorLocation());
		for (const UJMObjectManager::FPortalEntry& Portal : ObjectManager->GetPortals())
			Add(TEXT("Portal"), Portal.Id, Portal.Location + FVector(0.f, 0.f, 100.f));
	}
	const FVector2D DesiredInput = Me->MoveSync->GetDesiredInput();
	return FString::Printf(TEXT("cursorMode=%d windows=%d cursorShown=%d showMouse=%d cursor=%d freeLook=%d autoWalk=%s:%d menu=%d mouse=(%.0f,%.0f) underMouse=%s:%d moveDir=(%.2f,%.2f) pos=(%.0f,%.0f) onScreen=[%s ]"),
		UIManager && UIManager->IsCursorMode() ? 1 : 0, UIManager && UIManager->HasOpenWindow() ? 1 : 0, UIManager && UIManager->IsCursorShown() ? 1 : 0,
		PC && PC->bShowMouseCursor ? 1 : 0, PC ? static_cast<int32>(PC->CurrentMouseCursor.GetValue()) : -1, Me->IsFreeLook() ? 1 : 0,
		KindNames[static_cast<int32>(AutoWalk.Kind)], AutoWalk.Id, Menu ? Menu->GetTargetId() : -1,
		MouseX, MouseY, KindNames[static_cast<int32>(Pick.Kind)], Pick.Id, DesiredInput.X, DesiredInput.Y,
		Me->GetActorLocation().X, Me->GetActorLocation().Y, *Candidates);
}
