// 워커 스레드(옛 BotEngine.cpp에서 옮김, CC4b) — 봇마다 접속·행동(이동·사냥·거래·경매·파티·던전)·스냅숏 공개
#include "Bot/BotInternal.h"

namespace BotDetail
{
void PublishSnapshot(const vector<Bot>& bots, SnapshotBuffer& out)
{
	lock_guard<mutex> lock(out.m);
	out.bots.clear();
	out.monsters.clear();
	for (const Bot& b : bots)
	{
		if (b.state == BotState::Idle) continue;
		// 화면에서도 자기 캐릭터가 보일 때까지는 입장 대기로 표시한다.
		const BotState state = b.state == BotState::InGame && !b.spawnKnown ? BotState::LoggingIn : b.state;
		out.bots.push_back({ b.index, state, b.x, b.y });
		for (const auto& [id, pos] : b.monsters)
			out.monsters.push_back({ id, pos.first, pos.second, b.deadMonsters.count(id) > 0 });
	}
}

void WorkerMain(int workerIndex, int workerCount)
{
	vector<Bot> bots;
	for (int i = workerIndex; i < GConfig.bots; i += workerCount)
	{
		Bot b;
		b.index = i;
		b.profile = GBotProfiles[i];
		bots.push_back(std::move(b));
	}
	SampleBuffer& samples = *GSamples[workerIndex];

	vector<WSAPOLLFD> fds;
	vector<Bot*> owners;
	vector<uint8_t> tmp(16 * 1024);
	long long nextSnapshotUs = 0;

	while (GRunning.load())
	{
		const long long now = NowUs();
		const int allowed = GAllowed.load();

		if (GConfig.trackWorld && now >= nextSnapshotUs)
		{
			nextSnapshotUs = now + 50 * 1000LL;
			PublishSnapshot(bots, *GSnapshots[workerIndex]);
		}

		fds.clear();
		owners.clear();

		for (Bot& b : bots)
		{
			// 재시도(A5.2, D-300): 예약 시각이 되면 상태를 처음으로 되돌려 다시 접속한다(번호·프로필·재시도 횟수만 남김)
			if (b.state == BotState::Closed && b.retryAtUs != 0 && now >= b.retryAtUs)
			{
				Bot fresh;
				fresh.index = b.index;
				fresh.profile = b.profile;
				fresh.retryCount = b.retryCount;
				fresh.firstConnectUs = b.firstConnectUs;
				b = std::move(fresh);
			}
			if (b.state == BotState::Idle && b.index < allowed)
				StartConnect(b);

			if (b.state == BotState::Connecting && now - b.connectStartUs > 10 * 1000 * 1000LL)
			{
				GStat.connectFail.fetch_add(1);
				closesocket(b.sock); b.sock = INVALID_SOCKET; b.state = BotState::Closed;
				ScheduleRetry(b);
			}
			// 로그인 실패·응답 없음(A5.2): 닫고 다시 시도한다. 응답 없음은 서버 DB 대기(로그인 폭주)일 수 있다
			if (b.state == BotState::LoggingIn && (b.loginFailed || (b.loginSentUs > 0 && now - b.loginSentUs > GConfig.loginTimeoutMs * 1000LL)))
			{
				if (!b.loginFailed) GStat.loginTimeout.fetch_add(1);
				CloseBot(b, false);
				ScheduleRetry(b);
				continue;
			}

			if (b.state == BotState::LoggingIn && b.loginDueUs != 0 && now >= b.loginDueUs)
			{
				b.loginDueUs = 0;
				Protocol::CS_LOGIN_PACKET login;
				login.set_account_id("fem_" + to_string(b.index));   // 가입한 계정과 같아야 한다(옛 "arc_" 잔재 수정)
				login.set_account_pw("1234");
				b.loginSentUs = now;
				SendPacket(b, Protocol::CS_LOGIN, login);
			}

			if (b.state == BotState::InGame && b.spawnKnown)
			{
				// 사망 중(A2.4): 대기 시간이 지나면 부활을 요청하고(응답이 없으면 1초마다 다시), 그동안 이동·공격·장비는 보내지 않는다.
				// chaos는 죽은 채로도 계속 보내고(서버가 버리거나 거부해야 한다) 부활 요청도 두 번 연달아 보낸다(중복 요청).
				if (b.dead && now >= b.reviveAtUs)
				{
					b.reviveAtUs = now + 1000 * 1000LL;
					Protocol::CS_REVIVE_PACKET revive;
					for (int k = 0; k < (GConfig.chaos ? 2 : 1); ++k)
					{
						SendPacket(b, Protocol::CS_REVIVE, revive);
						GStat.reviveSent.fetch_add(1);
					}
				}
				const bool canAct = !b.dead || GConfig.chaos;
				ExpireItemAct(b, now);
				UpdateTownTrip(b, now);
				UpdateHuntSpot(b, now);
				UsePotionIfNeeded(b, now);
				UseShopDesk(b, now);
				const bool traveling = IsTraveling(b);
				// 처음 배치된 곳: 입장 직후 포털 목록이 오면 정한다(마을 쪽 문 포털이 있으면 마을)
				if (b.home == 0 && !b.portals.empty()) b.home = InTownRoom(b) ? 1 : 2;

				// 잠수(A5.2): 30~90초마다 3~8초 동안만 짧게 걷는다
				if (b.profile == BotProfile::Idle && now >= b.nextIdleWalkUs)
				{
					const bool first = b.nextIdleWalkUs == 0;
					b.nextIdleWalkUs = now + (30000 + rand() % 60000) * 1000LL;
					if (!first) { b.idleWalkUntilUs = now + (3000 + rand() % 5000) * 1000LL; b.hasGoal = false; }
				}
				const bool idleWalking = b.profile == BotProfile::Idle && now < b.idleWalkUntilUs;
				// 줍기(A5.2): 15m 안의 가장 가까운 드랍(주울 수 없다고 판정된 것 제외)을 목표로 삼는다
				if (PicksUpDrops(b) && !traveling && b.pickupTarget == 0 && !b.itemOpPending)
				{
					float best = 1500.f * 1500.f;
					for (const auto& [id, d] : b.drops)
					{
						if (b.skipDrops.count(id) || !IsMyShareOfDrop(b, id)) continue;
						if (const auto kill = b.dropNeedsExpUs.find(id); kill != b.dropNeedsExpUs.end() && b.lastExpUs < kill->second) continue;   // 남이 잡은 것
						if (auto fit = b.dropFreeAtUs.find(id); fit != b.dropFreeAtUs.end() && now < fit->second) continue;   // 아직 남의 소유
						const float dx = d[0] - b.x, dy = d[1] - b.y;
						if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; b.pickupTarget = id; }
					}
				}
				const bool looting = PicksUpDrops(b) && !traveling && b.pickupTarget != 0 && b.drops.count(b.pickupTarget) > 0;
				const bool wantsMove = (MovesFreely(b) || idleWalking || b.profile == BotProfile::Auction) && !(b.profile == BotProfile::Trade && b.tradeActive);

				float targetX = 0.f, targetY = 0.f;
				// hunt 프로필은 주변에 알려진 몬스터가 없을 때(또는 주울 드랍이 있을 때)만 걸어서 몬스터를 찾는다.
				if (canAct && wantsMove && now >= b.nextMoveUs && (!IsHunter(b) || looting || traveling || (GoesDungeon(b) && !InDungeonRoom(b)) || NearestTarget(b, targetX, targetY) == 0))
				{
					b.nextMoveUs = now + GConfig.moveIntervalMs * 1000LL;
					const float step = min(300.f, MaxStep(b, now));
					float nx = b.x, ny = b.y, yaw = 0.f;
					bool stay = false;   // 이번에는 보내지 않는다(목표 앞에 서 있음)
					const float zdx = GConfig.zoneX - b.x, zdy = GConfig.zoneY - b.y;
					const float zoneDist = sqrtf(zdx * zdx + zdy * zdy);
					// 경매 NPC 위치: 시야에서 본 NPC, 없으면 맵 로직 JSON의 마커
					const bool npcKnown = b.auctionNpcId != 0 || GAuctionNpcKnown;
					const float npcX = b.auctionNpcId != 0 ? b.auctionNpcX : GAuctionNpcX, npcY = b.auctionNpcId != 0 ? b.auctionNpcY : GAuctionNpcY;
					float goalX = 0.f, goalY = 0.f, goalStop = 0.f;   // 모험가·Shop 봇이 걸어갈 곳
					const auto partner = b.tradeTargetId != 0 ? b.players.find(b.tradeTargetId) : b.players.end();
					if (const array<float, 3>* tp = DoorPortalGoal(b); tp && b.moveFailures < 3)
						{
							// 마을 Room의 사냥 봇(DG3b): 가장 가까운 마을 포털 앞(150cm)까지 직선으로 걸어간다. 요청은 아래 포털 블록이 보낸다.
							// 막혀서 보정이 쌓이면(moveFailures 3 이상) 이 분기를 건너뛰고 무작위 이동으로 비킨다.
							const float dx = (*tp)[0] - b.x, dy = (*tp)[1] - b.y;
							const float dist = sqrtf(dx * dx + dy * dy);
							yaw = atan2f(dy, dx) * 180.f / 3.14159265f;
							if (dist > PORTAL_STOP_CM)
								StepToward(b, (*tp)[0], (*tp)[1], min({ 500.f, dist - PORTAL_STOP_CM, MaxStep(b, now) }), nx, ny, yaw);
						}
						else if (b.moveFailures < 3 && TravelGoal(b, goalX, goalY, goalStop))
						{
							const float dx = goalX - b.x, dy = goalY - b.y;
							const float dist = sqrtf(dx * dx + dy * dy);
							if (dist > goalStop) StepToward(b, goalX, goalY, min({ 500.f, dist - goalStop * 0.5f, MaxStep(b, now) }), nx, ny, yaw);
							else stay = true;
						}
						else if (looting)
						{
							// 드랍 앞(150cm)까지 걸어간다. 줍기 요청은 아래 줍기 블록이 보낸다(PickupRangeCm 300 안)
							const array<float, 3>& d = b.drops[b.pickupTarget];
							const float dx = d[0] - b.x, dy = d[1] - b.y;
							const float dist = sqrtf(dx * dx + dy * dy);
							if (dist > 150.f) StepToward(b, d[0], d[1], min({ 500.f, dist - 100.f, MaxStep(b, now) }), nx, ny, yaw);
							else stay = true;
						}
						else if (b.profile == BotProfile::Auction && InTownRoom(b) && npcKnown)
						{
							// 경매 NPC 앞(200cm — 이용 거리 ShopRangeCm 400 안)까지 걸어가 그 자리에 선다
							const float dx = npcX - b.x, dy = npcY - b.y;
							const float dist = sqrtf(dx * dx + dy * dy);
							if (dist > 200.f) StepToward(b, npcX, npcY, min({ 500.f, dist - 150.f, MaxStep(b, now) }), nx, ny, yaw);
							else stay = true;
						}
						else if (b.profile == BotProfile::Auction && InTownRoom(b))
							stay = true;   // NPC를 아직 모르면 기다린다(시야에 들어오면 SC_ADD_OBJECT로 안다)
						else if (b.profile == BotProfile::Trade && partner != b.players.end())
						{
							// 고른 거래 상대 앞(250cm — TradeRangeCm 500 안)까지 다가간다
							const float dx = partner->second.first - b.x, dy = partner->second.second - b.y;
							const float dist = sqrtf(dx * dx + dy * dy);
							if (dist > 250.f) StepToward(b, partner->second.first, partner->second.second, min({ 500.f, dist - 200.f, MaxStep(b, now) }), nx, ny, yaw);
							else stay = true;
						}
						else if (b.profile == BotProfile::Turn)
					{
						// 직선으로 걷다 일정 간격마다 왼쪽으로 90° 꺾는다(사각형을 돌아 시작점 근처에 머문다). 급회전 = 원격 표시의 최악 조건.
						bool corner = false;
						if (now >= b.nextTurnUs)
						{
							corner = b.nextTurnUs != 0;
							if (corner && !GConfig.turnSend) b.heading += 3.14159265f / 2.f;
							b.nextTurnUs = now + GConfig.turnIntervalMs * 1000LL;
						}
						const float stride = MaxStep(b, now);
						nx = b.x + cosf(b.heading) * stride; ny = b.y + sinf(b.heading) * stride;
						yaw = b.heading * 180.f / 3.14159265f;
						if (corner && GConfig.turnSend)
						{
							// 모서리까지 옛 방향으로 온 위치를 지금 보내고, 꺾은 방향은 서버 최소 간격(50ms)을 넘긴 60ms 뒤 패킷부터
							b.heading += 3.14159265f / 2.f;
							b.nextMoveUs = now + 60 * 1000LL;
						}
					}
					else if (GConfig.zone && b.roomKind != static_cast<int>(Protocol::ROOM_KIND_DUNGEON) && zoneDist > GConfig.zoneR && b.moveFailures < 3)
					{
						// 핫존 밖이면 중심 쪽으로 걸어간다(길 찾기 없음 — 막히면 아래 무작위 이동으로 잠시 비킨다).
						StepToward(b, GConfig.zoneX, GConfig.zoneY, min({ 500.f, zoneDist, MaxStep(b, now) }), nx, ny, yaw);
					}
					else if ((!GConfig.zone || b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON)) && IsHunter(b) && !HuntSpawns(b).empty() && b.moveFailures < 3
						&& !WandersTown(b))
					{
						// 맵 정보가 있으면 가장 가까운 몬스터 스폰 쪽으로 한 걸음씩 다가간다. 막혀서 보정되면 잠시 무작위로 돌아다니고, 계속 막히면 목표를 바꾼다.
						// 던전 안에서는 던전 레벨의 스폰(--dungeon-map)을 쓴다(핫존은 입구 앞에 세우는 용도라 던전 안에서는 무시).
						const vector<pair<float, float>>& spawns = HuntSpawns(b);
						if (b.spawnTarget < 0 || b.spawnTarget >= static_cast<int>(spawns.size()))
						{
							float best = 1e30f;
							for (int i = 0; i < static_cast<int>(spawns.size()); ++i)
							{
								const float sx = spawns[i].first - b.x, sy = spawns[i].second - b.y;
								if (sx * sx + sy * sy < best) { best = sx * sx + sy * sy; b.spawnTarget = i; }
							}
						}
						const auto& spawn = spawns[b.spawnTarget];
						const float dx = spawn.first - b.x, dy = spawn.second - b.y;
						const float dist = sqrtf(dx * dx + dy * dy);
						yaw = atan2f(dy, dx) * 180.f / 3.14159265f;
						if (dist > 1.f) StepToward(b, spawn.first, spawn.second, min({ 500.f, dist, MaxStep(b, now) }), nx, ny, yaw);
					}
					else
					{
						// 목표 지점으로 걷는다. 도착·시간 초과(10초)·막힘(보정)이면 새 목표: 10~30m 떨어진 임의 지점,
						// 핫존 안이면 존 반경 안의 임의 지점, --town-wander 마을 봇은 마을 안전 구역 안. 내비메시가 있으면 길을 따라간다(A5.1).
						float gdx = b.goalX - b.x, gdy = b.goalY - b.y;
						float goalDist = sqrtf(gdx * gdx + gdy * gdy);
						if (!b.hasGoal || goalDist < 100.f || now >= b.goalUntilUs)
						for (int attempt = 0; attempt < 5; ++attempt)   // 길이 닿지 않는 목표면 다른 목표를 고른다(최대 5번, 그래도 못 찾으면 직선)
						{
							const float angle = (rand() % 3600) * 0.1f * 3.14159265f / 180.f;
							if (WandersTown(b) && !GTownZones.empty())
							{
								// --town-wander: 마을 안전 구역 안의 임의 지점(구역이 여럿이면 하나를 고름)
								const TownZone& tz = GTownZones[rand() % GTownZones.size()];
								const float d = tz.r * sqrtf((rand() % 1000) / 1000.f);
								b.goalX = tz.x + cosf(angle) * d;
								b.goalY = tz.y + sinf(angle) * d;
							}
							else if (GConfig.zone && zoneDist <= GConfig.zoneR)
							{
								const float d = GConfig.zoneR * sqrtf((rand() % 1000) / 1000.f);
								b.goalX = GConfig.zoneX + cosf(angle) * d;
								b.goalY = GConfig.zoneY + sinf(angle) * d;
							}
							else
							{
								const float d = b.profile == BotProfile::Idle ? 200.f + (rand() % 400) : 1000.f + (rand() % 2000);   // 잠수는 몇 m만
								b.goalX = b.x + cosf(angle) * d;
								b.goalY = b.y + sinf(angle) * d;
							}
							b.hasGoal = true;
							b.goalUntilUs = now + 10'000'000LL;
							const bool reachable = ClampGoalToPath(b);
							gdx = b.goalX - b.x; gdy = b.goalY - b.y;
							goalDist = sqrtf(gdx * gdx + gdy * gdy);
							if (reachable) break;
						}
						if (goalDist > 1.f)
						{
							yaw = atan2f(gdy, gdx) * 180.f / 3.14159265f;
							StepToward(b, b.goalX, b.goalY, min(goalDist, step), nx, ny, yaw);
						}
						if (b.moveFailures > 0) --b.moveFailures;   // 무작위 이동을 몇 번 하면 다시 스폰(또는 핫존) 쪽으로 향한다
					}
					if (!stay) SendMove(b, now, nx, ny, yaw, Protocol::MOVE_STATE_RUN);
			}
				// 사냥 봇의 마을 포털 요청(DG3b): 포털 앞 200cm 안에 오면 CS_PORTAL을 보낸다. 서버는 거리·재사용 대기가 안 맞으면 응답 없이 버리므로
					// 응답(SC_ROOM_CHANGE)이 올 때까지 1초마다 다시 보낸다. 방이 바뀌면 SC_ROOM_CHANGE가 이 시각을 지운다.
					if (canAct && now >= b.nextHuntPortalUs)
					{
						if (const array<float, 3>* tp = DoorPortalGoal(b); tp)
						{
							const float dx = (*tp)[0] - b.x, dy = (*tp)[1] - b.y;
							if (dx * dx + dy * dy <= PORTAL_SEND_CM * PORTAL_SEND_CM)
							{
								b.nextHuntPortalUs = now + 1000 * 1000LL;
								Protocol::CS_PORTAL_PACKET portal;
								portal.set_portal_id(static_cast<int>((*tp)[2]));
								SendPacket(b, Protocol::CS_PORTAL, portal);
								GStat.portalSent.fetch_add(1);
							}
						}
					}
					if (canAct && IsHunter(b) && !looting && !traveling && now >= b.nextAttackUs && !(GoesDungeon(b) && !InDungeonRoom(b)) && NearestTarget(b, targetX, targetY) != 0)   // --dungeon: outside the dungeon, do not attack (the portal request is dropped while casting)
				{
					// 다음 공격 시각은 내 SC_PLAYER_ATTACK(받아들여진 시전)이 스킬 동작 시간으로 다시 정한다(A5.2). 응답이 없을 때의 기본값
					b.nextAttackUs = now + (BotData::Loaded() ? 1500 : 700) * 1000LL;

					// 시야 안에서 가장 가까운 몬스터를 고른다. 서버가 허용하는 속도만큼 몬스터 앞으로 다가간 뒤 그 방향을 보고 공격한다.
					float tx = 0.f, ty = 0.f;
					const int targetId = NearestTarget(b, tx, ty);
					b.lastHuntTargetUs = now;

					const float dx = tx - b.x, dy = ty - b.y;
					const float dist = sqrtf(dx * dx + dy * dy);
					float yaw = atan2f(dy, dx) * 180.f / 3.14159265f;
					if (dist > 120.f)
					{
						const float stride = min(dist - 100.f, MaxStep(b, now));
						float nx = b.x, ny = b.y, moveYaw = yaw;
						StepToward(b, tx, ty, stride, nx, ny, moveYaw);
						SendMove(b, now, nx, ny, yaw, stride < dist - 100.f ? Protocol::MOVE_STATE_RUN : Protocol::MOVE_STATE_IDLE);
					}
					// 아직 닿지 않았으면(다가가는 중) 이번에는 공격하지 않는다(A5.2 — 실제 클라이언트는 사거리 밖에서 누르지 않음, TOO_FAR 거부를 만들지 않게)
					const float rdx = tx - b.x, rdy = ty - b.y;
					const bool inReach = !BotData::Loaded() || rdx * rdx + rdy * rdy <= 190.f * 190.f;
					if (!inReach) b.nextAttackUs = now + 200 * 1000LL;

					// 일반공격(슬롯 0)을 보내고, 3번에 한 번은 1번 스킬(슬롯 1)을 쓴다.
					// 몬스터 방향(aim_yaw)·위치(aim_x/y)와 대상(target_id)을 함께 보내고, 서버가 장착 무기의 스킬에 맞는 값만 쓴다.
					// (MC3.1: 무기가 없어 맨손 기본 공격만 있고 1번 슬롯은 서버가 거부한다 — MC3.2 장착 후 검·활 스킬)
					// SK2(D-278): 6번에 한 번은 2번 스킬(슬롯 2)도 쓴다 — 기본 공격 4 : 스킬1 1 : 스킬2 1.
					Protocol::CS_ATTACK_PACKET atk;
					const int castNo = ++b.castCount;
					int slot = (castNo % 6 == 0) ? 2 : (castNo % 3 == 0) ? 1 : 0;
					// 쿨타임이 남은 스킬은 쓰지 않는다(A5.2 — 실제 클라이언트는 쿨타임 중 버튼이 눌리지 않음)
					if (BotData::Loaded() && slot > 0 && now < b.slotReadyUs[slot]) slot = 0;
					// --aim: 슬롯 1은 조준을 먼저 켜고 300~800ms 뒤 다음 공격 차례에 쏜다. 10%는 쏘지 않고 취소한다.
					bool skipAttack = false;
					if (GConfig.aim)
					{
						if (b.aiming)
						{
							slot = 1;
							b.aiming = false;   // 서버는 CS_ATTACK을 받으며 해제한다
							if (rand() % 10 == 0)
							{
								Protocol::CS_SKILL_AIM_PACKET off;
								off.set_slot(1); off.set_active(false); off.set_seq(++b.aimSeq); off.set_client_time_ms(ClientTimeMs(now));
								SendPacket(b, Protocol::CS_SKILL_AIM, off);
								GStat.aimSent.fetch_add(1);
								skipAttack = true;
							}
						}
						else if (slot == 1)
						{
							Protocol::CS_SKILL_AIM_PACKET on;
							on.set_slot(1); on.set_active(true); on.set_seq(++b.aimSeq); on.set_client_time_ms(ClientTimeMs(now));
							SendPacket(b, Protocol::CS_SKILL_AIM, on);
							GStat.aimSent.fetch_add(1);
							b.aiming = true;
							b.nextAttackUs = now + (300 + rand() % 501) * 1000LL;
							skipAttack = true;
						}
					}
					atk.set_skill_slot(slot);
					// 근접 기본 공격은 대상이 없으면 헛스윙으로 보낸다(D-278) — 5%는 대상 없이 보내 그 경로도 시험한다.
					atk.set_target_id((slot == 0 && rand() % 20 == 0) ? 0 : targetId);
					atk.set_aim_yaw(yaw);
					atk.set_aim_x(tx);
					atk.set_aim_y(ty);

					// 오류 테스트: 일부 요청을 일부러 잘못된 값으로 바꾼다. 서버는 크래시 없이 무시해야 한다.
					if (GConfig.chaos && rand() % 100 < 40)
					{
						switch (rand() % 8)
						{
						case 0: atk.set_skill_slot(-3); break;
						case 1: atk.set_skill_slot(9); break;
						case 2: atk.set_aim_yaw(std::numeric_limits<float>::quiet_NaN()); break;
						case 3: atk.set_aim_x(std::numeric_limits<float>::infinity()); break;
						case 4: atk.set_target_id(99999999); break;                 // 존재하지 않는 대상
						case 5: atk.set_aim_x(1.0e9f); atk.set_aim_y(-1.0e9f); break; // 사거리 밖 지점(서버가 보정)
						case 6: atk.set_target_id(b.objectId); break;                // 자기 자신 (적대 관계 아님)
						default: atk.set_skill_slot(5); break;                       // 비어 있는 슬롯(2는 SK2부터 스킬이 있음)
						}
					}
					if (!skipAttack && inReach)
					{
						atk.set_seq(++b.attackSeq);
						atk.set_client_time_ms(ClientTimeMs(now));
						b.lastTargetId = targetId;
						GStat.attackSent.fetch_add(1);
						SendPacket(b, Protocol::CS_ATTACK, atk);
						// 응답 전 임시 이동 잠금(A5.2): 시전이 받아들여지면 SC_PLAYER_ATTACK이 스킬 시간으로 확정하고, 거부면 푼다
						if (BotData::Loaded()) { b.moveLockUntilUs = max(b.moveLockUntilUs, now + 300 * 1000LL); b.lockProvisional = true; }
					}
				}
				// --aim: 처음 한 번 활을 장착한다(조준할 수 있는 스킬 3002). 장착은 내 인벤토리의 item_db_id로 요청하므로(A3.3)
				// 활(6102)이 없으면 개발 지급 명령으로 먼저 받는다(서버 [Debug] DevCommands=true 필요).
				if (!b.dead && GConfig.aim && !b.aimBowSent && b.inventoryKnown)
				{
					long long bowDbId = 0;
					for (const auto& [dbId, item] : b.items)
						if (item.itemId == 6102 && item.equip == 0) { bowDbId = dbId; break; }
					if (bowDbId != 0)
					{
						b.aimBowSent = true;
						Protocol::CS_CHANGE_EQUIP_PACKET eq;
						eq.set_part(Protocol::EQUIP_PART_WEAPON);
						eq.set_item_db_id(bowDbId);
						SendPacket(b, Protocol::CS_CHANGE_EQUIP, eq);
						GStat.equipSent.fetch_add(1);
					}
					else if (!b.aimBowGiveSent)
					{
						b.aimBowGiveSent = true;
						Protocol::CS_DEV_GIVE_PACKET give;
						give.set_item_id(6102);
						give.set_count(1);
						SendPacket(b, Protocol::CS_DEV_GIVE, give);
						GStat.giveSent.fetch_add(1);
					}
				}
				// --give-gear: 판금 세트(슬롯 1~7의 x301)와 활 두 종(6102·6302)을 하나씩 받는다. 서버 요청 간격(ItemMinIntervalMs)보다 넉넉히 띄운다.
				if (GConfig.giveGear && b.inventoryKnown && b.gearGiveIndex < 9 && now >= b.nextGiveUs)
				{
					static const int kGear[9] = { 1301, 2301, 3301, 4301, 5301, 6301, 7301, 6102, 6302 };
					b.nextGiveUs = now + 300 * 1000LL;
					Protocol::CS_DEV_GIVE_PACKET give;
					give.set_item_id(kGear[b.gearGiveIndex++]);
					give.set_count(1);
					SendPacket(b, Protocol::CS_DEV_GIVE, give);
					GStat.giveSent.fetch_add(1);
				}
				// --give-interval: 물약(8001) 1~5개 또는 골드를 받는다. 10%는 바로 한 번 더 보낸다(요청 간격·BUSY 거부 시험).
				else if (GConfig.giveIntervalMs > 0 && b.inventoryKnown && now >= b.nextGiveUs)
				{
					const int half = GConfig.giveIntervalMs / 2;
					b.nextGiveUs = now + (GConfig.giveIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					const int repeat = (rand() % 10 == 0) ? 2 : 1;
					for (int k = 0; k < repeat; ++k)
					{
						Protocol::CS_DEV_GIVE_PACKET give;
						if (rand() % 3 == 0) { give.set_item_id(0); give.set_count(1 + rand() % 100); }
						else { give.set_item_id(8001); give.set_count(1 + rand() % 5); }
						SendPacket(b, Protocol::CS_DEV_GIVE, give);
						GStat.giveSent.fetch_add(1);
					}
				}
				// 장비 교체(--equip-interval): 슬롯 무작위(1~7), 내 인벤토리에서 그 슬롯의 장비 하나(itemId 첫째 자리 = 슬롯) 또는 해제.
				// 장착은 item_db_id로 요청한다(A3.3). 고를 장비가 없으면 해제를 보낸다. --chaos면 5%는 없는 item_db_id를 보낸다(NOT_OWNED).
				// 보조손(7, 방패)은 무기가 검이 아니면 서버가 NEED_SWORD로 거부하고, 무기를 활·맨손으로 바꾸면 서버가 내린다(MC4.2f).
				if (canAct && GConfig.equipIntervalMs > 0 && b.inventoryKnown && now >= b.nextEquipUs)
				{
					const int half = GConfig.equipIntervalMs / 2;
					b.nextEquipUs = now + (GConfig.equipIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					const int repeat = (rand() % 10 == 0) ? 2 : 1;
					for (int k = 0; k < repeat; ++k)
					{
						const int part = 1 + rand() % 7;
						long long dbId = 0;
						if (rand() % 3 != 2)
						{
							// 인벤토리(장착하지 않은 행) 중 이 슬롯의 장비를 하나 고른다(저수지 표본)
							int seen = 0;
							for (const auto& [id, item] : b.items)
							{
								if (item.equip != 0 || item.itemId / 1000 != part) continue;
								if (rand() % ++seen == 0) dbId = id;
							}
						}
						if (GConfig.chaos && rand() % 20 == 0) dbId = 900000000000LL + rand();
						Protocol::CS_CHANGE_EQUIP_PACKET eq;
						eq.set_part(static_cast<Protocol::EquipPart>(part));
						eq.set_item_db_id(dbId);
						SendPacket(b, Protocol::CS_CHANGE_EQUIP, eq);
						GStat.equipSent.fetch_add(1);
					}
				}
				// 상점(--shop-interval, L4): 시야 안의 상점 NPC에 구매(물약 1~3개)와 판매(인벤토리 행 하나에서 1개)를 번갈아 보낸다.
				// 거리 밖이면 TOO_FAR, 골드가 모자라면 NOT_ENOUGH_GOLD로 거부된다(--zone으로 NPC 앞에 세우고 --give-interval로 골드를 준다). --chaos면 5%는 없는 품목·없는 행.
				if (GConfig.shopIntervalMs > 0 && b.inventoryKnown && b.shopNpcId != 0 && now >= b.nextShopUs)
				{
					const int half = GConfig.shopIntervalMs / 2;
					b.nextShopUs = now + (GConfig.shopIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					long long sellDbId = 0;
					if (!b.shopBuyNext)
					{
						int seen = 0;
						for (const auto& [id, item] : b.items)
						{
							if (item.equip != 0) continue;
							if (rand() % ++seen == 0) sellDbId = id;
						}
					}
					if (b.shopBuyNext || sellDbId == 0)
					{
						Protocol::CS_SHOP_BUY_PACKET buy;
						buy.set_npc_id(b.shopNpcId);
						buy.set_item_id((GConfig.chaos && rand() % 20 == 0) ? 6301 : 8001);
						buy.set_count(1 + rand() % 3);
						SendPacket(b, Protocol::CS_SHOP_BUY, buy);
						GStat.shopBuySent.fetch_add(1);
					}
					else
					{
						Protocol::CS_SHOP_SELL_PACKET sell;
						sell.set_npc_id(b.shopNpcId);
						sell.set_item_db_id((GConfig.chaos && rand() % 20 == 0) ? 900000000000LL + rand() : sellDbId);
						sell.set_count(1);
						SendPacket(b, Protocol::CS_SHOP_SELL, sell);
						GStat.shopSellSent.fetch_add(1);
					}
					b.shopBuyNext = !b.shopBuyNext;
				}
				// 칸 옮기기(--slot-interval): 인벤토리 행 하나를 무작위 칸으로. 대상에 다른 아이템이 있으면 서버가 맞바꾼다. --chaos면 5%는 범위 밖 칸(BAD_SLOT).
				if (GConfig.slotIntervalMs > 0 && b.inventoryKnown && now >= b.nextSlotMoveUs)
				{
					const int half = GConfig.slotIntervalMs / 2;
					b.nextSlotMoveUs = now + (GConfig.slotIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					long long dbId = 0;
					int seen = 0;
					for (const auto& [id, item] : b.items)
					{
						if (item.equip != 0) continue;
						if (rand() % ++seen == 0) dbId = id;
					}
					if (dbId != 0)
					{
						Protocol::CS_MOVE_ITEM_PACKET mv;
						mv.set_item_db_id(dbId);
						mv.set_to_slot((GConfig.chaos && rand() % 20 == 0) ? b.maxSlots + rand() % 100 : rand() % b.maxSlots);
						SendPacket(b, Protocol::CS_MOVE_ITEM, mv);
						GStat.slotMoveSent.fetch_add(1);
					}
				}
				// 파티(--party-size, DG2): 묶음(번호 / N)의 첫 봇, 또는 지금 파티장인 봇이 묶음에서 아직 파티에 없는 봇을 2초마다 한 명씩 초대한다.
				// 탈퇴(--party-churn-sec)로 파티장이 바뀌면 묶음 첫 봇의 초대는 TARGET_IN_PARTY로 거부된다(거부 경로 부하 — 정상).
				const int partySize = PartySizeOf(b);
				if (partySize > 1 && b.spawnKnown && now >= b.nextPartyInviteUs)
				{
					// 접속한 지 1분이 넘었으면 다른 채널에 있는 등으로 못 모은 것이므로 드물게 부른다
					const bool settled = IsAdventurer(b) && now - b.loginSentUs > 60 * 1000000LL;
					b.nextPartyInviteUs = now + (settled ? 15000 : 2000) * 1000LL + (rand() % 500) * 1000LL;
					const bool leaderNow = b.partyLeaderId == b.objectId;
					const bool mayInvite = leaderNow || (b.partyLeaderId == 0 && b.index == PartyMateIndex(b, 0));
					if (mayInvite && static_cast<int>(b.partyMembers.size()) < partySize)
					{
						for (int tries = 0; tries < partySize; ++tries)
						{
							const int idx = PartyMateIndex(b, b.partyInviteCursor++ % partySize);
							if (idx == b.index || idx < 0) continue;
							const int targetId = GBotObjectIds ? GBotObjectIds[idx].load() : 0;
							if (targetId <= 0 || b.partyMembers.count(targetId) > 0) continue;
							Protocol::CS_PARTY_INVITE_PACKET invite;
							invite.set_target_id(targetId);
							SendPacket(b, Protocol::CS_PARTY_INVITE, invite);
							GStat.partyInviteSent.fetch_add(1);
							break;
						}
					}
				}
				if (GConfig.partySize > 1 && GConfig.partyChurnSec > 0 && b.spawnKnown)
				{
					if (b.nextPartyLeaveUs == 0)
						b.nextPartyLeaveUs = now + (GConfig.partyChurnSec / 2 + rand() % (GConfig.partyChurnSec + 1)) * 1000000LL;
					else if (now >= b.nextPartyLeaveUs)
					{
						b.nextPartyLeaveUs = now + (GConfig.partyChurnSec / 2 + rand() % (GConfig.partyChurnSec + 1)) * 1000000LL;
						if (b.partyLeaderId != 0)
						{
							Protocol::CS_PARTY_LEAVE_PACKET leave;
							SendPacket(b, Protocol::CS_PARTY_LEAVE, leave);
							GStat.partyLeaveSent.fetch_add(1);
						}
					}
				}
				// 던전(--dungeon, DG3c): 사냥터에서 입구를 요청한다. 파티를 맺는 중(--party-size)이면 묶음이 다 모였거나 입장 뒤 15초가 지난 파티장만
				// (파티원은 파티장을 따라 들어가고, 뒤늦게 온 파티원은 인스턴스가 있을 때 스스로 요청해 합류한다 — NOT_LEADER 거부는 정상).
				if (GoesDungeon(b) && !OnTownTrip(b) && b.spawnKnown && !b.dead && now >= b.nextDungeonEnterUs)
				{
					if (b.roomKind == static_cast<int>(Protocol::ROOM_KIND_DUNGEON))
					{
						// Dungeon 봇은 걸어가서 요청하므로 포털 앞에 왔을 때만 보낸다(--dungeon은 서버 PortalNoRange로 어디서나)
						const array<float, 3>* exit = FindPortal(b, DUNGEON_EXIT_PORTAL);
						if (b.dungeonExitAtUs != 0 && now >= b.dungeonExitAtUs && exit != nullptr
							&& (b.profile != BotProfile::Dungeon || IsNear(b, (*exit)[0], (*exit)[1], PORTAL_STOP_CM)))
						{
							b.nextDungeonEnterUs = now + 2000 * 1000LL;
							Protocol::CS_PORTAL_PACKET portal;
							portal.set_portal_id(DUNGEON_EXIT_PORTAL);
							SendPacket(b, Protocol::CS_PORTAL, portal);
							GStat.dungeonExitSent.fetch_add(1);
						}
					}
					else if (const array<float, 3>* entrance = FindPortal(b, DUNGEON_ENTRANCE_PORTAL); entrance != nullptr
						&& (b.profile != BotProfile::Dungeon || IsNear(b, (*entrance)[0], (*entrance)[1], PORTAL_SEND_CM)))
					{
						b.nextDungeonEnterUs = now + 2000 * 1000LL + (rand() % 1000) * 1000LL;
						bool request = true;
						if (partySize > 1)
						{
							const bool full = static_cast<int>(b.partyMembers.size()) >= partySize;
							const bool waited = now - b.loginSentUs > 15 * 1000000LL;
							if (b.partyLeaderId == 0) request = waited;                       // 파티가 안 맺어지면 혼자 들어간다
							else if (b.partyLeaderId == b.objectId) request = full || waited;
							else request = waited;                                            // 파티원: 파티장이 먼저 들어간 인스턴스에 합류
						}
						if (request)
						{
							Protocol::CS_PORTAL_PACKET portal;
							portal.set_portal_id(DUNGEON_ENTRANCE_PORTAL);
							SendPacket(b, Protocol::CS_PORTAL, portal);
							GStat.dungeonEnterSent.fetch_add(1);
						}
					}
				}
				// 포털(--portal-interval, L5): 가장 가까운 포털에 요청한다. 반경 밖·재사용 대기·시전 중이면 서버가 응답 없이 버린다.
				// --chaos면 5%는 없는 포털 id.
				if (GConfig.portalIntervalMs > 0 && !b.portals.empty() && now >= b.nextPortalUs)
				{
					const int half = GConfig.portalIntervalMs / 2;
					b.nextPortalUs = now + (GConfig.portalIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					int portalId = 0;
					float bestSq = FLT_MAX;
					for (const array<float, 3>& p : b.portals)
					{
						const float dx = p[0] - b.x, dy = p[1] - b.y;
						if (dx * dx + dy * dy < bestSq) { bestSq = dx * dx + dy * dy; portalId = static_cast<int>(p[2]); }
					}
					if (GConfig.chaos && rand() % 20 == 0) portalId = 9000 + rand() % 100;
					Protocol::CS_PORTAL_PACKET portal;
					portal.set_portal_id(portalId);
					SendPacket(b, Protocol::CS_PORTAL, portal);
					GStat.portalSent.fetch_add(1);
				}
				// ---- A5.2 프로필 행동
				// 채팅(Chat): 짧은 문장 하나. 서버 최소 간격(500ms)보다 훨씬 길게
				if (ChatsOften(b) && canAct && now >= b.nextChatUs)
				{
					static const char* const kChat[] = { "hi", "anyone party?", "selling potions", "lfg dungeon", "where is the auction npc", "gg", "brb", "nice drop!", "wts plate armor", "ok" };
					const int half = GConfig.chatIntervalMs / 2;
					const bool first = b.nextChatUs == 0;
					b.nextChatUs = now + (GConfig.chatIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
					if (!first)
					{
						Protocol::CS_CHAT_PACKET chat;
						chat.set_message((GConfig.chaos && rand() % 20 == 0) ? string(300, 'x') : kChat[rand() % (sizeof(kChat) / sizeof(kChat[0]))]);
						SendPacket(b, Protocol::CS_CHAT, chat);
						GStat.chatSent.fetch_add(1);
					}
				}
				// 줍기(Loot): 드랍이 300cm 안이면 줍기 요청(응답이 올 때까지 다음 아이템 요청 없음), 인벤토리가 거의 차면 버리기
				if (PicksUpDrops(b) && b.inventoryKnown)
				{
					if (!b.itemOpPending && canAct && !b.dead && looting && now >= b.nextPickupUs)
					{
						const array<float, 3>& d = b.drops[b.pickupTarget];
						const float dx = d[0] - b.x, dy = d[1] - b.y;
						if (dx * dx + dy * dy <= 280.f * 280.f)
						{
							Protocol::CS_PICKUP_ITEM_PACKET pick;
							pick.set_object_id((GConfig.chaos && rand() % 20 == 0) ? 99999999 : b.pickupTarget);
							SendItemAct(b, now, BotItemAct::Pickup, Protocol::CS_PICKUP_ITEM, pick);
							GStat.pickupSent.fetch_add(1);
							b.nextPickupUs = now + 300 * 1000LL;
						}
					}
					// 모험가 봇은 가방이 차면 버리지 않고 마을에 가서 판다
					if (!IsAdventurer(b) && !b.itemOpPending && !b.dead && BagRows(b) >= b.maxSlots - 10 && now >= b.nextDropItemUs)
					{
						long long dbId = 0;
						int seen = 0;
						for (const auto& [id, item] : b.items)
							if (item.equip == 0 && rand() % ++seen == 0) dbId = id;
						if (dbId != 0)
						{
							Protocol::CS_DROP_ITEM_PACKET drop;
							drop.set_item_db_id(dbId);
							SendItemAct(b, now, BotItemAct::Drop, Protocol::CS_DROP_ITEM, drop);
							GStat.dropItemSent.fetch_add(1);
							b.pickupTarget = 0;
							b.nextDropItemUs = now + 2000 * 1000LL;
						}
					}
				}
				// 거래(Trade): 마을에서 시야 안의 다른 거래 봇(나보다 오브젝트 id가 큰 쪽 — 서로 동시에 요청하지 않게)을 골라 다가가 요청한다.
				// 진행(제시·잠금·확정)은 SC_TRADE_STATE에 반응해 보낸다. 40초가 넘으면 취소한다(서버 시간 초과보다 먼저)
				if (b.profile == BotProfile::Trade && canAct && !b.dead && b.inventoryKnown && InTownRoom(b))
				{
					if (b.tradeActive && now - b.tradeStartUs > 40 * 1000000LL)
					{
						SendPacket(b, Protocol::CS_TRADE_CANCEL, Protocol::CS_TRADE_CANCEL_PACKET());
						GStat.tradeCancelSent.fetch_add(1);
						b.tradeActive = false;
						b.nextTradeUs = now + 5000 * 1000LL;
					}
					else if (!b.tradeActive && now >= b.nextTradeUs)
					{
						auto pit = b.tradeTargetId != 0 ? b.players.find(b.tradeTargetId) : b.players.end();
						if (pit == b.players.end() || now - b.tradeStartUs > 15 * 1000000LL)
						{
							b.tradeTargetId = 0;
							float best = FLT_MAX;
							{
								lock_guard<mutex> lock(GTradeIdsLock);
								for (const auto& [id, pos] : b.players)
								{
									if (id <= b.objectId || GTradeObjectIds.count(id) == 0) continue;
									const float dx = pos.first - b.x, dy = pos.second - b.y;
									if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; b.tradeTargetId = id; }
								}
							}
							b.tradeStartUs = now;
							if (b.tradeTargetId == 0) b.nextTradeUs = now + 2000 * 1000LL;
						}
						else
						{
							const float dx = pit->second.first - b.x, dy = pit->second.second - b.y;
							if (dx * dx + dy * dy <= 350.f * 350.f)
							{
								Protocol::CS_TRADE_REQUEST_PACKET req;
								req.set_target_id((GConfig.chaos && rand() % 20 == 0) ? b.objectId : b.tradeTargetId);
								SendPacket(b, Protocol::CS_TRADE_REQUEST, req);
								GStat.tradeRequestSent.fetch_add(1);
								b.tradeActive = true;
								b.tradeStartUs = now;
								b.tradeOfferSent = b.tradeLockSent = b.tradeConfirmSent = false;
								b.tradeRetries = 0;
							}
						}
					}
				}
				// 경매(Auction): 경매 NPC 앞에서 검색·등록·구매·취소·내 목록·수령을 섞는다. 응답을 받은 뒤 다음 요청(5초 넘으면 포기)
				if (b.profile == BotProfile::Auction && canAct && !b.dead && b.inventoryKnown && InTownRoom(b) && b.auctionNpcId != 0)
				{
					if (b.auctionPending && now - b.auctionSentUs > 5000 * 1000LL) b.auctionPending = false;
					const float dx = b.auctionNpcX - b.x, dy = b.auctionNpcY - b.y;
					if (!b.auctionPending && dx * dx + dy * dy <= 380.f * 380.f && now >= b.nextAuctionUs)
					{
						const int half = GConfig.auctionIntervalMs / 2;
						b.nextAuctionUs = now + (GConfig.auctionIntervalMs - half + rand() % (2 * half + 1)) * 1000LL;
						long long regDbId = 0, regCount = 0;
						{
							int seen = 0;
							for (const auto& [id, item] : b.items)
								if (item.equip == 0 && item.count > 0 && rand() % ++seen == 0) { regDbId = id; regCount = item.count; }
						}
						const bool canSearch = now >= b.nextAuctionSearchUs;
						int kind = 4;
						const int r = rand() % 100;
						if (!b.myKnown) kind = 4;
						else if (!b.mails.empty() && r < 25) kind = 5;
						else if (r < 50 && canSearch) kind = 0;
						else if (r < 70 && regDbId != 0 && b.myListings.size() < 10) kind = 1;
						else if (r < 92 && !b.otherListings.empty()) kind = 2;
						else if (r < 96 && !b.myListings.empty()) kind = 3;
						else if (canSearch) kind = 0;
						const bool bad = GConfig.chaos && rand() % 20 == 0;
						switch (kind)
						{
						case 0:
						{
							Protocol::CS_AUCTION_SEARCH_PACKET pkt;
							pkt.set_query(Protocol::AUCTION_QUERY_SEARCH);
							pkt.set_slot(bad ? 9 : 0);
							pkt.set_sort(static_cast<Protocol::AuctionSort>(rand() % 3));
							pkt.set_desc(rand() % 2 == 0);
							SendPacket(b, Protocol::CS_AUCTION_SEARCH, pkt);
							b.nextAuctionSearchUs = now + 5500 * 1000LL;   // 서버 AuctionSearchIntervalMs 5초
							break;
						}
						case 1:
						{
							Protocol::CS_AUCTION_REGISTER_PACKET pkt;
							pkt.set_npc_id(b.auctionNpcId);
							pkt.set_item_db_id(regDbId);
							pkt.set_count(regCount > 1 ? 1 + rand() % static_cast<int>(min<long long>(regCount, 5)) : 1);
							pkt.set_unit_price(bad ? 0 : 10 + rand() % 191);
							SendPacket(b, Protocol::CS_AUCTION_REGISTER, pkt);
							break;
						}
						case 2:
						{
							const Bot::Listing& l = b.otherListings[rand() % b.otherListings.size()];
							Protocol::CS_AUCTION_BUY_PACKET pkt;
							pkt.set_listing_id(bad ? 999999999 : l.id);
							long long cnt = 1 + rand() % static_cast<int>(min<long long>(l.count, 3));
							if (l.unitPrice > 0) cnt = max(1LL, min(cnt, b.gold / l.unitPrice));
							pkt.set_count(cnt);
							SendPacket(b, Protocol::CS_AUCTION_BUY, pkt);
							break;
						}
						case 3:
						{
							Protocol::CS_AUCTION_CANCEL_PACKET pkt;
							pkt.set_npc_id(b.auctionNpcId);
							pkt.set_listing_id(b.myListings[rand() % b.myListings.size()]);
							SendPacket(b, Protocol::CS_AUCTION_CANCEL, pkt);
							break;
						}
						case 5:
						{
							Protocol::CS_MAIL_CLAIM_PACKET pkt;
							pkt.set_npc_id(b.auctionNpcId);
							pkt.set_mail_id(b.mails.front());
							SendPacket(b, Protocol::CS_MAIL_CLAIM, pkt);
							break;
						}
						default:
							SendPacket(b, Protocol::CS_AUCTION_MY, Protocol::CS_AUCTION_MY_PACKET());
							break;
						}
						b.auctionPending = true;
						b.auctionPendingKind = kind;
						b.auctionSentUs = now;
						GStat.auctionSent[kind].fetch_add(1);
					}
				}
				if (now >= b.nextPingUs)
				{
					b.nextPingUs = now + GConfig.pingIntervalMs * 1000LL;
					Protocol::CS_PING_PACKET ping;
					ping.set_client_time(now);
					ping.set_client_time_ms(ClientTimeMs(now));
					SendPacket(b, Protocol::CS_PING, ping);
					// chaos: 살아 있을 때·대기 시간 전에도 가끔 부활을 요청한다(서버가 조용히 버려야 한다)
					if (GConfig.chaos && rand() % 4 == 0)
					{
						Protocol::CS_REVIVE_PACKET revive;
						SendPacket(b, Protocol::CS_REVIVE, revive);
						GStat.reviveSent.fetch_add(1);
					}
				}
			}

			if (b.sock != INVALID_SOCKET && b.state != BotState::Closed)
			{
				WSAPOLLFD fd{};
				fd.fd = b.sock;
				fd.events = POLLRDNORM;
				if (b.state == BotState::Connecting || !b.pending.empty()) fd.events |= POLLWRNORM;
				fds.push_back(fd);
				owners.push_back(&b);
			}
		}

		if (fds.empty())
		{
			this_thread::sleep_for(chrono::milliseconds(5));
			continue;
		}

		int ready = WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), 5);
		if (ready <= 0) continue;

		for (size_t i = 0; i < fds.size(); ++i)
		{
			Bot& b = *owners[i];
			const short ev = fds[i].revents;
			if (ev == 0) continue;

			if (b.state == BotState::Connecting)
			{
				int err = 0; int len = sizeof(err);
				getsockopt(b.sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
				if (err != 0 || (ev & (POLLERR | POLLHUP | POLLNVAL)))
				{
					GStat.connectFail.fetch_add(1);
					closesocket(b.sock); b.sock = INVALID_SOCKET; b.state = BotState::Closed;
					ScheduleRetry(b);
				}
				else if (ev & POLLWRNORM)
				{
					OnConnected(b);
				}
				continue;
			}

			if (ev & POLLRDNORM)
			{
				bool closed = false;
				while (true)
				{
					int n = recv(b.sock, reinterpret_cast<char*>(tmp.data()), static_cast<int>(tmp.size()), 0);
					if (n > 0)
					{
						GStat.bytesRecv.fetch_add(n);
						const int epoch = GStat.windowEpoch.load(std::memory_order_relaxed);
						if (b.windowEpoch != epoch) { b.windowEpoch = epoch; b.windowBytes = 0; }
						b.windowBytes += n;
						long long prevMax = GStat.maxBotBytesWindow.load(std::memory_order_relaxed);
						while (b.windowBytes > prevMax && !GStat.maxBotBytesWindow.compare_exchange_weak(prevMax, b.windowBytes)) {}
						b.rbuf.insert(b.rbuf.end(), tmp.begin(), tmp.begin() + n);
						if (n < static_cast<int>(tmp.size())) break;
					}
					else if (n == 0) { closed = true; break; }
					else
					{
						if (WSAGetLastError() != WSAEWOULDBLOCK) closed = true;
						break;
					}
				}
				if (!ProcessRecvBuffer(b, samples)) closed = true;
				if (closed) { CloseBot(b, true); continue; }
			}

			if ((ev & POLLWRNORM) && !FlushPending(b)) { CloseBot(b, true); continue; }
			if (ev & (POLLERR | POLLHUP | POLLNVAL)) CloseBot(b, true);
		}
	}

	for (Bot& b : bots)
		if (b.sock != INVALID_SOCKET) CloseBot(b, false);
}

}
