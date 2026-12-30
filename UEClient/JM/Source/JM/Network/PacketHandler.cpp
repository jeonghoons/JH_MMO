#include "Network/PacketHandler.h"
#include "JMLog.h"
#include "JMNetworkManager.h"
#include "SendBuffer.h"
#include "Network/NetworkSession.h"
#include "Managers/JMObjectManager.h"
#include "Game/TelegraphDecal.h"
#include "Managers/JMInventoryManager.h"
#include "Managers/JMTradeManager.h"
#include "Managers/JMShopManager.h"
#include "Managers/JMPartyManager.h"
#include "Managers/JMAuctionManager.h"
#include "Managers/JMQuestManager.h"
#include "UI/JMUIManager.h"
#include "UI/LoginWidget.h"
#include "UI/WidgetNames.h"

PacketHandlerFunc GPacketHandler[UINT16_MAX + 1];

void FPacketHandler::Init()
{
	RegisterHandler(Protocol::SC_LOGIN, &FPacketHandler::Handle_SC_LOGIN);
	RegisterHandler(Protocol::SC_SIGNUP, &FPacketHandler::Handle_SC_SIGNUP);
	RegisterHandler(Protocol::SC_ADD_OBJECT, &FPacketHandler::Handle_SC_ADD_OBJECT);
	RegisterHandler(Protocol::SC_REMOVE_OBJECT, &FPacketHandler::Handle_SC_REMOVE_OBJECT);
	RegisterHandler(Protocol::SC_MOVE_OBJECT, &FPacketHandler::Handle_SC_MOVE_OBJECT);
	RegisterHandler(Protocol::SC_MOVE_BATCH, &FPacketHandler::Handle_SC_MOVE_BATCH);
	RegisterHandler(Protocol::SC_PLAYER_ATTACK, &FPacketHandler::Handle_SC_PLAYER_ATTACK);
	RegisterHandler(Protocol::SC_MONSTER_ATTACK, &FPacketHandler::Handle_SC_MONSTER_ATTACK);
	RegisterHandler(Protocol::SC_MONSTER_ATTACK_CANCEL, &FPacketHandler::Handle_SC_MONSTER_ATTACK_CANCEL);
	RegisterHandler(Protocol::SC_BOSS_PHASE, &FPacketHandler::Handle_SC_BOSS_PHASE);
	RegisterHandler(Protocol::SC_ATTACK_RESULT, &FPacketHandler::Handle_SC_ATTACK_RESULT);
	RegisterHandler(Protocol::SC_DAMAGE, &FPacketHandler::Handle_SC_DAMAGE);
	RegisterHandler(Protocol::SC_DEAD, &FPacketHandler::Handle_SC_DEAD);
	RegisterHandler(Protocol::SC_CHAT, &FPacketHandler::Handle_SC_CHAT);
	RegisterHandler(Protocol::SC_CHANGE_EQUIP, &FPacketHandler::Handle_SC_CHANGE_EQUIP);
	RegisterHandler(Protocol::SC_CHANGE_EQUIP_RESULT, &FPacketHandler::Handle_SC_CHANGE_EQUIP_RESULT);
	RegisterHandler(Protocol::SC_SKILL_AIM, &FPacketHandler::Handle_SC_SKILL_AIM);
	RegisterHandler(Protocol::SC_REVIVE, &FPacketHandler::Handle_SC_REVIVE);
	RegisterHandler(Protocol::SC_KICK, &FPacketHandler::Handle_SC_KICK);
	RegisterHandler(Protocol::SC_PONG, &FPacketHandler::Handle_SC_PONG);
	RegisterHandler(Protocol::SC_INVENTORY, &FPacketHandler::Handle_SC_INVENTORY);
	RegisterHandler(Protocol::SC_INVENTORY_UPDATE, &FPacketHandler::Handle_SC_INVENTORY_UPDATE);
	RegisterHandler(Protocol::SC_ITEM_RESULT, &FPacketHandler::Handle_SC_ITEM_RESULT);
	RegisterHandler(Protocol::SC_USE_ITEM, &FPacketHandler::Handle_SC_USE_ITEM);
	RegisterHandler(Protocol::SC_CHANGE_HP, &FPacketHandler::Handle_SC_CHANGE_HP);
	RegisterHandler(Protocol::SC_GAIN_EXP, &FPacketHandler::Handle_SC_GAIN_EXP);
	RegisterHandler(Protocol::SC_LEVEL_UP, &FPacketHandler::Handle_SC_LEVEL_UP);
	RegisterHandler(Protocol::SC_CHANGE_MP, &FPacketHandler::Handle_SC_CHANGE_MP);
	RegisterHandler(Protocol::SC_TRADE_REQUEST, &FPacketHandler::Handle_SC_TRADE_REQUEST);
	RegisterHandler(Protocol::SC_TRADE_STATE, &FPacketHandler::Handle_SC_TRADE_STATE);
	RegisterHandler(Protocol::SC_TRADE_END, &FPacketHandler::Handle_SC_TRADE_END);
	RegisterHandler(Protocol::SC_TRADE_RESULT, &FPacketHandler::Handle_SC_TRADE_RESULT);
	RegisterHandler(Protocol::SC_SHOP_OPEN, &FPacketHandler::Handle_SC_SHOP_OPEN);
	RegisterHandler(Protocol::SC_TELEPORT, &FPacketHandler::Handle_SC_TELEPORT);
	RegisterHandler(Protocol::SC_PORTAL_LIST, &FPacketHandler::Handle_SC_PORTAL_LIST);
	RegisterHandler(Protocol::SC_ROOM_CHANGE, &FPacketHandler::Handle_SC_ROOM_CHANGE);
	RegisterHandler(Protocol::SC_MOVE_RESULT, &FPacketHandler::Handle_SC_MOVE_RESULT);
	RegisterHandler(Protocol::SC_DUNGEON_STATE, &FPacketHandler::Handle_SC_DUNGEON_STATE);
	RegisterHandler(Protocol::SC_PARTY_INVITE, &FPacketHandler::Handle_SC_PARTY_INVITE);
	RegisterHandler(Protocol::SC_PARTY_STATE, &FPacketHandler::Handle_SC_PARTY_STATE);
	RegisterHandler(Protocol::SC_PARTY_RESULT, &FPacketHandler::Handle_SC_PARTY_RESULT);
	RegisterHandler(Protocol::SC_AUCTION_LIST, &FPacketHandler::Handle_SC_AUCTION_LIST);
	RegisterHandler(Protocol::SC_AUCTION_MY, &FPacketHandler::Handle_SC_AUCTION_MY);
	RegisterHandler(Protocol::SC_AUCTION_RESULT, &FPacketHandler::Handle_SC_AUCTION_RESULT);
	RegisterHandler(Protocol::SC_QUEST_LIST, &FPacketHandler::Handle_SC_QUEST_LIST);
	RegisterHandler(Protocol::SC_QUEST_UPDATE, &FPacketHandler::Handle_SC_QUEST_UPDATE);
	RegisterHandler(Protocol::SC_QUEST_RESULT, &FPacketHandler::Handle_SC_QUEST_RESULT);
	RegisterHandler(Protocol::SC_MAIL_NOTICE, &FPacketHandler::Handle_SC_MAIL_NOTICE);
}

