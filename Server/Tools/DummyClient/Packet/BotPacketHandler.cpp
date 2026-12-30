// 서버 패킷을 봇 상태에 반영(옛 BotEngine.cpp에서 옮김, CC4b) — HandlePacket
#include "Bot/BotInternal.h"

namespace BotDetail
{
static void ApplyStat(Bot& b, const Protocol::StatInfo& stat)
{
	b.maxHp = stat.max_hp(); b.hp = stat.hp();
	b.maxMp = stat.max_mp(); b.mp = stat.mp();
	if (stat.move_speed() > 0.f) b.moveSpeed = stat.move_speed();
	if (stat.attack_speed() > 0.f) b.attackSpeed = stat.attack_speed();
}

void HandlePacket(Bot& b, SampleBuffer& samples, uint16_t id, const uint8_t* payload, int len)
{
	switch (id)
	{
	case Protocol::SC_LOGIN:
	{
		Protocol::SC_LOGIN_INFO_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		// 로그인 실패도 SC_LOGIN으로 온다. 실패면 object_info가 비어 있으므로 성공으로 세지 않는다.
		if (pkt.result() != Protocol::LOGIN_RESULT_SUCCESS)
		{
			GStat.loginFail.fetch_add(1);
			const int code = static_cast<int>(pkt.result());
			if (code >= 0 && code < BotCounters::LOGIN_RESULT_SLOTS) GStat.loginFailBy[code].fetch_add(1);
			if (b.index == 0) printf("[bot] bot0 login failed: %s\n", Protocol::LoginResult_Name(pkt.result()).c_str());
			b.loginFailed = true;   // 다음 루프에서 닫고 다시 시도한다(A5.2)
			return;
		}

		b.objectId = pkt.object_info().id();
		if (GBotObjectIds) GBotObjectIds[b.index].store(b.objectId);
		b.x = pkt.object_info().position().x();
		b.y = pkt.object_info().position().y();
		b.z = pkt.object_info().position().z();
		b.moveSpeed = pkt.object_info().stat().move_speed();
		b.attackSpeed = pkt.object_info().stat().attack_speed() > 0.f ? pkt.object_info().stat().attack_speed() : 1.f;
		b.level = max(1, pkt.object_info().level());
		ApplyStat(b, pkt.object_info().stat());
		b.retryCount = 0;
		GStat.loginOk.fetch_add(1);
		if (b.profile == BotProfile::Trade)
		{
			lock_guard<mutex> lock(GTradeIdsLock);
			GTradeObjectIds.insert(b.objectId);
		}
		if (b.index == 0)
		{
			const auto& s = pkt.object_info().stat();
			printf("[bot] bot0 login: id=%d playerType=%d maxHp=%d attack=%d attackSpeed=%.2f moveSpeed=%.1f pos=(%.0f, %.0f, %.0f)\n",
				b.objectId, static_cast<int>(pkt.object_info().player_type()), s.max_hp(), s.attack_damage(), s.attack_speed(), s.move_speed(),
				b.x, b.y, b.z);
		}
		{
			lock_guard<mutex> lock(samples.m);
			samples.loginUs.push_back(static_cast<uint32_t>(NowUs() - b.loginSentUs));
		}

		b.levelName = pkt.map_name();

		Protocol::CS_ENTER_ROOM_PACKET enter;
		enter.set_result(true);
		SendPacket(b, Protocol::CS_ENTER_ROOM, enter);

		b.state = BotState::InGame;
		const long long now = NowUs();
		// 봇들이 같은 순간에 몰리지 않도록 첫 전송 시각을 분산한다.
		b.nextMoveUs = now + (rand() % max(1, GConfig.moveIntervalMs)) * 1000LL;
		b.nextPingUs = now + (rand() % max(1, GConfig.pingIntervalMs)) * 1000LL;
		break;
	}
	case Protocol::SC_PONG:
	{
		Protocol::SC_PONG_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.pongRecv.fetch_add(1);
		lock_guard<mutex> lock(samples.m);
		samples.pingUs.push_back(static_cast<uint32_t>(NowUs() - pkt.client_time()));
		break;
	}
	case Protocol::SC_MOVE_BATCH:
	{
		// 다른 대상의 이동 묶음(P2, D-307). 위치를 따라가야 하는 봇(거래 상대·사냥 대상·시각화)만 파싱한다.
		GStat.moveBatchRecv.fetch_add(1);
		const bool trackPlayers = (b.profile == BotProfile::Trade);
		const bool trackMonsters = GConfig.trackWorld || IsHunter(b);
		if (!trackPlayers && !trackMonsters) return;
		Protocol::SC_MOVE_BATCH_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		for (const Protocol::MoveEntry& e : pkt.moves())
		{
			if (trackPlayers)
			{
				auto pit = b.players.find(e.id());
				if (pit != b.players.end()) { pit->second = { e.position().x(), e.position().y() }; continue; }
			}
			if (trackMonsters)
			{
				auto it = b.monsters.find(e.id());
				if (it != b.monsters.end()) it->second = { e.position().x(), e.position().y() };
			}
		}
		break;
	}
	case Protocol::SC_MOVE_OBJECT:
	{
		// 모든 이동 브로드캐스트를 파싱하면 비용이 크므로, object_info.id만 먼저 훑어서 내 것일 때만 파싱한다.
		// SC_MOVE_PACKET = { 1: object_info(LEN) { 1: id(varint) ... } }
		if (len < 4 || payload[0] != 0x0A || payload[2] != 0x08) return;
		uint32_t id = 0; int shift = 0; int i = 3;
		while (i < len && shift < 32) { id |= (payload[i] & 0x7F) << shift; if (!(payload[i++] & 0x80)) break; shift += 7; }
		if (static_cast<int>(id) != b.objectId)
		{
			// 거래 봇(A5.2)은 다가갈 상대의 위치를 알아야 한다
			if (b.profile == BotProfile::Trade)
			{
				auto pit = b.players.find(static_cast<int>(id));
				if (pit != b.players.end())
				{
					Protocol::SC_MOVE_PACKET pkt;
					if (pkt.ParseFromArray(payload, len))
						pit->second = { pkt.object_info().position().x(), pkt.object_info().position().y() };
				}
				return;
			}
			// 시각화 중이거나 사냥 봇(A5.2 — 움직이는 몬스터를 옛 위치로 노리면 TOO_FAR)이면 시야 안 몬스터의 이동도 따라간다.
			if (!GConfig.trackWorld && !IsHunter(b)) return;
			auto it = b.monsters.find(static_cast<int>(id));
			if (it == b.monsters.end()) return;
			Protocol::SC_MOVE_PACKET pkt;
			if (pkt.ParseFromArray(payload, len))
				it->second = { pkt.object_info().position().x(), pkt.object_info().position().y() };
			return;
		}

		Protocol::SC_MOVE_PACKET pkt;
		if (pkt.ParseFromArray(payload, len))
		{
			b.x = pkt.object_info().position().x();
			b.y = pkt.object_info().position().y();
			b.z = pkt.object_info().position().z();   // 서버가 아는 높이로 되돌린다(A5.1 — 전에는 버려서 틀린 z가 남았다)
			b.correctionSeq = pkt.correction_seq();
			b.pathValid = false;
			GStat.moveCorrected.fetch_add(1);
			b.moveFailures = min(b.moveFailures + 3, 8);
			b.hasGoal = false;   // 막혔으면 무작위 이동 목표를 새로 고른다
			// 서버가 벽 통과를 막으므로 직선으로 못 가는 스폰이 있다. 같은 목표로 여러 번 막히면 다른 스폰을 고른다.
			if (++b.blockedCount >= 6 && !HuntSpawns(b).empty())
			{
				LeaveHuntSpot(b);
				b.spawnTarget = rand() % static_cast<int>(HuntSpawns(b).size());
				b.blockedCount = 0;
			}
		}
		break;
	}
	case Protocol::SC_ADD_OBJECT:
	{
		// 몬스터 목록은 hunt 프로필과 시각화에서만 추적한다. 그 외에는 내 시작 위치를 받을 때까지만 본다.
		// --shop-interval이면 상점 NPC id를 알아야 하므로 계속 읽는다(L4).
		// A5.2: 사냥·줍기 봇은 몬스터·드랍, 거래 봇은 플레이어, 경매 봇은 경매 NPC를 기억한다
		if (!IsHunter(b) && !IsTownProfile(b) && !GConfig.trackWorld && GConfig.shopIntervalMs <= 0 && b.spawnKnown) return;
		Protocol::SC_ADD_OBJECT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.objectAdded.fetch_add(1);
		if (b.index == 0)
			printf("[bot] bot0 sees object id=%d type=%d playerType=%d template=%d pos=(%.0f,%.0f)\n", pkt.object_info().id(),
				static_cast<int>(pkt.object_info().object_type()), static_cast<int>(pkt.object_info().player_type()), pkt.object_info().template_id(),
				pkt.object_info().position().x(), pkt.object_info().position().y());
		// 로그인 응답의 위치는 0이고 실제 시작 위치는 입장 후 내 SC_ADD_OBJECT로 온다.
		if (b.state == BotState::InGame && pkt.object_info().id() == b.objectId && !b.spawnKnown)
		{
			b.spawnKnown = true;
			GStat.inGame.fetch_add(1);
			b.lastMoveSentUs = NowUs();
			if (b.firstConnectUs != 0)
			{
				lock_guard<mutex> lock(samples.m);
				samples.enterUs.push_back(static_cast<uint32_t>(min<long long>(UINT32_MAX, NowUs() - b.firstConnectUs)));
			}
			b.x = pkt.object_info().position().x();
			b.y = pkt.object_info().position().y();
			b.z = pkt.object_info().position().z();
		}
		if (pkt.object_info().object_type() == Protocol::OBJECT_TYPE_NPC)
		{
			const int tmpl = pkt.object_info().template_id();
			if (BotData::AuctionNpcTemplate() != 0 && tmpl == BotData::AuctionNpcTemplate())
			{
				b.auctionNpcId = pkt.object_info().id();
				b.auctionNpcX = pkt.object_info().position().x();
				b.auctionNpcY = pkt.object_info().position().y();
			}
			else if (tmpl != 0 && tmpl == BotData::QuestNpcTemplate())
				b.questNpcId = pkt.object_info().id();
			else if (BotData::ShopNpcTemplate() == 0 || tmpl == BotData::ShopNpcTemplate())
				b.shopNpcId = pkt.object_info().id();
		}
		if (pkt.object_info().object_type() == Protocol::OBJECT_TYPE_ITEM && PicksUpDrops(b))
		{
			GStat.dropSeen.fetch_add(1);
			const float dxp = pkt.object_info().position().x(), dyp = pkt.object_info().position().y();
			b.drops[pkt.object_info().id()] = { dxp, dyp, static_cast<float>(pkt.object_info().template_id()) };
			const long long now = NowUs();
			bool mine = false;
			long long killUs = 0;
			for (const Bot::Kill& k : b.recentKills)
				if (now - k.us < 3000000LL && (k.x - dxp) * (k.x - dxp) + (k.y - dyp) * (k.y - dyp) <= 400.f * 400.f) { mine = true; killUs = k.us; break; }
			if (mine && IsAdventurer(b)) b.dropNeedsExpUs[pkt.object_info().id()] = killUs - 500 * 1000LL;   // 경험치가 사망보다 조금 먼저 올 수 있다
			b.dropFreeAtUs[pkt.object_info().id()] = mine ? now : now + (BotData::DropOwnerSec() + 1) * 1000000LL;
		}
		if (pkt.object_info().object_type() == Protocol::OBJECT_TYPE_PLAYER && b.profile == BotProfile::Trade && pkt.object_info().id() != b.objectId)
			b.players[pkt.object_info().id()] = { pkt.object_info().position().x(), pkt.object_info().position().y() };
		if (pkt.object_info().object_type() == Protocol::OBJECT_TYPE_MONSTER)
		{
			GStat.monsterAdded.fetch_add(1);
			b.monsters[pkt.object_info().id()] = { pkt.object_info().position().x(), pkt.object_info().position().y() };
		}
		break;
	}
	case Protocol::SC_REMOVE_OBJECT:
	{
		Protocol::SC_REMOVE_OBJECT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (b.monsters.erase(pkt.object_id()) > 0) GStat.monsterRemoved.fetch_add(1);
		if (pkt.object_id() == b.shopNpcId) b.shopNpcId = 0;
		if (pkt.object_id() == b.auctionNpcId) b.auctionNpcId = 0;
		if (pkt.object_id() == b.questNpcId) b.questNpcId = 0;
		b.deadMonsters.erase(pkt.object_id());
		b.drops.erase(pkt.object_id());
		b.skipDrops.erase(pkt.object_id());
		b.dropFreeAtUs.erase(pkt.object_id());
		b.dropNeedsExpUs.erase(pkt.object_id());
		b.players.erase(pkt.object_id());
		if (pkt.object_id() == b.pickupTarget) b.pickupTarget = 0;
		if (pkt.object_id() == b.tradeTargetId) b.tradeTargetId = 0;
		break;
	}
	case Protocol::SC_DEAD:
	{
		Protocol::SC_DEAD_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (b.monsters.count(pkt.object_id()))
		{
			GStat.monsterDead.fetch_add(1);
			b.deadMonsters.insert(pkt.object_id());
			if (PicksUpDrops(b) && pkt.object_id() == b.lastTargetId)
			{
				const auto& pos = b.monsters[pkt.object_id()];
				if (b.recentKills.size() >= 4) b.recentKills.erase(b.recentKills.begin());
				b.recentKills.push_back({ pos.first, pos.second, NowUs() });
			}
		}
		else if (pkt.object_id() == b.objectId && !b.dead)
		{
			// 내가 죽었다. 대기 시간 + 여유 200ms 뒤에 부활을 요청한다(서버 시계 기준이라 조금 늦게 보낸다).
			b.dead = true;
			b.hp = 0;
			b.aiming = false;
			b.reviveAtUs = NowUs() + (pkt.revive_delay_ms() + 200) * 1000LL;
			GStat.selfDead.fetch_add(1);
		}
		break;
	}
	case Protocol::SC_REVIVE:
	{
		// 다른 사람의 부활은 파싱하지 않는다. SC_REVIVE_PACKET = { 1: object_id(varint) ... }
		Protocol::SC_REVIVE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() != b.objectId) break;
		b.dead = false;
		b.hp = pkt.hp();
		LeaveHuntSpot(b);
		b.x = pkt.pos_info().x();
		b.y = pkt.pos_info().y();
		b.z = pkt.pos_info().z();
		b.correctionSeq = pkt.correction_seq();
		b.pathValid = false;
		b.lastMoveSentUs = NowUs();   // 서버 이동 예산이 0에서 다시 모이므로 여기서부터 걸음을 잰다
		b.hasGoal = false;
		b.spawnTarget = -1;
		b.moveFailures = 0;
		GStat.selfRevived.fetch_add(1);
		if (b.index == 0) printf("[bot] bot0 revived: hp=%d pos=(%.0f, %.0f, %.0f) seq=%u\n", pkt.hp(), b.x, b.y, b.z, pkt.correction_seq());
		break;
	}
	case Protocol::SC_PORTAL_LIST:
	{
		// 포털 목록은 옵션과 무관하게 항상 받는다(사냥 봇의 마을 포털 판단에 쓴다, DG3b).
		Protocol::SC_PORTAL_LIST_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		b.portals.clear();
		for (const Protocol::PortalInfo& info : pkt.portals())
			b.portals.push_back({ info.x(), info.y(), static_cast<float>(info.portal_id()) });
		break;
	}
	case Protocol::SC_ROOM_CHANGE:
	{
		// 내 Room이 바뀌었다(문 포털, 부활, 시험 키의 사냥터 배치). 이전 Room의 몬스터·포털·상점 NPC는 버리고,
		// 뒤따르는 SC_ADD_OBJECT·SC_PORTAL_LIST로 다시 채운다. 죽은 상태(dead)는 건드리지 않는다(부활은 뒤따르는 SC_REVIVE).
		// 레벨이 바뀌면(던전 입장·퇴장, DG3c) 실제 클라이언트는 그 레벨을 연 뒤 CS_ENTER_ROOM을 보낸다 — 봇은 열 것이 없어 곧바로 보낸다.
		Protocol::SC_ROOM_CHANGE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.roomChange.fetch_add(1);
		if (pkt.map_name() != b.levelName)
		{
			b.levelName = pkt.map_name();
			Protocol::CS_ENTER_ROOM_PACKET loaded;
			loaded.set_result(true);
			SendPacket(b, Protocol::CS_ENTER_ROOM, loaded);
		}
		{
			const bool wasDungeon = b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON);
			const bool isDungeon = pkt.kind() == Protocol::ROOM_KIND_DUNGEON;
			if (isDungeon != wasDungeon) GStat.inDungeon.fetch_add(isDungeon ? 1 : -1);
			if (isDungeon)
			{
				GStat.dungeonEntered.fetch_add(1);
				b.trip = TripStage::None;   // 마을로 가던 중에 파티장을 따라 들어왔다 — 나온 뒤 다시 간다
				// Dungeon 봇은 클리어하면 서버가 내보내고, 못 깨면 8분 뒤 걸어 나온다
				constexpr int DUNGEON_GIVE_UP_SEC = 480;
				const int stayMs = (GConfig.dungeonStaySec == 0 && b.profile == BotProfile::Dungeon ? DUNGEON_GIVE_UP_SEC : GConfig.dungeonStaySec) * 1000;
				b.dungeonExitAtUs = stayMs > 0 ? NowUs() + (stayMs * 3 / 4 + rand() % (stayMs / 2 + 1)) * 1000LL : 0;
			}
			else
				b.dungeonExitAtUs = 0;
			b.nextDungeonEnterUs = NowUs() + 1500 * 1000LL;   // 포털 재사용 대기(1초) 뒤에 다시 요청
		}
		b.roomKind = static_cast<int>(pkt.kind());
		b.inField = (pkt.kind() == Protocol::ROOM_KIND_FIELD);
		b.monsters.clear();
		b.deadMonsters.clear();
		b.portals.clear();
		b.shopNpcId = 0;
		b.auctionNpcId = 0;
		b.questNpcId = 0;
		LeaveHuntSpot(b);
		b.drops.clear();
		b.skipDrops.clear();
		b.dropFreeAtUs.clear();
		b.dropNeedsExpUs.clear();
		b.recentKills.clear();
		b.pickupTarget = 0;
		b.players.clear();
		b.tradeTargetId = 0;
		b.moveLockUntilUs = 0;
		b.x = pkt.pos_info().x();
		b.y = pkt.pos_info().y();
		b.z = pkt.pos_info().z();
		b.correctionSeq = pkt.correction_seq();
		b.lastMoveSentUs = NowUs();
		b.hasGoal = false;
		b.spawnTarget = -1;
		b.blockedCount = 0;
		b.moveFailures = 0;
		b.aiming = false;             // Room이 바뀌면 조준은 서버에서도 풀린다
		b.pathValid = false;
		b.nextHuntPortalUs = 0;
		if (b.index == 0)
			printf("[bot] bot0 room change: kind=%d pos=(%.0f, %.0f, %.0f) seq=%u\n", static_cast<int>(pkt.kind()), b.x, b.y, b.z, pkt.correction_seq());
		break;
	}
	case Protocol::SC_DUNGEON_STATE:
	{
		Protocol::SC_DUNGEON_STATE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.state() == Protocol::DUNGEON_STATE_CLEARED) GStat.dungeonCleared.fetch_add(1);
		break;
	}
	case Protocol::SC_MOVE_RESULT:
	{
		// 이동(Room 이동) 거부. 본인에게만 온다. 사유별로 센다(TIMEOUT·NOT_AVAILABLE 포함).
		Protocol::SC_MOVE_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.moveRejected.fetch_add(1);
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 8) GStat.moveRejectedBy[code].fetch_add(1);
		break;
	}
	case Protocol::SC_PARTY_INVITE:
	{
		// 받은 초대는 모두 수락한다(--party-size 가 없어도 — 원시 소켓 시험이나 다른 봇의 초대).
		GStat.partyInviteRecv.fetch_add(1);
		Protocol::CS_PARTY_RESPOND_PACKET respond;
		respond.set_accept(true);
		SendPacket(b, Protocol::CS_PARTY_RESPOND, respond);
		break;
	}
	case Protocol::SC_PARTY_STATE:
	{
		Protocol::SC_PARTY_STATE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.partyStateRecv.fetch_add(1);
		const bool was = b.partyLeaderId != 0;
		b.partyLeaderId = pkt.members_size() > 0 ? pkt.leader_id() : 0;
		b.partyMembers.clear();
		for (const Protocol::PartyMember& member : pkt.members())
			b.partyMembers.insert(member.id());
		const bool is = b.partyLeaderId != 0;
		if (is != was) GStat.partyIn.fetch_add(is ? 1 : -1);
		break;
	}
	case Protocol::SC_PARTY_RESULT:
	{
		Protocol::SC_PARTY_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.partyResult.fetch_add(1);
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 16) GStat.partyResultBy[code].fetch_add(1);
		break;
	}
	case Protocol::SC_TELEPORT:
	{
		// 내 순간이동만 반영한다(다른 사람 것은 위치를 추적하지 않는다). 부활과 같이 위치·보정 순번에서 다시 시작.
		Protocol::SC_TELEPORT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() != b.objectId) break;
		b.x = pkt.pos_info().x();
		b.y = pkt.pos_info().y();
		b.z = pkt.pos_info().z();
		b.correctionSeq = pkt.correction_seq();
		b.lastMoveSentUs = NowUs();
		b.hasGoal = false;
		b.moveFailures = 0;
		b.pathValid = false;
		GStat.portalMoved.fetch_add(1);
		break;
	}
	case Protocol::SC_DAMAGE:
	{
		GStat.damageRecv.fetch_add(1);
		if (!IsAdventurer(b)) break;   // 물약을 쓰는 봇만 내 HP를 따라간다
		Protocol::SC_DAMAGE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.target_id() == b.objectId) b.hp = pkt.remain_hp();
		break;
	}
	case Protocol::SC_CHANGE_HP:
	{
		if (!IsAdventurer(b)) break;
		Protocol::SC_CHANGE_HP_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() == b.objectId) b.hp = pkt.hp();
		break;
	}
	case Protocol::SC_USE_ITEM:
	{
		if (!IsAdventurer(b)) break;
		Protocol::SC_USE_ITEM_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() == b.objectId) b.hp = pkt.hp();
		break;
	}
	// 받은 퀘스트(처음 입장 직후 전부, 그 뒤 바뀔 때마다)
	case Protocol::SC_QUEST_LIST:
	{
		Protocol::SC_QUEST_LIST_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		b.quests.clear();
		for (const Protocol::QuestInfo& quest : pkt.quests())
			b.quests[quest.quest_id()] = { static_cast<int>(quest.state()), quest.progress() };
		break;
	}
	case Protocol::SC_QUEST_UPDATE:
	{
		Protocol::SC_QUEST_UPDATE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const Protocol::QuestInfo& quest = pkt.quest();
		const bool completed = quest.state() == Protocol::QUEST_STATE_COMPLETED;
		const bool accepted = !completed && b.quests.count(quest.quest_id()) == 0;
		b.quests[quest.quest_id()] = { static_cast<int>(quest.state()), quest.progress() };
		if (accepted) GStat.questAccepted.fetch_add(1);
		if (completed) GStat.questCompleted.fetch_add(1);
		if ((accepted || completed) && b.itemAct == BotItemAct::Quest && quest.quest_id() == b.pendingQuestId) EndItemAct(b, samples, true);
		break;
	}
	case Protocol::SC_QUEST_RESULT:
	{
		Protocol::SC_QUEST_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 24) GStat.questRejectedBy[code].fetch_add(1);
		if (b.itemAct == BotItemAct::Quest) EndItemAct(b, samples, false);
		break;
	}
	case Protocol::SC_MONSTER_ATTACK:
	{
		GStat.monsterAttackRecv.fetch_add(1);
		// 경고 패턴 수는 사냥 프로필일 때만 센다(이동 측정의 봇 비용을 늘리지 않게)
		if (!IsHunter(b)) break;
		Protocol::SC_MONSTER_ATTACK_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.telegraph_ms() > 0) GStat.telegraphRecv.fetch_add(1);
		break;
	}
	case Protocol::SC_BOSS_PHASE:
		GStat.bossPhaseRecv.fetch_add(1);
		break;
	case Protocol::SC_PLAYER_ATTACK:
	{
		// 내 시전이 받아들여졌는지만 센다(사냥 프로필일 때만 파싱 — 이동 측정의 봇 비용을 늘리지 않게).
		if (!IsHunter(b)) break;
		Protocol::SC_PLAYER_ATTACK_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.attacker_id() == b.objectId && pkt.seq() != 0)
		{
			GStat.attackOk.fetch_add(1);
			// 서버 Character::BeginCast와 같은 계산(A5.2, D-299): 기본 공격(슬롯 0)만 AttackSpeed로 나눈다. 여유 50ms(서버 시계·전송 지연)
			if (const BotData::Skill* sk = BotData::FindSkill(pkt.skill_id()))
			{
				const float rate = sk->slot == 0 ? b.attackSpeed : 1.f;
				const long long now = NowUs();
				b.nextAttackUs = now + static_cast<long long>(sk->animMs / rate + 50) * 1000LL;
				b.moveLockUntilUs = now + static_cast<long long>(sk->moveLockMs / rate + 50) * 1000LL;
				b.lockProvisional = false;
				if (sk->slot >= 0 && sk->slot < 3) b.slotReadyUs[sk->slot] = now + (sk->cooldownMs + 100) * 1000LL;
			}
		}
		break;
	}
	case Protocol::SC_ATTACK_RESULT:
	{
		GStat.attackRejected.fetch_add(1);
		Protocol::SC_ATTACK_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 16) GStat.attackRejectedBy[code].fetch_add(1);
		// 거부된 시전은 잠그지 않는다(임시 잠금을 푼다, A5.2)
		if (b.lockProvisional) { b.moveLockUntilUs = 0; b.lockProvisional = false; }
		b.nextAttackUs = min(b.nextAttackUs, NowUs() + 300 * 1000LL);
		break;
	}
	case Protocol::SC_CHANGE_EQUIP:
	{
		Protocol::SC_CHANGE_EQUIP_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() == b.objectId)
		{
			GStat.equipOk.fetch_add(1);
			ApplyStat(b, pkt.stat());
			if (b.itemAct == BotItemAct::Equip) EndItemAct(b, samples, true);
		}
		break;
	}
	case Protocol::SC_CHANGE_EQUIP_RESULT:
	{
		GStat.equipRejected.fetch_add(1);
		Protocol::SC_CHANGE_EQUIP_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 16) GStat.equipRejectedBy[code].fetch_add(1);
		if (b.itemAct == BotItemAct::Equip) EndItemAct(b, samples, false);
		break;
	}
	case Protocol::SC_INVENTORY:
	{
		Protocol::SC_INVENTORY_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.inventoryRecv.fetch_add(1);
		b.items.clear();
		for (const Protocol::ItemInfo& item : pkt.items())
			b.items[item.item_db_id()] = { item.item_id(), static_cast<int>(item.equip_part()), item.count(), item.slot() };
		b.gold = pkt.gold();
		b.inventoryKnown = true;
		if (pkt.max_slots() > 0) b.maxSlots = pkt.max_slots();
		if (b.index == 0) printf("[bot] bot0 inventory: items=%d gold=%lld slots=%d\n", pkt.items_size(), static_cast<long long>(pkt.gold()), pkt.max_slots());
		break;
	}
	case Protocol::SC_INVENTORY_UPDATE:
	{
		Protocol::SC_INVENTORY_UPDATE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.inventoryUpdateRecv.fetch_add(1);
		for (const Protocol::ItemInfo& item : pkt.changed())
			b.items[item.item_db_id()] = { item.item_id(), static_cast<int>(item.equip_part()), item.count(), item.slot() };
		for (const long long removed : pkt.removed())
			b.items.erase(removed);
		b.gold = pkt.gold();
		// 서버는 아이템 작업을 1건씩 처리하므로 기다리던 요청의 결과다. 장착·퀘스트는 전용 응답으로 끝낸다
		if (b.itemOpPending && b.itemAct != BotItemAct::Equip && b.itemAct != BotItemAct::Quest)
		{
			// 드랍은 SC_REMOVE_OBJECT가 먼저 와서 pickupTarget이 지워져 있을 수 있다 — 요청 종류로 센다
			if (b.itemAct == BotItemAct::Pickup) GStat.pickupOk.fetch_add(1);
			b.pickupTarget = 0;
			EndItemAct(b, samples, true);
		}
		break;
	}
	case Protocol::SC_ITEM_RESULT:
	{
		Protocol::SC_ITEM_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.itemRejected.fetch_add(1);
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 24) GStat.itemRejectedBy[code].fetch_add(1);
		if (b.itemOpPending)
		{
			EndItemAct(b, samples, false);
			// 파티원이 줍는 중이면 잠시 뒤에 다시 본다(그사이 대개 사라진다)
			if (IsAdventurer(b) && pkt.request() == Protocol::CS_PICKUP_ITEM && (pkt.result() == Protocol::ITEM_RESULT_BUSY || pkt.result() == Protocol::ITEM_RESULT_TRY_LATER) && b.pickupTarget != 0)
				b.dropFreeAtUs[b.pickupTarget] = NowUs() + 1000 * 1000LL;
			// 남의 드랍·이미 사라짐·가득 참이면 그 드랍은 다시 줍지 않는다. 거리·간격·작업 중(BUSY)·밀림(TRY_LATER)은 다시 시도
			if (pkt.request() == Protocol::CS_PICKUP_ITEM && b.pickupTarget != 0 && pkt.result() != Protocol::ITEM_RESULT_TOO_FAR
				&& pkt.result() != Protocol::ITEM_RESULT_TOO_FREQUENT && pkt.result() != Protocol::ITEM_RESULT_BUSY && pkt.result() != Protocol::ITEM_RESULT_TRY_LATER)
				b.skipDrops.insert(b.pickupTarget);
			b.pickupTarget = 0;
		}
		break;
	}
	case Protocol::SC_SKILL_AIM:
	{
		Protocol::SC_SKILL_AIM_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.aimRecv.fetch_add(1);
		// 내 조준의 거부·시간 초과(seq가 최신일 때만)
		if (pkt.object_id() == b.objectId && !pkt.active() && pkt.seq() == b.aimSeq && b.aiming)
		{
			b.aiming = false;
			GStat.aimOwnOff.fetch_add(1);
		}
		break;
	}
	case Protocol::SC_CHAT:
		GStat.chatRecv.fetch_add(1);   // 방 전체 방송(Room::PlayerChat) — 받는 양이 채팅 봇 수 × 방 인원으로 커진다
		break;
	// ---- 1:1 거래(A5.2): 받은 요청은 거래 봇만 수락(5%는 거절), 그 밖의 봇은 거절한다
	case Protocol::SC_TRADE_REQUEST:
	{
		GStat.tradeRequestRecv.fetch_add(1);
		Protocol::CS_TRADE_RESPOND_PACKET respond;
		const bool accept = b.profile == BotProfile::Trade && !b.dead && rand() % 20 != 0;
		respond.set_accept(accept);
		SendPacket(b, Protocol::CS_TRADE_RESPOND, respond);
		if (accept)
		{
			b.tradeActive = true;
			b.tradeStartUs = NowUs();
			b.tradeOfferSent = b.tradeLockSent = b.tradeConfirmSent = false;
			b.tradeRetries = 0;
			b.tradeTargetId = 0;
		}
		break;
	}
	case Protocol::SC_TRADE_STATE:
	{
		Protocol::SC_TRADE_STATE_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (!b.tradeActive || b.profile != BotProfile::Trade) break;
		if (pkt.phase() != Protocol::TRADE_PHASE_OFFERING) break;
		const Protocol::TradeOffer* mine = nullptr;
		const Protocol::TradeOffer* theirs = nullptr;
		for (const Protocol::TradeOffer& o : pkt.offers())
			(o.object_id() == b.objectId ? mine : theirs) = &o;
		if (mine == nullptr || theirs == nullptr) break;
		// 한 번은 중간에 취소한다(10% — 취소 경로 부하)
		if (!b.tradeOfferSent && rand() % 10 == 0)
		{
			SendPacket(b, Protocol::CS_TRADE_CANCEL, Protocol::CS_TRADE_CANCEL_PACKET());
			GStat.tradeCancelSent.fetch_add(1);
			break;
		}
		if (!b.tradeOfferSent)
		{
			// 장착하지 않은 행 1~2개(장비는 1개, 스택은 일부) 또는 골드 일부. 낼 것이 없으면 골드 1
			Protocol::CS_TRADE_SET_OFFER_PACKET offer;
			int want = 1 + rand() % 2;
			for (const auto& [dbId, item] : b.items)
			{
				if (want == 0) break;
				if (item.equip != 0 || item.count <= 0 || rand() % 2 == 0) continue;
				Protocol::TradeOfferItem* oi = offer.add_items();
				oi->set_item_db_id(dbId);
				oi->set_count(item.count > 1 ? 1 + rand() % min<long long>(item.count, 3) : 1);
				--want;
			}
			if (offer.items_size() == 0 || rand() % 3 == 0) offer.set_gold(min<long long>(b.gold, 1 + rand() % 50));
			if (GConfig.chaos && rand() % 20 == 0) offer.set_gold(-5);
			SendPacket(b, Protocol::CS_TRADE_SET_OFFER, offer);
			GStat.tradeOfferSent.fetch_add(1);
			b.tradeOfferSent = true;
			break;
		}
		const bool myOffer = mine->items_size() > 0 || mine->gold() > 0;
		if (mine->locked()) b.tradeLockSent = false;          // 잠금이 반영됐다 — 서버가 풀면(상대가 제시를 바꿈) 다시 잠근다
		if (!mine->confirmed() && !(mine->locked() && theirs->locked())) b.tradeConfirmSent = false;
		if (myOffer && !mine->locked() && !b.tradeLockSent)
		{
			Protocol::CS_TRADE_LOCK_PACKET lockPkt;
			lockPkt.set_locked(true);
			SendPacket(b, Protocol::CS_TRADE_LOCK, lockPkt);
			b.tradeLockSent = true;
			break;
		}
		if (mine->locked() && theirs->locked() && !mine->confirmed() && !b.tradeConfirmSent)
		{
			SendPacket(b, Protocol::CS_TRADE_CONFIRM, Protocol::CS_TRADE_CONFIRM_PACKET());
			GStat.tradeConfirmSent.fetch_add(1);
			b.tradeConfirmSent = true;
		}
		break;
	}
	case Protocol::SC_TRADE_END:
	{
		Protocol::SC_TRADE_END_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.tradeEnd.fetch_add(1);
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 24) GStat.tradeEndBy[code].fetch_add(1);
		b.tradeActive = false;
		b.tradeTargetId = 0;
		const int half = GConfig.tradeIntervalMs / 2;
		b.nextTradeUs = NowUs() + (GConfig.tradeIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
		break;
	}
	case Protocol::SC_TRADE_RESULT:
	{
		Protocol::SC_TRADE_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 24) GStat.tradeRejectBy[code].fetch_add(1);
		{
			const int req = static_cast<int>(pkt.request()) - static_cast<int>(Protocol::CS_TRADE_REQUEST);
			if (req >= 0 && req < 8) GStat.tradeRejectReq[req].fetch_add(1);
		}
		if (pkt.request() == Protocol::CS_TRADE_REQUEST)
		{
			// 요청이 거부됐다(상대가 거래 중·거리 밖 등) — 잠시 뒤 다른 상대를 고른다
			b.tradeActive = false;
			b.tradeTargetId = 0;
			b.nextTradeUs = NowUs() + (2000 + rand() % 3000) * 1000LL;
		}
		else if (pkt.request() == Protocol::CS_TRADE_CONFIRM && ++b.tradeRetries <= 3)
		{
			// 확정 재검증 실패(서버가 제시 단계로 되돌림) — 다시 잠그고 확정한다. 3번 넘으면 취소
			b.tradeConfirmSent = false;
		}
		else if (b.tradeActive)
		{
			SendPacket(b, Protocol::CS_TRADE_CANCEL, Protocol::CS_TRADE_CANCEL_PACKET());
			GStat.tradeCancelSent.fetch_add(1);
		}
		break;
	}
	// ---- 경매(A5.2)
	case Protocol::SC_AUCTION_LIST:
	{
		Protocol::SC_AUCTION_LIST_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.auctionListRecv.fetch_add(1);
		b.otherListings.clear();
		for (const Protocol::AuctionListingInfo& l : pkt.listings())
			if (!l.mine() && l.count() > 0) b.otherListings.push_back({ l.listing_id(), l.count(), l.unit_price() });
		if (b.auctionPendingKind == 0) { b.auctionPending = false; GStat.auctionOk[0].fetch_add(1); }
		break;
	}
	case Protocol::SC_AUCTION_MY:
	{
		Protocol::SC_AUCTION_MY_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		GStat.auctionMyRecv.fetch_add(1);
		b.myListings.clear();
		b.mails.clear();
		for (const Protocol::AuctionListingInfo& l : pkt.listings()) b.myListings.push_back(l.listing_id());
		for (const Protocol::MailInfo& m : pkt.mails()) b.mails.push_back(m.mail_id());
		b.myKnown = true;
		if (b.auctionPendingKind == 4) { b.auctionPending = false; GStat.auctionOk[4].fetch_add(1); }
		break;
	}
	case Protocol::SC_AUCTION_RESULT:
	{
		Protocol::SC_AUCTION_RESULT_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		const int code = static_cast<int>(pkt.result());
		if (code >= 0 && code < 32) GStat.auctionResultBy[code].fetch_add(1);
		const long long now = NowUs();
		if (b.auctionPending)
		{
			b.auctionPending = false;
			const int k = b.auctionPendingKind;
			if (pkt.result() == Protocol::AUCTION_RESULT_SUCCESS)
			{
				if (k >= 0 && k < 6) GStat.auctionOk[k].fetch_add(1);
				if (k == 1) b.myListings.push_back(pkt.id());                                                     // 등록
				if (k == 3) b.myListings.erase(remove(b.myListings.begin(), b.myListings.end(), pkt.id()), b.myListings.end());   // 취소
				if (k == 5) b.mails.erase(remove(b.mails.begin(), b.mails.end(), pkt.id()), b.mails.end());       // 수령
			}
			if (k == 2)   // 구매: 결과와 상관없이 그 등록은 목록에서 뺀다(팔림·내 것·남은 수량 등)
				b.otherListings.erase(remove_if(b.otherListings.begin(), b.otherListings.end(), [&](const Bot::Listing& l) { return l.id == pkt.id(); }), b.otherListings.end());
			if (pkt.result() == Protocol::AUCTION_RESULT_NO_MAIL || pkt.result() == Protocol::AUCTION_RESULT_NO_LISTING) b.myKnown = false;   // 내 목록을 다시 받는다
			// 요청 간격·혼잡이면 조금 더 기다린다(A4.3 act_full과 같은 뜻)
			if (pkt.result() == Protocol::AUCTION_RESULT_TOO_FREQUENT || pkt.result() == Protocol::AUCTION_RESULT_TRY_LATER || pkt.result() == Protocol::AUCTION_RESULT_BUSY)
				b.nextAuctionUs = max(b.nextAuctionUs, now + 1500 * 1000LL);
		}
		break;
	}
	case Protocol::SC_MAIL_NOTICE:
		GStat.mailNoticeRecv.fetch_add(1);
		b.myKnown = false;   // 새 우편 — 다음 차례에 내 목록을 받는다
		break;
	// 성장·MP(A2.3b): 더미 봇은 경험치를 받지 않는다(드랍 소유권과 같은 규칙)
	case Protocol::SC_CHANGE_MP:
	{
		GStat.mpChangeRecv.fetch_add(1);
		if (!IsAdventurer(b)) break;
		Protocol::SC_CHANGE_MP_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		b.mp = pkt.mp();
		break;
	}
	case Protocol::SC_GAIN_EXP:
		GStat.expRecv.fetch_add(1);
		b.lastExpUs = NowUs();
		break;
	case Protocol::SC_LEVEL_UP:
	{
		GStat.expRecv.fetch_add(1);
		if (!IsAdventurer(b)) break;
		Protocol::SC_LEVEL_UP_PACKET pkt;
		if (!pkt.ParseFromArray(payload, len)) { GStat.protocolError.fetch_add(1); return; }
		if (pkt.object_id() == b.objectId) { b.level = pkt.level(); ApplyStat(b, pkt.stat()); }
		break;
	}
	default:
		break;
	}
}

}
