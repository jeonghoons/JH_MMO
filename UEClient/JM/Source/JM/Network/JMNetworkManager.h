#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Protocol/JMProtocol.h"


#include "JMNetworkManager.generated.h"

class FNetworkSession;
class FSocket;
class AJMPlayer;
class AJMMyPlayer;

UCLASS(Config = Game)
class JM_API UJMNetworkManager : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;

	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UJMNetworkManager, STATGROUP_Tickables); }

public:
	// 백그라운드 스레드에서 서버에 접속한다(CC2, D-326). 게임 스레드는 기다리지 않고 바로 돌아오며,
	// 결과는 게임 스레드에서 세션 생성(성공) 또는 시스템 메시지(실패)로 반영된다. 연결됐거나 접속 중이면 아무것도 하지 않는다.
	UFUNCTION(BlueprintCallable)
	void ConnectToServer();

	UFUNCTION(BlueprintCallable)
	void DisconnectFromServer();

	void SendPacket(TSharedPtr<class FSendBuffer> sendBuffer);

	// 세션이 있고 끊김이 감지되지 않았으면 true
	bool IsConnected() const;
	// 접속 시도가 진행 중이면 true(ConnectToServer 이후 결과가 게임 스레드에 반영되기 전까지)
	bool IsConnecting() const { return PendingConnect.IsValid(); }

	// 월드 컨텍스트 오브젝트(액터, 위젯 등)로 NetworkManager를 얻는다. GameInstance가 없으면 nullptr.
	static UJMNetworkManager* Get(const UObject* WorldContext);

	// 패킷별 송신 함수. 패킷 구성과 FSendBuffer 생성은 이 함수들에서만 한다.
	void SendLogin(const FString& AccountId, const FString& AccountPw);
	void SendSignUp(const FString& AccountId, const FString& AccountPw, int32 PlayerType);   // PlayerType = Protocol::PlayerType (체형 남/여)
	void SendEnterRoom();
	// CorrectionSeq: 서버에게서 받은 마지막 내 위치 보정 순번(S1). 서버는 순번이 다른 이동을 버린다.
	// 이동·공격·조준·핑의 client_time_ms(단조 시계 ms). 서버는 두 패킷의 차이로 이동 속도를 잰다. 어느 스레드에서 불러도 된다
	static uint64 ClientTimeMs() { return static_cast<uint64>(FPlatformTime::Seconds() * 1000.0); }
	void SendMove(const Protocol::PositionInfo& PosInfo, uint32 CorrectionSeq);
	// Seq: 요청 순번(CP1). 서버가 SC_PLAYER_ATTACK·SC_ATTACK_RESULT에 그대로 돌려준다
	void SendAttack(int32 SkillSlot, int32 TargetId, float AimYaw, float AimX, float AimY, uint32 Seq);
	void SendChat(const FString& Message);   // 검증(길이·제어 문자·도배)은 서버가 한다
	// Part = Protocol::EquipPart(1~7), ItemDbId = 내 인벤토리의 아이템(UJMInventoryManager), 0 = 해제. 검증은 서버가 한다(A3.3)
	void SendChangeEquip(int32 Part, int64 ItemDbId);
	// 개발 지급 명령(A3.3). ItemId 0 = 골드. 서버 [Debug] DevCommands가 켜져 있을 때만 받는다
	void SendDevGive(int32 ItemId, int64 Count);
	void SendDevMonster(int32 ObjectId, int32 HpPct, int32 PatternRow);
	// 인벤토리 칸 옮기기(A6.1). 대상 칸에 아이템이 있으면 서버가 맞바꾼다. 결과는 SC_INVENTORY_UPDATE.
	void SendMoveItem(int64 ItemDbId, int32 ToSlot);
	// A6.2: 바닥 드랍 줍기(ObjectId = 드랍 오브젝트 id), 인벤토리 아이템 버리기(스택 통째). 검증은 서버가 한다
	void SendPickupItem(int32 ObjectId);
	void SendDropItem(int64 ItemDbId);
	// A3.6: 소비 아이템 사용(ItemDbId 0이면 서버가 ItemId 종류 중에서 고른다), 액티브 칸 배치(Slot 1~5, ItemId 0 = 비우기)
	void SendUseItem(int64 ItemDbId, int32 ItemId);
	void SendSetQuickSlot(int32 Slot, int32 ItemId);
	// 상점 NPC(L4). 거리·거래 중·골드·빈 칸 검증은 서버가 한다. 성공은 SC_SHOP_OPEN / SC_INVENTORY_UPDATE, 거부는 SC_ITEM_RESULT
	void SendShopOpen(int32 NpcId);
	void SendShopBuy(int32 NpcId, int32 ItemId, int32 Count);
	void SendShopSell(int32 NpcId, int64 ItemDbId, int32 Count);
	// 경매장(A6.3b). 검색·구매·내 목록은 던전 밖 어디서나, 등록·취소·수령은 경매 NPC(NpcId) 근처에서만 — 검증은 서버가 한다.
	// 결과는 SC_AUCTION_LIST / SC_AUCTION_MY / SC_AUCTION_RESULT, 아이템·골드 변화는 SC_INVENTORY_UPDATE
	// Query = Protocol::AuctionQuery(0 검색 · 1 정렬 변경 · 2 다음 묶음), Sort = Protocol::AuctionSort. 검색어는 검색(0) 때만 쓰인다(AU2, D-281)
	void SendAuctionSearch(int32 Query, const FString& Keyword, int32 Sort, bool bDesc, int64 CursorKey, int64 CursorId);
	void SendAuctionMy();
	void SendAuctionBuy(int64 ListingId, int32 Count);
	void SendAuctionRegister(int32 NpcId, int64 ItemDbId, int32 Count, int64 UnitPrice);
	void SendAuctionCancel(int32 NpcId, int64 ListingId);
	void SendMailClaim(int32 NpcId, int64 MailId);
	// 퀘스트 수락·완료 요청 하나(Q1, D-264): 어느 쪽인지는 서버가 내 퀘스트 상태로 정한다. NpcId = 퀘스트 NPC의 오브젝트 id
	void SendQuestRequest(int32 NpcId, int32 QuestId);
	// A6.3a: 1:1 거래. 요청(대상 오브젝트 id)·응답·제시 전체 교체(아이템 = (ItemDbId, 수량))·잠금·확정·취소. 검증은 서버가 한다
	void SendTradeRequest(int32 TargetId);
	void SendTradeRespond(bool bAccept);
	void SendTradeSetOffer(const TArray<TPair<int64, int64>>& Items, int64 Gold);
	void SendTradeLock(bool bLocked);
	void SendTradeConfirm();
	void SendTradeCancel();
	// 파티(DG2): 초대(TargetId가 0이면 TargetName으로 찾음)·응답·탈퇴. 검증은 서버(WorldService)가 한다
	void SendPartyInvite(int32 TargetId, const FString& TargetName);
	void SendPartyRespond(bool bAccept);
	void SendPartyLeave();
	// 부활 요청(A2.4). 사망 여부·대기 시간은 서버가 검증하고, 받아들이면 SC_REVIVE가 온다
	void SendRevive();
	// 포털 사용 요청(L5, D-203). 거리·상태는 서버가 검증하고, 받아들이면 같은 Room 안은 SC_TELEPORT, 다른 Room은 SC_ROOM_CHANGE가 온다. 거부는 이동 거부(SC_MOVE_RESULT)만 알려 주고 나머지는 응답이 없다
	void SendPortal(int32 PortalId);
	// 스킬 조준 켜기/끄기(MC4.2d-1). 상태가 바뀔 때만, Seq는 보낼 때마다 1씩 올린 값. 확정(공격)은 서버가 함께 해제하므로 끄기를 보내지 않는다
	void SendSkillAim(int32 Slot, bool bActive, uint32 Seq);