UJMObjectManager* FPacketHandler::GetObjectManager(const TSharedPtr<FNetworkSession>& session)
{
	if (session == nullptr) return nullptr;

	UJMNetworkManager* NetManager = session->OwnerNetwork.Get();
	if (NetManager == nullptr) return nullptr;

	UGameInstance* GameInstance = NetManager->GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
}


void FPacketHandler::ProcessPacket(const TSharedPtr<FNetworkSession>& session, BYTE* buffer, int len)
{
	if (len < static_cast<int>(sizeof(FPacketHeader))) return;

    FPacketHeader* header = reinterpret_cast<FPacketHeader*>(buffer);
	// 헤더에 적힌 크기가 실제로 받은 길이와 다르거나 헤더보다 작으면 버린다.
	if (header->PacketSize < sizeof(FPacketHeader) || header->PacketSize != len)
	{
		UE_LOG(LogJMNet, Warning, TEXT("ProcessPacket: size mismatch (PacketId : %d, header : %d, recv : %d)"), header->PacketId, header->PacketSize, len);
		return;
	}

    BYTE* payloadBuffer = buffer + sizeof(FPacketHeader);
    int32_t payloadLen = header->PacketSize - sizeof(FPacketHeader);

    auto& func = GPacketHandler[header->PacketId];
    if (!func)
    {
        UE_LOG(LogJMNet, Warning, TEXT("ProcessPacket: no handler for PacketId %d"), header->PacketId);
        return;
    }

    if (func(session, payloadBuffer, payloadLen) == false)
    {
        UE_LOG(LogJMNet, Warning, TEXT("ProcessPacket: handler failed to parse PacketId %d"), header->PacketId);
    }
}

