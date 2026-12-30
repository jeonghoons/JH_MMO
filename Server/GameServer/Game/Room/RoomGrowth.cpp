#include "pch.h"
#include "Game/Room/RoomGrowth.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomSaves.h"
#include "Network/Session.h"
#include "Packet/PacketHandler.h"
#include "Game/Object/Player.h"
#include "Game/Object/Monster.h"
#include "Game/Object/DropItem.h"
#include "Game/Object/TownNpc.h"
#include "Game/Combat/CombatProcessor.h"
#include "Data/ServerData.h"
#include "Utils/Metrics.h"
#include "Db/DatabaseWorker.h"
#include "Game/Auction/AuctionService.h"

vector<shared_ptr<Player>> RoomGrowth::GetKillReceivers(const shared_ptr<Character>& killer)
{
	vector<shared_ptr<Player>> receivers;

	// 막타: 이 방에 있는 개별 계정 플레이어만(드랍 소유권과 같은 규칙 — 더미 봇은 전원이 DB 한 행). 다른 Room으로 옮긴 공격자의 필드는 읽지 않는다.
	if (killer == nullptr || killer->GetType() != Protocol::ObjectType::OBJECT_TYPE_PLAYER) return receivers;
	const shared_ptr<Player> lastHitter = static_pointer_cast<Player>(killer);
	if (lastHitter->isDummy || !_room.IsInRoom(lastHitter)) return receivers;

	// 받는 사람 = 막타 + 같은 파티(≠0)·막타의 시야 안·살아 있는 이 방의 파티원(D-254). 시야 목록에는 이 방의 오브젝트만 있다.
	receivers.push_back(lastHitter);
	if (lastHitter->partyId != 0)
	{
		for (const int viewId : lastHitter->GetViewList())
		{
			const shared_ptr<Player> member = _room.Id2Player(viewId);
			if (member == nullptr || member == lastHitter || member->isDummy) continue;
			if (member->partyId != lastHitter->partyId || member->GetStat().IsDead()) continue;
			receivers.push_back(member);
		}
	}
	return receivers;
}

void RoomGrowth::GrantKillExp(const vector<shared_ptr<Player>>& receivers, int monsterTemplateId)
{
	const MonsterData* data = DataManager::GetMonsterData(monsterTemplateId);
	if (data == nullptr || data->exp <= 0 || receivers.empty()) return;

	// 한 사람 몫 = floor(경험치 × (1 + 0.1 × (n − 1)) / n) = floor(경험치 × (9 + n) / (10 × n)) — 정수로 계산한다
	const int64_t n = static_cast<int64_t>(receivers.size());
	const int64_t share = static_cast<int64_t>(data->exp) * (9 + n) / (10 * n);
	LOG_DEBUG("Exp", "처치 경험치 monster={} exp={} receivers={} share={}", monsterTemplateId, data->exp, n, share);
	for (const shared_ptr<Player>& receiver : receivers)
		ApplyExpGain(receiver, share);
}

void RoomGrowth::ApplyExpGain(const shared_ptr<Player>& player, int64_t amount)
{
	if (player == nullptr) return;
	const Player::ExpGain gain = player->AddExp(amount);

	if (gain.LeveledUp())
	{
		LOG_DEBUG("Exp", "레벨업 player={} {} → {}", player->GetId(), gain.oldLevel, gain.newLevel);
		player->hpRegenSec = 0;
		_room.BroadcastAOI(player, PacketSerializer::MAKE_SC_LEVEL_UP(player->GetId(), gain.newLevel, player->GetInfo().stat()), true);
		// 파티 창 레벨(DG2): 명부는 서비스 잡의 것이다 — 서비스가 갱신하고 파티원에게 SC_PARTY_STATE를 다시 보낸다.
		GWorld->PushJob(&WorldService::OnPlayerLevelChanged, player->GetId(), gain.newLevel);
		// 서버가 갑자기 꺼져도 레벨이 오르기 전으로 돌아가지 않게 바로 저장한다.
		_room.GetSaves().RequestProgressSave(player);
	}

	if (shared_ptr<Session> session = player->GetSession())
		session->Send(PacketSerializer::MAKE_SC_GAIN_EXP(player->GetExp(), gain.gained));
}

void RoomGrowth::UpdateRegen(long long nowMs)
{
	const EconomyData& economy = DataManager::GetEconomy();
	for (const auto& [id, player] : _room._players)
	{
		StatComponent& stat = player->GetStat();
		if (stat.IsDead()) { player->hpRegenSec = 0; continue; }
		const bool inCombat = player->IsInCombat(nowMs);

		// MP: 초당 최대치의 1%(전투 중)·5%(전투 밖), 가득 차면 멈춤. 바뀐 때만 본인에게
		const int mp = stat.GetMp(), maxMp = stat.GetMaxMp();
		if (mp < maxMp)
		{
			stat.SetMp(mp + RegenAmount(maxMp, inCombat ? economy.mpRegenPercentCombat : economy.mpRegenPercentIdle));
			if (shared_ptr<Session> session = player->GetSession())
				session->Send(PacketSerializer::MAKE_SC_CHANGE_MP(stat.GetMp()));
		}

		// HP: 전투 밖에서만, 덜 찬 채로 5초가 지날 때마다 최대치의 20%. 전투에 들어가면 센 시간을 버린다
		const int hp = stat.GetHp(), maxHp = stat.GetMaxHp();
		if (inCombat || hp >= maxHp) { player->hpRegenSec = 0; continue; }
		if (++player->hpRegenSec < economy.hpRegenIntervalSec) continue;
		player->hpRegenSec = 0;
		stat.OnHealed(RegenAmount(maxHp, economy.hpRegenPercent));
		_room.BroadcastAOI(player, PacketSerializer::MAKE_SC_CHANGE_HP(player->GetId(), stat.GetHp()), true);
	}
}
