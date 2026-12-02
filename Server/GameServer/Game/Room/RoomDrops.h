#pragma once
#include "pch.h"

class Room;

// 바닥 드랍(A3.4, D-157): 목록·생성·소멸·드랍 시야. 드랍은 Room::_objects에 넣지 않는다(DropItem.h).
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomDrops
{
public:
	explicit RoomDrops(Room& room) : _room(room) {}

	// ---- 바닥 드랍(A3.4, D-157) ----
	// 몬스터가 죽었을 때 DropTable을 굴려 걸린 행마다 사망 지점 DropScatterCm 안(내비메시 위)에 드랍을 하나씩 만든다.
	// attacker(막타)가 개별 계정 플레이어면 DropOwnerSec 동안 소유권을 준다. nullptr(투사체가 날아가는 동안 퇴장)·더미 봇이면 소유권 없음.
	void SpawnMonsterDrops(int monsterTemplateId, Protocol::PositionInfo pos, shared_ptr<Character> attacker);
	// 드랍 하나를 만들어 주변 플레이어에게 SC_ADD_OBJECT를 보낸다. itemId 0 = 골드. ownerUID 0 = 소유권 없음.
	// MaxDropsPerRoom에 닿으면 가장 오래된 것부터 지운 뒤 만든다. DropLifeSec 뒤 소멸을 예약한다.
	shared_ptr<DropItem> CreateDrop(int itemId, int64_t count, const Protocol::PositionInfo& pos, int64_t ownerUID, int ownerPartyId = 0);
	// 드랍을 지우고 보고 있던 플레이어에게 SC_REMOVE_OBJECT를 보낸다(소멸·상한·줍기 공용). 없는 id면 false.
	bool RemoveDrop(int dropId);
	// 소멸 예약(ReserveJob)이 부른다. 이미 없거나(주움), 그 id의 새 드랍이거나, 줍는 중이면 아무것도 하지 않는다.
	void ExpireDrop(int dropId);
	shared_ptr<DropItem> GetDrop(int dropId) const
	{
		auto it = _drops.find(dropId);
		return it != _drops.end() ? it->second : nullptr;
	}
	// 플레이어의 드랍 시야(Player::dropView)를 지금 위치 기준으로 맞춘다: 반경 R 안에 새로 들어온 드랍은 SC_ADD_OBJECT,
	// R+H 밖으로 멀어진 드랍은 SC_REMOVE_OBJECT. 플레이어 위치가 바뀌는 곳(PlayerMove·PlayerRevive)과 입장 때 부른다.
	void UpdateDropView(const shared_ptr<Player>& player);
	int NextDropId();
	// Room::Close: 남은 드랍 수(지표 감소용)와 비우기. 보고 있는 사람이 없을 때만 부른다
	size_t Count() const { return _drops.size(); }
	void Clear() { _drops.clear(); _dropOrder.clear(); }

private:
	Room& _room;
	// 바닥 드랍. _objects에는 넣지 않는다(DropItem.h). id = DROP_ID_BEGIN부터(플레이어 = 세션 번호, 몬스터 = 100001~ 과 겹치지 않음)
	unordered_map<int, shared_ptr<DropItem>> _drops;
	deque<int> _dropOrder;   // 만든 순서(상한을 넘으면 앞에서부터 지운다). 이미 사라진 id는 앞에서 걷어 낸다
	int _nextDropId = 0;
};