namespace
{
	UJMUIManager* GetUIManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
	}

	// 서버 응답(로그인 실패, 가입 결과, 창에서 한 요청의 거부)을 확인 창으로 띄운다.
	void ShowSystemMessage(const TSharedPtr<FNetworkSession>& session, const FText& Message)
	{
		if (UJMUIManager* UIManager = GetUIManager(session)) UIManager->ShowSystemMessage(Message);
	}

	// 전투 중에 누르는 조작의 거부를 조작을 막지 않는 알림 줄로 띄운다.
	void ShowRejectNotice(const TSharedPtr<FNetworkSession>& session, const FText& Message)
	{
		if (UJMUIManager* UIManager = GetUIManager(session)) UIManager->ShowRejectNotice(Message);
	}

	FText LoginResultText(Protocol::LoginResult Result)
	{
		switch (Result)
		{
		case Protocol::LOGIN_RESULT_NO_ACCOUNT:			return FText::FromString(TEXT("등록되지 않은 아이디입니다."));
		case Protocol::LOGIN_RESULT_WRONG_PASSWORD:		return FText::FromString(TEXT("비밀번호가 일치하지 않습니다."));
		case Protocol::LOGIN_RESULT_ALREADY_LOGGED_IN:	return FText::FromString(TEXT("이미 접속 중인 계정입니다."));
		case Protocol::LOGIN_RESULT_SERVER_ERROR:		return FText::FromString(TEXT("로그인하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		case Protocol::LOGIN_RESULT_BUSY:				return FText::FromString(TEXT("잠시 후 다시 로그인해 주세요."));		// 이전 접속 정리 중, 같은 계정·연결의 로그인 확인 중(SV1), 서버 DB 줄이 밀림
		case Protocol::LOGIN_RESULT_LOCKED:				return FText::FromString(TEXT("비밀번호를 여러 번 틀렸습니다.\n잠시 후 다시 시도해 주세요."));
		case Protocol::LOGIN_RESULT_INVALID_INPUT:		return FText::FromString(TEXT("아이디 또는 비밀번호 형식이 맞지 않습니다."));
		case Protocol::LOGIN_RESULT_BANNED:				return FText::FromString(TEXT("이용이 정지된 계정입니다."));
		default:										return FText::FromString(TEXT("로그인에 실패했습니다."));
		}
	}

	// 장착 거부 결과(SC_CHANGE_EQUIP_RESULT) 문구
	FText EquipResultText(Protocol::EquipResult Result)
	{
		switch (Result)
		{
		case Protocol::EQUIP_RESULT_NO_ITEM:		return FText::FromString(TEXT("존재하지 않는 아이템입니다."));
		case Protocol::EQUIP_RESULT_WRONG_SLOT:		return FText::FromString(TEXT("해당 부위에 장착할 수 없는 아이템입니다."));
		case Protocol::EQUIP_RESULT_ACTING:			return FText::FromString(TEXT("공격 중에는 장비를 바꿀 수 없습니다."));
		case Protocol::EQUIP_RESULT_DEAD:			return FText::FromString(TEXT("쓰러진 상태에서는 장비를 바꿀 수 없습니다."));
		case Protocol::EQUIP_RESULT_TRY_LATER:
		case Protocol::EQUIP_RESULT_TOO_FREQUENT:	return FText::FromString(TEXT("잠시 후 다시 시도해 주세요."));
		case Protocol::EQUIP_RESULT_NOT_IN_ROOM:	return FText::FromString(TEXT("지금은 장비를 바꿀 수 없습니다."));
		case Protocol::EQUIP_RESULT_NEED_SWORD:		return FText::FromString(TEXT("방패는 한손검을 들었을 때만 착용할 수 있습니다."));
		case Protocol::EQUIP_RESULT_NOT_OWNED:		return FText::FromString(TEXT("인벤토리에 없는 아이템입니다."));
		case Protocol::EQUIP_RESULT_LEVEL_TOO_LOW:	return FText::FromString(TEXT("레벨이 낮아 장착할 수 없습니다."));
		case Protocol::EQUIP_RESULT_INVENTORY_FULL:	return FText::FromString(TEXT("인벤토리 공간이 부족해 장비를 해제할 수 없습니다."));
		case Protocol::EQUIP_RESULT_IN_TRADE:		return FText::FromString(TEXT("거래에 올린 아이템은 장착할 수 없습니다."));
		case Protocol::EQUIP_RESULT_DB_ERROR:		return FText::FromString(TEXT("장비를 바꾸지 못했습니다. 잠시 후 다시 시도해 주세요."));
		case Protocol::EQUIP_RESULT_NOT_ALLOWED:	return FText::FromString(TEXT("이 계정에서는 장비를 바꿀 수 없습니다."));
		default:									return FText::FromString(TEXT("장비를 바꾸지 못했습니다."));
		}
	}

	// 아이템 요청 거부 결과(SC_ITEM_RESULT) 문구. BUSY·TOO_FREQUENT는 띄우지 않는다(호출하는 쪽에서 거른다).
	FText ItemResultText(Protocol::ItemResult Result)
	{
		switch (Result)
		{
		case Protocol::ITEM_RESULT_NOT_IN_ROOM:		return FText::FromString(TEXT("지금은 이용할 수 없습니다."));
		case Protocol::ITEM_RESULT_DEAD:			return FText::FromString(TEXT("쓰러진 상태에서는 할 수 없습니다."));
		case Protocol::ITEM_RESULT_NOT_ALLOWED:		return FText::FromString(TEXT("할 수 없는 행동입니다."));
		case Protocol::ITEM_RESULT_NO_ITEM:			return FText::FromString(TEXT("존재하지 않는 아이템입니다."));
		case Protocol::ITEM_RESULT_TOO_FAR:			return FText::FromString(TEXT("거리가 너무 멉니다."));
		case Protocol::ITEM_RESULT_NOT_OWNER:		return FText::FromString(TEXT("아직 다른 플레이어에게 줍기 우선권이 있습니다."));
		case Protocol::ITEM_RESULT_INVENTORY_FULL:	return FText::FromString(TEXT("인벤토리 공간이 부족합니다."));
		case Protocol::ITEM_RESULT_GOLD_FULL:		return FText::FromString(TEXT("이 금액을 받으면 골드 보유 한도를 넘습니다."));
		case Protocol::ITEM_RESULT_IN_TRADE:		return FText::FromString(TEXT("거래에 올려 둔 아이템입니다."));
		case Protocol::ITEM_RESULT_NOT_USABLE:		return FText::FromString(TEXT("사용할 수 없는 아이템입니다."));
		case Protocol::ITEM_RESULT_HP_FULL:			return FText::FromString(TEXT("HP가 가득 차 있습니다."));
		case Protocol::ITEM_RESULT_COOLDOWN:		return FText::FromString(TEXT("재사용 대기 중입니다."));
		case Protocol::ITEM_RESULT_LEVEL_TOO_LOW:	return FText::FromString(TEXT("레벨이 낮아 사용할 수 없습니다."));
		case Protocol::ITEM_RESULT_DB_ERROR:		return FText::FromString(TEXT("처리하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		case Protocol::ITEM_RESULT_TRY_LATER:		return FText::FromString(TEXT("잠시 후 다시 시도해 주세요."));
		case Protocol::ITEM_RESULT_BAD_SLOT:		return FText::FromString(TEXT("그 칸으로 옮길 수 없습니다."));
		case Protocol::ITEM_RESULT_NOT_ENOUGH_GOLD:	return FText::FromString(TEXT("골드가 부족합니다."));
		case Protocol::ITEM_RESULT_NOT_SELLABLE:	return FText::FromString(TEXT("팔 수 없는 아이템입니다."));
		default:									return FText::FromString(TEXT("처리하지 못했습니다."));
		}
	}

	UJMInventoryManager* GetInventoryManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMInventoryManager>() : nullptr;
	}
}

void FPacketHandler::Handle_SC_LOGIN(TSharedPtr<FNetworkSession>& session, Protocol::SC_LOGIN_INFO_PACKET& pkt)
{
	// 실패도 SC_LOGIN으로 온다. 성공일 때만 게임에 들어간다.
	if (pkt.result() != Protocol::LOGIN_RESULT_SUCCESS)
	{
		ShowSystemMessage(session, LoginResultText(pkt.result()));
		return;
	}

    if (UJMNetworkManager* NetManager = session->OwnerNetwork.Get())
    {
        NetManager->HandleLogin(pkt.object_info().id(), UTF8_TO_TCHAR(pkt.map_name().c_str()));
    }
}

void FPacketHandler::Handle_SC_SIGNUP(TSharedPtr<FNetworkSession>& session, Protocol::SC_SIGNUP_PACKET& pkt)
{
	UE_LOG(LogJMNet, Log, TEXT("SignUp Result: %d idTaken=%d"), pkt.result(), pkt.id_taken());
	ShowSystemMessage(session, pkt.result()
		? FText::FromString(TEXT("계정을 만들었습니다. 로그인해 주세요."))
		: FText::FromString(pkt.id_taken() ? TEXT("이미 사용 중인 아이디입니다.")
			: pkt.try_later() ? TEXT("잠시 후 다시 시도해 주세요.") : TEXT("계정을 만들지 못했습니다.")));

	// 가입 창 → 로그인 창으로 돌아가 아이디를 채운다(UI7)
	UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
	UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
	if (UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr)
	{
		if (ULoginWidget* Login = Cast<ULoginWidget>(UIManager->GetWidget(WidgetNames::Login)))
			Login->OnSignUpResult(pkt.result());
	}
}

void FPacketHandler::Handle_SC_ADD_OBJECT(TSharedPtr<FNetworkSession>& session, Protocol::SC_ADD_OBJECT_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleSpawn(pkt.object_info());
}

void FPacketHandler::Handle_SC_REMOVE_OBJECT(TSharedPtr<FNetworkSession>& session, Protocol::SC_REMOVE_OBJECT_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleDespawn(pkt.object_id());
}

void FPacketHandler::Handle_SC_MOVE_OBJECT(TSharedPtr<FNetworkSession>& session, Protocol::SC_MOVE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleMove(pkt.object_info(), pkt.correction_seq());
}

// 다른 대상(플레이어·몬스터)의 이동 묶음(P2, D-307). 서버가 MoveBatchMs마다 그 사이 움직인 대상의 마지막 위치를 모아 보낸다.
void FPacketHandler::Handle_SC_MOVE_BATCH(TSharedPtr<FNetworkSession>& session, Protocol::SC_MOVE_BATCH_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
	{
		for (const Protocol::MoveEntry& Entry : pkt.moves())
			ObjectManager->HandleRemoteMove(Entry.id(), Entry.position(), Entry.target_id());
	}
}

void FPacketHandler::Handle_SC_PLAYER_ATTACK(TSharedPtr<FNetworkSession>& session, Protocol::SC_PLAYER_ATTACK_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandlePlayerAttack(pkt.attacker_id(), pkt.skill_id(), pkt.target_id(), pkt.aim_yaw(), pkt.aim_x(), pkt.aim_y(), pkt.cooldown_ms(), pkt.seq());
}

void FPacketHandler::Handle_SC_MONSTER_ATTACK(TSharedPtr<FNetworkSession>& session, Protocol::SC_MONSTER_ATTACK_PACKET& pkt)
{
	UJMObjectManager* ObjectManager = GetObjectManager(session);
	if (ObjectManager == nullptr) return;
	// 경고 칸(보스 전투, D-338). telegraph_ms가 0이면 일반 공격
	FMonsterTelegraphInfo Telegraph;
	Telegraph.TelegraphMs = pkt.telegraph_ms();
	Telegraph.bRect = pkt.telegraph_shape() == Protocol::TELEGRAPH_SHAPE_RECT;
	Telegraph.Radius = pkt.telegraph_radius();
	Telegraph.Width = pkt.telegraph_width();
	for (const Protocol::GroundPoint& P : pkt.points())
		Telegraph.Points.Add(FVector2D(P.x(), P.y()));
	if (pkt.has_dash_end()) Telegraph.DashEnd = FVector2D(pkt.dash_end().x(), pkt.dash_end().y());
	Telegraph.DashMs = pkt.dash_ms();
	ObjectManager->HandleMonsterAttack(pkt.attacker_id(), pkt.skill_id(), pkt.target_id(), pkt.aim_yaw(), pkt.aim_x(), pkt.aim_y(), Telegraph);
}

void FPacketHandler::Handle_SC_MONSTER_ATTACK_CANCEL(TSharedPtr<FNetworkSession>& session, Protocol::SC_MONSTER_ATTACK_CANCEL_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleMonsterAttackCancel(pkt.attacker_id());
}

void FPacketHandler::Handle_SC_BOSS_PHASE(TSharedPtr<FNetworkSession>& session, Protocol::SC_BOSS_PHASE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleBossPhase(pkt.boss_id(), pkt.phase(), pkt.phase_row_id());
}

void FPacketHandler::Handle_SC_ATTACK_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_ATTACK_RESULT_PACKET& pkt)
{
	// 성공은 SC_PLAYER_ATTACK 방송으로 오므로 이 패킷은 거부일 때만 온다(CP1). 입력 때 먼저 시작한 내 시전을 되돌린다.
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleAttackResult(static_cast<int32>(pkt.result()), pkt.seq(), pkt.remain_ms());
}

void FPacketHandler::Handle_SC_DAMAGE(TSharedPtr<FNetworkSession>& session, Protocol::SC_DAMAGE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleDamage(pkt.attacker_id(), pkt.target_id(), pkt.damage(), pkt.remain_hp(), pkt.skill_id());
}

void FPacketHandler::Handle_SC_DEAD(TSharedPtr<FNetworkSession>& session, Protocol::SC_DEAD_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleDead(pkt.object_id(), pkt.revive_delay_ms());
}

// 하트비트(CS_PING, 송신 워커 스레드 FSendWorker::Run이 보냄)의 응답. 방 안에 있을 때만 온다. 연결 유지가 목적이라 내용은 쓰지 않는다(A5.0, D-220).
void FPacketHandler::Handle_SC_PONG(TSharedPtr<FNetworkSession>& session, Protocol::SC_PONG_PACKET& pkt)
{
}

// 서버가 이 연결을 끊기 직전에 보낸다(A2.7). 연결을 닫고 로그인 화면으로 돌아가 사유를 보여준다.
void FPacketHandler::Handle_SC_KICK(TSharedPtr<FNetworkSession>& session, Protocol::SC_KICK_PACKET& pkt)
{
	UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
	if (NetManager == nullptr) return;

	FText Message = FText::FromString(TEXT("서버와의 연결이 끊겼습니다."));
	if (pkt.reason() == Protocol::KICK_REASON_DUPLICATE_LOGIN)
		Message = FText::FromString(TEXT("다른 곳에서 같은 계정으로 로그인해 접속이 종료되었습니다."));
	else if (pkt.reason() == Protocol::KICK_REASON_ABNORMAL_MOVE)
		Message = FText::FromString(TEXT("비정상적인 이동이 감지되어 접속이 종료되었습니다."));
	NetManager->ReturnToLogin(Message);
}

void FPacketHandler::Handle_SC_REVIVE(TSharedPtr<FNetworkSession>& session, Protocol::SC_REVIVE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleRevive(pkt.object_id(), pkt.pos_info(), pkt.hp(), pkt.correction_seq());
}

// ---- 포털(L5, D-203): 순간이동과 포털 목록 ----
void FPacketHandler::Handle_SC_TELEPORT(TSharedPtr<FNetworkSession>& session, Protocol::SC_TELEPORT_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleTeleport(pkt.object_id(), pkt.pos_info(), pkt.correction_seq());
}

void FPacketHandler::Handle_SC_PORTAL_LIST(TSharedPtr<FNetworkSession>& session, Protocol::SC_PORTAL_LIST_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandlePortalList(pkt);
}

// ---- Room 변경(DG3b·DG3c-2): Room이 바뀌었다(문 포털·사냥터 부활 = 같은 레벨, 던전 입장·퇴장 = 다른 레벨). ----
// 같은 레벨이면 뒤따라 본인 SC_ADD_OBJECT·포털 목록·주변 오브젝트가 오고, 다른 레벨이면 레벨을 열어 CS_ENTER_ROOM을 보낸 뒤에 온다.
void FPacketHandler::Handle_SC_ROOM_CHANGE(TSharedPtr<FNetworkSession>& session, Protocol::SC_ROOM_CHANGE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleRoomChange(pkt);
}

// SC_DUNGEON_STATE(DG3c): 던전에 들어온 직후 한 번(진행 중, 또는 이미 클리어면 남은 시간), 우두머리를 잡으면 안의 전원에게 한 번.
void FPacketHandler::Handle_SC_DUNGEON_STATE(TSharedPtr<FNetworkSession>& session, Protocol::SC_DUNGEON_STATE_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleDungeonState(pkt);
}

// SC_MOVE_RESULT(DG3b): 서버가 이동을 거부했다. 거부일 때만 온다.
static FText MoveResultText(Protocol::MoveResult Result)
{
	switch (Result)
	{
	case Protocol::MOVE_RESULT_DUNGEON_FULL:	return FText::FromString(TEXT("지금은 던전이 모두 사용 중입니다. 잠시 후 다시 입장해 주세요."));
	case Protocol::MOVE_RESULT_NOT_LEADER:	return FText::FromString(TEXT("파티장만 입장할 수 있습니다."));
	case Protocol::MOVE_RESULT_DUNGEON_CLEARED:	return FText::FromString(TEXT("이미 클리어한 던전입니다."));
	case Protocol::MOVE_RESULT_TIMEOUT:		return FText::FromString(TEXT("이동하지 못했습니다. 잠시 후 다시 시도해 주세요."));
	case Protocol::MOVE_RESULT_NOT_AVAILABLE:	return FText::FromString(TEXT("지금은 갈 수 없는 곳입니다."));
	default:							return FText::FromString(TEXT("이동하지 못했습니다."));
	}
}

void FPacketHandler::Handle_SC_MOVE_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_MOVE_RESULT_PACKET& pkt)
{
	ShowRejectNotice(session, MoveResultText(pkt.result()));
}