public:
	// 로그인 성공(SC_LOGIN): 내 오브젝트 id를 적고 서버가 알려 준 레벨에 들어간다
	void HandleLogin(int32 ObjectId, const FString& MapName);
	// 내 오브젝트 id(로그인 전·연결을 닫은 뒤에는 -1)
	int32 GetNetworkId() const { return NetworkId; }
	// 연결을 닫고 로그인 화면(레벨)으로 돌아가 Message를 시스템 메시지로 보여준다(SC_KICK, 게임 중 연결 끊김 — A2.7).
	// 로그인 레벨의 LoginGameMode가 서버에 다시 연결한다.
	void ReturnToLogin(const FText& Message);
	// Room 이동으로 다른 레벨에 가야 할 때(SC_ROOM_CHANGE의 map_name이 지금 레벨과 다름 — 던전 입장·퇴장, DG3c-2):
	// 대기 창을 띄우고 잠시 뒤 레벨을 연다. 레벨이 없으면 로그인 화면으로 돌아간다. 부르는 쪽은 UJMObjectManager::HandleRoomChange.
	void TravelToRoomLevel(const FString& MapName);
	// bRoomTravel = Room 이동의 레벨 전환(접속·로그인 상태는 그대로): 인벤토리 사본과 UJMObjectManager가 넘기려는 값을 남긴다.
	void SwitchGameMapLevel(FName LevelToLoad, bool bRoomTravel = false);

