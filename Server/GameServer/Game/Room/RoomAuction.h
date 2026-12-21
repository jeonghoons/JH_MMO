#pragma once
#include "pch.h"

class Room;
struct ItemOpContext;

// 경매장(A4.3, D-159·D-234·D-235): 검색·내 목록·등록·구매·취소·수령 요청과 그 결과 반영. 목록은 AuctionService.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomAuction
{
public:
	explicit RoomAuction(Room& room) : _room(room) {}

	// ---- 경매장 (A4.3, D-159·D-234·D-235 — Docs/Server/Auction.md "서비스와 Room") ----
	// 쓰는 곳(D-234): 검색·구매·내 목록은 던전 밖 어디서나, 등록·취소·수령은 경매 NPC(TownNpc::IsAuction) 근처에서만.
	// 결과는 본인에게 SC_AUCTION_RESULT(성공·거부 모두), 아이템·골드 변화는 SC_INVENTORY_UPDATE.
	// 검색·내 목록: 여기서는 검증만 하고 경매 서비스가 세션에 직접 답한다(itemOp를 쓰지 않는다). 더미 봇도 검색은 할 수 있다.
	// 검색(D-281): query SEARCH = keyword(PacketHandler가 정리)로 새로 찾고 기억 — 간격 AuctionSearchIntervalMs,
	//   SORT·MORE = 기억한 검색어로 — 간격 AuctionActionIntervalMs. slot(필터)은 지금 0만.
	void PlayerAuctionSearch(shared_ptr<Player> player, int slot, Protocol::AuctionQuery query, wstring keyword, Protocol::AuctionSort sort, bool desc, int64_t cursorKey, int64_t cursorId);
	void PlayerAuctionMy(shared_ptr<Player> player);
	// 등록·구매·취소: 검증하고 itemOp를 켠 뒤 경매 서비스로 보낸다(StartItemOp) → 서비스가 목록으로 검증 → DB → 서비스 → OnItemOpDone.
	// 등록 값은 1개당 가격(D-281 — 총액 = 단가 × 수량 ≤ GoldMax), 구매는 수량을 골라 일부만 살 수 있다.
	void PlayerAuctionRegister(shared_ptr<Player> player, int npcId, int64_t itemDbId, int count, int64_t unitPrice);
	void PlayerAuctionBuy(shared_ptr<Player> player, int64_t listingId, int count);
	void PlayerAuctionCancel(shared_ptr<Player> player, int npcId, int64_t listingId);
	// 수령: 서비스를 거치지 않고 Room → DB → Room. 우편 내용(아이템인지 골드인지)은 DB가 읽어 판단한다 — 여기서는 들어갈 빈 칸만 골라 보낸다.
	void PlayerMailClaim(shared_ptr<Player> player, int npcId, int64_t mailId);

	// AuctionRegister·AuctionBuy·AuctionCancel·MailClaim 결과 반영(RoomItems::ApplyItemOpResult가 부른다)
	void ApplyResult(ItemOpContext& ctx);

private:
	Room& _room;
	// ---- 경매장(A4.3) ----
	enum class AuctionRequest
	{
		Search,      // 검색: 요청 간격은 부르는 쪽이 query 종류로 본다(D-281). 더미 봇 허용
		My,          // 내 등록 + 수령함 조회: 경매 요청 간격(auctionAction)
		Change,      // 구매: 경매 요청 간격 + 아이템 요청 공통 검사(요청 간격·진행 중인 작업·Room 이동)
		NpcChange,   // 등록·취소·수령: Change + 경매 NPC 존재·이용 거리(EconomyTable.ShopRangeCm)
	};
	// 경매 요청 공통 검증: 방 안 → 더미 봇(검색만 허용) → 생존 → 던전 아님 → 요청 간격(·진행 중인 작업) → 경매 NPC·거리. 통과하면 SUCCESS.
	Protocol::AuctionResult CheckAuctionRequest(const shared_ptr<Player>& player, AuctionRequest kind, int npcId);
};
