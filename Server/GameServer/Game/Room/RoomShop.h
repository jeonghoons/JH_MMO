#pragma once
#include "pch.h"

class Room;
struct ItemOpContext;

// 상점 NPC(L4, D-201·D-202): 품목·구매·판매 요청과 그 결과 반영.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomShop
{
public:
	explicit RoomShop(Room& room) : _room(room) {}

	// ---- 상점 NPC (L4, D-201·D-202 — Docs/Server/ItemsTrade.md "상점과 마을 NPC") ----
	// 서버에 "상점을 연 상태"는 없다. 세 요청 모두 매번 방 안 → 더미 봇 아님 → 생존 → 요청 간격·진행 중인 작업 → 거래 중 아님 → NPC·상점 존재 → 거리를 본다.
	// 품목 요청: SC_SHOP_OPEN(품목·구매가). DB를 쓰지 않는다.
	void PlayerShopOpen(shared_ptr<Player> player, int npcId);
	// 구매: 품목 → 수량 → 골드 → 빈 칸(덜 찬 스택 먼저)을 검증하고 줍기와 같은 쿼리로 아이템 추가 + 골드 차감을 한 트랜잭션에 한다.
	void PlayerShopBuy(shared_ptr<Player> player, int npcId, int itemId, int count);
	// 판매: 인벤토리 위치의 내 행 → 수량(스택 일부 가능) → SellPrice > 0 → 골드 상한을 검증하고 행 삭제(또는 수량 감소) + 골드 증액을 한 트랜잭션에 한다.
	void PlayerShopSell(shared_ptr<Player> player, int npcId, int64_t itemDbId, int count);

	// ShopBuy·ShopSell 결과 반영(RoomItems::ApplyItemOpResult가 부른다)
	void ApplyBuyResult(ItemOpContext& ctx);
	void ApplySellResult(ItemOpContext& ctx);

private:
	Room& _room;
	// 상점 요청 공통 검증. 통과하면 SUCCESS와 함께 outNpc를 채운다. needItemOp = false(품목 요청)면 진행 중인 작업(BUSY)은 보지 않는다.
	Protocol::ItemResult CheckShopRequest(const shared_ptr<Player>& player, int npcId, bool needItemOp, shared_ptr<TownNpc>& outNpc);
};