void FPacketHandler::Handle_SC_CHANGE_EQUIP(TSharedPtr<FNetworkSession>& session, Protocol::SC_CHANGE_EQUIP_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleChangeEquip(pkt.object_id(), pkt.part(), pkt.item_id(), pkt.stat());
}

void FPacketHandler::Handle_SC_SKILL_AIM(TSharedPtr<FNetworkSession>& session, Protocol::SC_SKILL_AIM_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleSkillAim(pkt.object_id(), pkt.skill_id(), pkt.active(), pkt.seq());
}

void FPacketHandler::Handle_SC_CHANGE_EQUIP_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_CHANGE_EQUIP_RESULT_PACKET& pkt)
{
	// 성공은 SC_CHANGE_EQUIP 방송으로 오므로 이 패킷은 거부일 때만 온다.
	UE_LOG(LogJMNet, Log, TEXT("ChangeEquip rejected: result=%d part=%d item=%d dbId=%lld"), static_cast<int32>(pkt.result()), static_cast<int32>(pkt.part()), pkt.item_id(), static_cast<int64>(pkt.item_db_id()));
	// 진행 중인 다른 아이템 작업 때문에 거부된 것(BUSY)은 다시 시도하면 되므로 문구를 띄우지 않는다.
	if (pkt.result() == Protocol::EQUIP_RESULT_BUSY) return;
	ShowRejectNotice(session, EquipResultText(pkt.result()));
}

