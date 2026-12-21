#include "pch.h"
#include "Game/Room/RoomNpcs.h"
#include "Game/Room/Room.h"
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

// ---------------------------------------------------------------------------------------------------------------
// 마을 NPC·상점 (L4, D-201·D-202 — Docs/Server/ItemsTrade.md "상점과 마을 NPC")
// ---------------------------------------------------------------------------------------------------------------
void RoomNpcs::SpawnTownNpcs()
{
	int nextId = NPC_ID_BEGIN;
	for (const NpcSpawnPoint& spawn : _room._gameMap.GetNpcSpawns())
	{
		if (!_room._gameMap.InArea(spawn.Area)) continue;   // 다른 구역 Room의 NPC(DG3b)
		const NpcData* data = DataManager::GetNpcData(spawn.NpcTemplateId);
		if (data == nullptr)
		{
			// 방은 실행 중에도 만들어지므로 서버를 멈추지 않고 ERROR만 남긴다(몬스터 스폰과 같은 규칙).
			LOG_ERROR("Room", "Npc 마커 {} 의 npcTemplateId {} 가 NpcTable에 없어 놓지 않습니다", spawn.PointId, spawn.NpcTemplateId);
			continue;
		}
		// 마커는 지면보다 높게 놓이므로 걷는 영역(지면 높이) 위로 맞춘다. 걷는 영역 밖이면 마커 위치를 그대로 쓰고 경고한다(플레이어가 다가갈 수 없을 수 있음).
		MapPosition pos = spawn.Pos;
		Protocol::PositionInfo adjusted;
		adjusted.set_x(pos.X);
		adjusted.set_y(pos.Y);
		adjusted.set_z(pos.Z);
		NavmeshManager* nav = _room.GetNavManager();
		if (nav != nullptr && nav->AdjustPositionToNavMesh(adjusted))
		{
			pos.X = adjusted.x();
			pos.Y = adjusted.y();
			pos.Z = adjusted.z();
		}
		else
		{
			LOG_WARN("Room", "Npc 마커 {} 가 걷는 영역 위가 아닙니다 ({:.0f}, {:.0f}, {:.0f})", spawn.PointId, pos.X, pos.Y, pos.Z);
		}
		const shared_ptr<TownNpc> npc = make_shared<TownNpc>(nextId++, *data, pos);
		LOG_INFO("Room", "마을 NPC 배치: id {} 종류 {} 상점 {} 위치 ({:.0f}, {:.0f}, {:.0f})", npc->GetId(), data->templateId, data->shopId, pos.X, pos.Y, pos.Z);
		npc->SetOwnerRoom(_room.shared_from_this());
		_npcs[npc->GetId()] = npc;
	}
	if (!_npcs.empty())
		LOG_INFO("Room", "마을 NPC: 마커 {}곳, 배치 {}명", _room._gameMap.GetNpcSpawns().size(), _npcs.size());
}

shared_ptr<TownNpc> RoomNpcs::GetNpc(int npcId) const
{
	auto it = _npcs.find(npcId);
	return it != _npcs.end() ? it->second : nullptr;
}

void RoomNpcs::UpdateNpcView(const shared_ptr<Player>& player)
{
	if (_npcs.empty()) return;

	shared_ptr<Session> session = player->GetSession();
	const Protocol::PositionInfo& pos = player->GetPosition();
	const float rIn = _room._gameMap.GetViewRadius();
	const float rOut = rIn + _room._gameMap.GetViewHysteresis();

	for (const auto& [npcId, npc] : _npcs)
	{
		const Protocol::PositionInfo& npcPos = npc->GetPosition();
		const float dx = npcPos.x() - pos.x(), dy = npcPos.y() - pos.y();
		const float distSq = dx * dx + dy * dy;
		if (player->npcView.count(npcId))
		{
			// 나감: R ~ R+H 사이는 그대로 둔다(경계 깜빡임 방지).
			if (distSq <= rOut * rOut) continue;
			player->npcView.erase(npcId);
			if (session) session->Send(PacketSerializer::MAKE_SC_REMOVE_OBJECT(npcId));
		}
		else if (distSq <= rIn * rIn)
		{
			player->npcView.insert(npcId);
			if (session) session->Send(PacketSerializer::MAKE_SC_ADD_OBJECT(npc));
		}
	}
}
