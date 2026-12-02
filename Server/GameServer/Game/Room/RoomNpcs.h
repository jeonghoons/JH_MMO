#pragma once
#include "pch.h"

class Room;

// 마을 NPC(L4): 마커로 배치, 목록, NPC 시야. Room::_objects에 넣지 않는다(TownNpc.h).
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomNpcs
{
public:
	explicit RoomNpcs(Room& room) : _room(room) {}

	// ---- 마을 NPC (L4) ----
	// 맵의 Npc 마커 + NpcTable로 NPC를 놓는다(InitRoom). 마커의 종류가 NpcTable에 없으면 그 마커는 건너뛰고 ERROR를 남긴다.
	void SpawnTownNpcs();
	shared_ptr<TownNpc> GetNpc(int npcId) const;
	// 플레이어의 NPC 시야(Player::npcView)를 지금 위치 기준으로 맞춘다(드랍과 같은 반경: 들어옴 <= R, 나감 > R+H).
	// NPC는 움직이지 않고 수가 적어 색인 없이 거리로 본다. **UpdateDropView를 부르는 곳에서 함께 부른다.**
	void UpdateNpcView(const shared_ptr<Player>& player);

	// Room::Close: NPC를 버린다
	void Clear() { _npcs.clear(); }

private:
	Room& _room;
	// 마을 NPC(L4). _objects에는 넣지 않는다(TownNpc.h). id = NPC_ID_BEGIN부터
	unordered_map<int, shared_ptr<TownNpc>> _npcs;
};