void FPacketHandler::Handle_SC_INVENTORY(TSharedPtr<FNetworkSession>& session, Protocol::SC_INVENTORY_PACKET& pkt)
{
	if (UJMInventoryManager* Inventory = GetInventoryManager(session))
		Inventory->HandleInventory(pkt);
}

void FPacketHandler::Handle_SC_INVENTORY_UPDATE(TSharedPtr<FNetworkSession>& session, Protocol::SC_INVENTORY_UPDATE_PACKET& pkt)
{
	if (UJMInventoryManager* Inventory = GetInventoryManager(session))
		Inventory->HandleInventoryUpdate(pkt);
}

void FPacketHandler::Handle_SC_USE_ITEM(TSharedPtr<FNetworkSession>& session, Protocol::SC_USE_ITEM_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleUseItem(pkt.object_id(), pkt.item_id(), pkt.hp(), pkt.cooldown_ms());
}

void FPacketHandler::Handle_SC_CHANGE_HP(TSharedPtr<FNetworkSession>& session, Protocol::SC_CHANGE_HP_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleChangeHp(pkt.object_id(), pkt.hp());
}

// ---- 성장·MP(A2.3b, D-254): 서버 값을 내 캐릭터(레벨업은 그 오브젝트)의 ObjectInfo에 반영만 한다. HUD 경험치·MP 표시는 다음 항목 ----
void FPacketHandler::Handle_SC_GAIN_EXP(TSharedPtr<FNetworkSession>& session, Protocol::SC_GAIN_EXP_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleGainExp(static_cast<int64>(pkt.exp()), static_cast<int64>(pkt.gained()));
}

