#pragma once
#include "pch.h"

class Room;

// 성장: 처치 경험치·레벨업 알림, MP·HP 자연 회복.
// Room이 값처럼 하나 가진 부품이다(CC8, D-329). 모든 함수는 그 Room의 잡 스레드에서만 실행되고, Room의 목록은 _room으로 읽는다.
// 생성자에서는 Room&만 저장한다(Room이 아직 만들어지는 중이라 shared_from_this를 쓸 수 없음).
class RoomGrowth
{
public:
	explicit RoomGrowth(Room& room) : _room(room) {}

	// ---- 성장·MP(A2.3b, D-253·D-254) ----
	// 몬스터 처치를 인정받는 사람(Monster::OnDead가 한 번 계산해 경험치·퀘스트 처치 인정이 함께 쓴다). 맨 앞 = 막타 플레이어(이 방에 있고 더미 봇이 아님 —
	// 드랍 소유권과 같은 규칙), 그 뒤 = 같은 파티(≠0)·막타의 시야(_viewList) 안·살아 있는 이 방의 파티원(더미 봇 제외).
	// 막타를 알 수 없거나(투사체가 날아가는 동안 퇴장) 더미 봇이면 빈 목록.
	vector<shared_ptr<Player>> GetKillReceivers(const shared_ptr<Character>& killer);
	// 몬스터 처치 경험치(드랍 롤 전에 같은 Room 잡 안에서 부른다). receivers = GetKillReceivers.
	// n명이면 한 사람 몫 = floor(MonsterTable.Exp × (1 + 0.1 × (n − 1)) / n).
	void GrantKillExp(const vector<shared_ptr<Player>>& receivers, int monsterTemplateId);
	// 경험치를 더하고(Player::AddExp) 알린다: 레벨이 오르면 SC_LEVEL_UP(AOI, 본인 포함) + 명부 레벨 갱신(WorldService), 항상 본인에게 SC_GAIN_EXP.
	void ApplyExpGain(const shared_ptr<Player>& player, int64_t amount);
	// 1초에 한 번(Update): 살아 있는 플레이어의 MP(초당 최대치의 1%·전투 밖 5%)와 HP(전투 밖에서만 5초마다 20%) 자연 회복.
	// 값이 바뀐 때만 MP는 본인에게 SC_CHANGE_MP, HP는 AOI(본인 포함)에 SC_CHANGE_HP.
	void UpdateRegen(long long nowMs);

private:
	Room& _room;
};