public:
	// 시험용 자동 로그인(ULoginWidget::TryTestAutoLogin)을 이미 시도했는지. 로그인 화면으로 돌아왔을 때(SC_KICK 등) 되풀이하지 않게 한다.
	bool bTestAutoLoginTried = false;

	// 하트비트(A5.0, D-220): 연결된 동안(로그인 화면 포함) 이 간격(초)마다 송신 워커 스레드가 CS_PING을 보낸다(FSendWorker::Run —
	// 게임 스레드가 맵 로딩으로 멈춰도 계속 나감, DG3c-2). 서버는 [Network] IdleTimeoutSec(60초) 동안 아무것도 받지 못한 연결을 끊는다.
	// Config/DefaultGame.ini [/Script/JM.JMNetworkManager]. 0 이하면 보내지 않는다 — 서버 IdleTimeoutSec보다 충분히 짧아야 한다
	UPROPERTY(Config)
	float HeartbeatIntervalSec = 5.f;

	// 접속할 서버(CC2, D-326). Config/DefaultGame.ini [/Script/JM.JMNetworkManager], 명령줄 -ServerHost= -ServerPort=가 있으면 그 값이 우선한다.
	// ServerHost는 IP 또는 호스트 이름. ConnectTimeoutSec 안에 접속하지 못하면 실패로 본다.
	UPROPERTY(Config)
	FString ServerHost = TEXT("127.0.0.1");

	UPROPERTY(Config)
	int32 ServerPort = 8888;

	UPROPERTY(Config)
	float ConnectTimeoutSec = 5.f;

private:
	// 서버가 로그인 응답(SC_LOGIN map_name)으로 알려 준 레벨을 연다(D-185). 레벨은 /Game/Maps/<이름>에 있어야 한다.
	void EnterGame(const FString& MapName);
	// 서버가 준 레벨이 클라이언트에 있는가. 없으면 들어갈 수 없으므로 연결을 끊고 로그인 화면으로 돌아가 사유를 보여 준다
	bool CheckLevelOrReturnToLogin(const FString& MapName);

	int32 NetworkId = -1;

	// 접속 시도의 결과를 게임 스레드에서 반영한다. Socket은 성공일 때만 유효하다.
	void FinishConnect(FSocket* Socket, int32 Result);

	// 진행 중인 접속 시도(없으면 null). 작업 스레드와 공유하며, 취소하면 작업 스레드가 소켓을 정리한다.
	TSharedPtr<struct FJMConnectAttempt, ESPMode::ThreadSafe> PendingConnect;

	TSharedPtr<FNetworkSession> Packet_Session;

	// 예약된 Room 레벨 전환(TravelToRoomLevel): 남은 Tick 수가 0이 되면 연다. NAME_None = 없음
	FName PendingTravelLevel;
	int32 PendingTravelFrames = 0;

};