void FPacketHandler::Handle_SC_LEVEL_UP(TSharedPtr<FNetworkSession>& session, Protocol::SC_LEVEL_UP_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleLevelUp(pkt.object_id(), pkt.level(), pkt.stat());
}

void FPacketHandler::Handle_SC_CHANGE_MP(TSharedPtr<FNetworkSession>& session, Protocol::SC_CHANGE_MP_PACKET& pkt)
{
	if (UJMObjectManager* ObjectManager = GetObjectManager(session))
		ObjectManager->HandleChangeMp(pkt.mp());
}

void FPacketHandler::Handle_SC_ITEM_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_ITEM_RESULT_PACKET& pkt)
{
	// 성공은 SC_INVENTORY_UPDATE로 오므로 이 패킷은 거부일 때만 온다.
	UE_LOG(LogJMNet, Log, TEXT("Item request rejected: request=%d result=%d"), static_cast<int32>(pkt.request()), static_cast<int32>(pkt.result()));
	if (pkt.result() == Protocol::ITEM_RESULT_BUSY || pkt.result() == Protocol::ITEM_RESULT_TOO_FREQUENT) return;
	// 상점 요청(L4)은 같은 결과 코드라도 뜻이 다른 것이 있다: IN_TRADE = 1:1 거래 중에는 상점 전체를 쓸 수 없음(D-201), NO_ITEM = 상점·품목·수량 오류.
	const bool bShopRequest = pkt.request() == Protocol::CS_SHOP_OPEN || pkt.request() == Protocol::CS_SHOP_BUY || pkt.request() == Protocol::CS_SHOP_SELL;
	if (bShopRequest && pkt.result() == Protocol::ITEM_RESULT_IN_TRADE)
	{
		ShowSystemMessage(session, FText::FromString(TEXT("거래 중에는 상점을 이용할 수 없습니다.")));
		return;
	}
	if (bShopRequest && pkt.result() == Protocol::ITEM_RESULT_NO_ITEM)
	{
		ShowSystemMessage(session, FText::FromString(TEXT("아이템과 수량을 확인하세요.")));
		return;
	}
	const bool bCombatRequest = pkt.request() == Protocol::CS_USE_ITEM || pkt.request() == Protocol::CS_PICKUP_ITEM || pkt.request() == Protocol::CS_DROP_ITEM;
	if (bCombatRequest) ShowRejectNotice(session, ItemResultText(pkt.result()));
	else ShowSystemMessage(session, ItemResultText(pkt.result()));
}

// ---- 상점 NPC(L4): 품목을 받아 창을 띄우는 일은 UJMShopManager가 맡는다 ----
void FPacketHandler::Handle_SC_SHOP_OPEN(TSharedPtr<FNetworkSession>& session, Protocol::SC_SHOP_OPEN_PACKET& pkt)
{
	UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
	UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
	if (UJMShopManager* Shop = GameInstance ? GameInstance->GetSubsystem<UJMShopManager>() : nullptr) Shop->HandleOpen(pkt);
}

// ---- 1:1 거래(A6.3a): 상태·안내는 UJMTradeManager가 맡는다 ----
namespace
{
	UJMTradeManager* GetTradeManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMTradeManager>() : nullptr;
	}
}

void FPacketHandler::Handle_SC_TRADE_REQUEST(TSharedPtr<FNetworkSession>& session, Protocol::SC_TRADE_REQUEST_PACKET& pkt)
{
	if (UJMTradeManager* Trade = GetTradeManager(session)) Trade->HandleRequest(pkt);
}

void FPacketHandler::Handle_SC_TRADE_STATE(TSharedPtr<FNetworkSession>& session, Protocol::SC_TRADE_STATE_PACKET& pkt)
{
	if (UJMTradeManager* Trade = GetTradeManager(session)) Trade->HandleState(pkt);
}

void FPacketHandler::Handle_SC_TRADE_END(TSharedPtr<FNetworkSession>& session, Protocol::SC_TRADE_END_PACKET& pkt)
{
	if (UJMTradeManager* Trade = GetTradeManager(session)) Trade->HandleEnd(pkt.result());
}

void FPacketHandler::Handle_SC_TRADE_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_TRADE_RESULT_PACKET& pkt)
{
	if (UJMTradeManager* Trade = GetTradeManager(session)) Trade->HandleResult(pkt.request(), pkt.result());
}

// ---- 파티(DG2): 상태·안내는 UJMPartyManager가 맡는다 ----
namespace
{
	UJMPartyManager* GetPartyManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMPartyManager>() : nullptr;
	}
}

void FPacketHandler::Handle_SC_PARTY_INVITE(TSharedPtr<FNetworkSession>& session, Protocol::SC_PARTY_INVITE_PACKET& pkt)
{
	if (UJMPartyManager* Party = GetPartyManager(session)) Party->HandleInvite(pkt);
}

void FPacketHandler::Handle_SC_PARTY_STATE(TSharedPtr<FNetworkSession>& session, Protocol::SC_PARTY_STATE_PACKET& pkt)
{
	if (UJMPartyManager* Party = GetPartyManager(session)) Party->HandleState(pkt);
}

void FPacketHandler::Handle_SC_PARTY_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_PARTY_RESULT_PACKET& pkt)
{
	if (UJMPartyManager* Party = GetPartyManager(session)) Party->HandleResult(pkt.request(), pkt.result());
}

void FPacketHandler::Handle_SC_CHAT(TSharedPtr<FNetworkSession>& session, Protocol::SC_CHAT_PACKET& pkt)
{
	UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
	UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
	UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
	if (UIManager) UIManager->AddChatLine(UTF8_TO_TCHAR(pkt.sender_name().c_str()), UTF8_TO_TCHAR(pkt.message().c_str()));
}

// ---- 경매장(A6.3b): 검색 결과·내 등록·수령함의 사본과 결과 안내는 UJMAuctionManager가 맡는다 ----
namespace
{
	UJMAuctionManager* GetAuctionManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMAuctionManager>() : nullptr;
	}
}

void FPacketHandler::Handle_SC_AUCTION_LIST(TSharedPtr<FNetworkSession>& session, Protocol::SC_AUCTION_LIST_PACKET& pkt)
{
	if (UJMAuctionManager* Auction = GetAuctionManager(session)) Auction->HandleList(pkt);
}

void FPacketHandler::Handle_SC_AUCTION_MY(TSharedPtr<FNetworkSession>& session, Protocol::SC_AUCTION_MY_PACKET& pkt)
{
	if (UJMAuctionManager* Auction = GetAuctionManager(session)) Auction->HandleMy(pkt);
}

void FPacketHandler::Handle_SC_AUCTION_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_AUCTION_RESULT_PACKET& pkt)
{
	if (UJMAuctionManager* Auction = GetAuctionManager(session)) Auction->HandleResult(pkt);
}

// ---- 퀘스트(Q1, D-261·D-264): 서버가 보낸 내 퀘스트의 사본과 거부 안내는 UJMQuestManager가 맡는다 ----
namespace
{
	UJMQuestManager* GetQuestManager(const TSharedPtr<FNetworkSession>& session)
	{
		UJMNetworkManager* NetManager = session ? session->OwnerNetwork.Get() : nullptr;
		UGameInstance* GameInstance = NetManager ? NetManager->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UJMQuestManager>() : nullptr;
	}
}

void FPacketHandler::Handle_SC_QUEST_LIST(TSharedPtr<FNetworkSession>& session, Protocol::SC_QUEST_LIST_PACKET& pkt)
{
	// 처음 방에 들어온 직후 한 번(받은 퀘스트 전부 — 진행 중 + 완료, 비어 있어도 온다)
	if (UJMQuestManager* Quest = GetQuestManager(session)) Quest->HandleList(pkt);
}

void FPacketHandler::Handle_SC_QUEST_UPDATE(TSharedPtr<FNetworkSession>& session, Protocol::SC_QUEST_UPDATE_PACKET& pkt)
{
	// 수락(ACTIVE, 0) · 처치 인정(progress 증가) · 완료(COMPLETED)
	if (UJMQuestManager* Quest = GetQuestManager(session)) Quest->HandleUpdate(pkt.quest());
}

void FPacketHandler::Handle_SC_QUEST_RESULT(TSharedPtr<FNetworkSession>& session, Protocol::SC_QUEST_RESULT_PACKET& pkt)
{
	// 성공은 SC_QUEST_UPDATE로 오므로 이 패킷은 거부일 때만 온다.
	if (UJMQuestManager* Quest = GetQuestManager(session)) Quest->HandleResult(pkt.quest_id(), pkt.result());
}

void FPacketHandler::Handle_SC_MAIL_NOTICE(TSharedPtr<FNetworkSession>& session, Protocol::SC_MAIL_NOTICE_PACKET& pkt)
{
	// 수령함에 받을 것이 있다(D-262): SALE_GOLD(내 등록이 팔림) · EXPIRED(만료 반환) · NONE(로그인 때 수령함이 비어 있지 않음)
	if (UJMAuctionManager* Auction = GetAuctionManager(session)) Auction->HandleMailNotice(pkt);
}
