#include "pch.h"
#include "Game/Object/Player.h"
#include "Data/ServerData.h"
#include "Utils/Metrics.h"
#include "Game/Room/Room.h"
#include "Game/Room/RoomTrade.h"

Player::Player(shared_ptr<GameSession> ownerSession, Protocol::PlayerType type) 
	: Character(Protocol::ObjectType::OBJECT_TYPE_PLAYER), _ownerSession(ownerSession)
{
	_objectInfo.set_player_type(type);
	// 기본 스탯은 체형 공용, 레벨별(PlayerStatTable). 여기서는 시작 레벨로 채우고, DB 레벨은 InitFromDb가 반영한다(A2.5).
	_objectInfo.set_level(PLAYER_START_LEVEL);
	if (const StatData* statData = DataManager::GetPlayerStatData(PLAYER_START_LEVEL)) {
		_statInfo.InitFromData(_objectInfo.mutable_stat(), *statData);
	}

	_maxSpeed = _statInfo.GetMoveSpeed();

	// 장착 목록은 항상 슬롯 EQUIP_SLOT_COUNT(7)칸(비면 0). 저장·기본 장비는 MC3.3.
	_objectInfo.clear_equip_items();
	for (int i = 0; i < EQUIP_SLOT_COUNT; ++i)
		_objectInfo.add_equip_items(0);
}

WeaponType Player::GetWeaponType() const
{
	const int weaponId = GetEquippedItem(Protocol::EQUIP_PART_WEAPON);
	if (weaponId == 0) return WeaponType::Unarmed;
	const ItemData* item = DataManager::GetItemData(weaponId);
	return item ? item->weaponType : WeaponType::Unarmed;
}

int Player::GetEquippedItem(Protocol::EquipPart part) const
{
	const int index = static_cast<int>(part) - 1;
	if (index < 0 || index >= _objectInfo.equip_items_size()) return 0;
	return _objectInfo.equip_items(index);
}

void Player::SetEquippedItem(Protocol::EquipPart part, int itemId)
{
	const int index = static_cast<int>(part) - 1;
	if (index < 0 || index >= EQUIP_SLOT_COUNT) return;
	while (_objectInfo.equip_items_size() < EQUIP_SLOT_COUNT)
		_objectInfo.add_equip_items(0);
	_objectInfo.set_equip_items(index, itemId);
}

void Player::RecalcStat()
{
	// 레벨은 DB에서 오고(InitFromDb, 그 전에는 시작 레벨) 경험치로 오른다(AddExp, A2.3b). 행이 있는지는 InitFromDb·AddExp가 확인했다.
	const StatData* base = DataManager::GetPlayerStatData(_objectInfo.level());
	if (base == nullptr) return;

	int bonusAttackDamage = 0;
	int bonusMaxHp = 0;
	int bonusMaxMp = 0;
	for (int itemId : _objectInfo.equip_items())
	{
		if (itemId == 0) continue;
		if (const ItemData* item = DataManager::GetItemData(itemId))
		{
			bonusAttackDamage += item->bonusAttackDamage;
			bonusMaxHp += item->bonusMaxHp;
			bonusMaxMp += item->bonusMaxMp;
		}
	}
	_statInfo.ApplyFinalStat(*base, bonusAttackDamage, bonusMaxHp, bonusMaxMp);
	_maxSpeed = _statInfo.GetMoveSpeed();
}

Player::ExpGain Player::PreviewExp(int64_t amount) const
{
	ExpGain result;
	result.oldLevel = result.newLevel = _objectInfo.level();
	result.newExp = _dbPlayerData.exp;
	const int maxLevel = DataManager::GetPlayerMaxLevel();
	if (amount <= 0 || result.oldLevel >= maxLevel)
	{
		// 최대 레벨에서는 쌓지 않는다(D-253 — 경험치 0으로 고정)
		if (result.oldLevel >= maxLevel) result.newExp = 0;
		return result;
	}
	result.gained = amount;

	int level = result.oldLevel;
	// 넘침 방지: 남은 레벨 전부의 필요량을 넘는 양은 의미가 없다(개발 지급은 Room이 상한을 본다)
	int64_t exp = _dbPlayerData.exp + std::min<int64_t>(amount, INT64_MAX / 2);
	while (level < maxLevel)
	{
		const StatData* row = DataManager::GetPlayerStatData(level);
		if (row == nullptr || row->expToNext <= 0 || exp < row->expToNext) break;
		exp -= row->expToNext;
		++level;
	}
	if (level >= maxLevel) exp = 0;
	result.newExp = exp;
	result.newLevel = level;
	return result;
}

Player::ExpGain Player::AddExp(int64_t amount)
{
	const ExpGain result = PreviewExp(amount);
	_dbPlayerData.exp = result.newExp;

	if (result.LeveledUp())
	{
		// 새 레벨 행 + 장비 보너스로 다시 계산하고 HP·MP를 가득 채운다(D-253). 죽어 있으면 HP는 그대로(FillHpMp)
		_objectInfo.set_level(result.newLevel);
		RecalcStat();
		_statInfo.FillHpMp();
	}
	return result;
}

Player::~Player()
{
	LOG_DEBUG("Object", "~Player[{}]", _objectInfo.id());
	_ownerSession.reset();
}

void Player::Update(float deltaTime)
{
	Character::Update(deltaTime);
}

void Player::OnDamaged(int damage, int attackerId, std::shared_ptr<Character> attacker, int skillId)
{
	// 안전 구역 안에서는 피해를 받지 않는다(L3, D-195). 즉시·지연 투사체·장판 피해가 모두 여기로 모인다.
	if (auto room = GetCurrentRoom()) {
		if (room->GetGameMap().IsInSafeZone(GetPosition())) return;
	}
	Character::OnDamaged(damage, attackerId, attacker, skillId);
}

void Player::OnDead(std::shared_ptr<Character> attacker)
{
	// 조준 해제는 상태만 바꾼다 — 원격 클라이언트는 SC_DEAD로, 본인 클라이언트는 자기 사망 처리로 끈다(DECISIONS 2026-11-09).
	CancelSkillAim();
	Metrics::PlayerDeaths.fetch_add(1);
	deadAtMs = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();
	// 거래 중에 죽으면 거래를 취소한다(A4.1). 확정 중(DB 결과 대기)이면 그대로 둔다 — DB 결과가 권위다.
	if (tradeId != 0)
	{
		if (shared_ptr<Room> room = GetCurrentRoom())
			room->GetTrade().CancelTradeOf(static_pointer_cast<Player>(shared_from_this()), Protocol::TRADE_RESULT_DEAD);
	}
	Character::OnDead(attacker);
}

// 지금 있는 Room 레벨의 WorldTable 행. 아직 Room이 없으면(로그인 처리 중) 처음 들어갈 레벨([World] MapName)의 행.
const WorldData* Player::CurrentWorldData() const
{
	if (shared_ptr<Room> room = GetCurrentRoom())
	{
		if (const WorldData* world = room->GetWorldData()) return world;
	}
	return DataManager::GetWorldData(GServerConfig.mapName);   // 서버 시작 때 존재를 확인했다
}

int Player::GetReviveDelayMs() const
{
	const WorldData* world = CurrentWorldData();
	return world ? world->reviveDelaySec * 1000 : 0;
}

void Player::SaveKickLog(KickLogReason reason, const string& detail) const
{
	if (isDummy) return;   // 더미 봇은 모두 한 계정이라 기록이 뜻이 없다
	GDbWorker->PushDbJob(&DatabaseWorker::SaveKickLog, GetAccountUID(), GetPlayerUID(), reason, detail);
}

long long Player::ToPlayerTime(long long nowMs)
{
	const shared_ptr<GameSession> session = GetSession();
	return session ? nowMs - session->PlayerTimeOffsetMs() : nowMs;
}

void Player::ResetMoveBudget(long long nowMs)
{
	moveGuard.budgetCm = 0.f;
	moveGuard.lastAccrueMs = ToPlayerTime(nowMs);
}

void Player::RestartMoveGuard(long long nowMs)
{
	++moveGuard.correctionSeq;
	ResetMoveBudget(nowMs);
	moveGuard.navFloor = {};
	castOrigin.reset();
}

float Player::GetMoveSpeedLimit(const MovementData& rule) const
{
	return _objectInfo.stat().move_speed() * rule.speedTolerance * aim.speedMul;
}

void Player::AccrueMoveBudget(long long playerMs, const MovementData& rule)
{
	const float maxSpeed = GetMoveSpeedLimit(rule);
	const float budgetCap = maxSpeed * rule.moveBudgetMs / 1000.f;
	// 이동 잠금 구간(~moveLockUntilMs)의 시간은 예산으로 쌓지 않는다(D-199).
	// 서버가 예산을 다시 시작한 시각(ResetMoveBudget)보다 이른 이동이 올 수 있다 — 그동안은 쌓이지 않고 시각도 되돌리지 않는다.
	const long long from = max(moveGuard.lastAccrueMs, min(playerMs, moveLockUntilMs));
	// 서버가 조준을 끄기 전의 시간은 조준 배율로 쌓는다
	const long long aimedMs = max(0LL, min(playerMs, aim.endedAtMs) - from);
	const float aimedSpeed = _objectInfo.stat().move_speed() * rule.speedTolerance * aim.endedSpeedMul;
	const long long restMs = max(0LL, playerMs - from) - aimedMs;
	moveGuard.budgetCm = min(budgetCap, moveGuard.budgetCm + (aimedSpeed * aimedMs + maxSpeed * restMs) / 1000.f);
	moveGuard.lastAccrueMs = max(moveGuard.lastAccrueMs, playerMs);
}

float Player::GetMoveAllowance(long long playerMs, const MovementData& rule) const
{
	// 잠금 중에는 여유가 없다. 빚이 있어도 제자리에서 도는 이동(거리 0)은 받는다.
	if (IsMoveLocked(playerMs)) return max(0.f, moveGuard.budgetCm);
	return moveGuard.budgetCm + SlackCm(rule.moveSlackMs);
}

void Player::BeginMoveLock(long long playerMs, long long lockMs, const MovementData& rule)
{
	castOrigin.reset();
	if (lockMs <= 0) return;
	castOrigin = GetPosition();
	AccrueMoveBudget(playerMs, rule);   // 잠그기 전 시간은 평소대로 정산
	moveLockUntilMs = max(moveLockUntilMs, playerMs + lockMs);
	moveGuard.budgetCm = min(moveGuard.budgetCm, SlackCm(rule.moveLockSlackMs));
}

void Player::SetSkillAim(const SkillData* skill, long long playerMs, long long nowMs)
{
	if (const MovementData* rule = DataManager::GetMovementData(PLAYER_MOVEMENT_ID))   // 서버 시작 때 존재를 확인했다
		AccrueMoveBudget(playerMs, *rule);
	aim.endedAtMs = 0;   // 앞의 시간은 모두 정산했다
	if (skill == nullptr)
	{
		ClearSkillAim();
		return;
	}
	aim.skillId = skill->skillId;
	aim.speedMul = skill->aimMoveSpeedMul;
	aim.deadlineMs = nowMs + skill->aimMaxMs;
	_objectInfo.set_aim_skill_id(aim.skillId);
}

void Player::CancelSkillAim()
{
	if (IsSkillAiming())
	{
		aim.endedSpeedMul = aim.speedMul;
		aim.endedAtMs = ToPlayerTime(chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count());
	}
	ClearSkillAim();
}

void Player::ClearSkillAim()
{
	aim.skillId = 0;
	aim.speedMul = 1.f;
	aim.deadlineMs = 0;
	_objectInfo.set_aim_skill_id(0);
}

// 부활 규칙의 HP(= StatComponent::Revive): 최대치 × WorldTable.ReviveHpPercent, 최소 1
static int ReviveHp(int maxHp, const WorldData* world)
{
	const int percent = world ? world->reviveHpPercent : 100;
	return std::max(1, static_cast<int>(static_cast<long long>(maxHp) * percent / 100));
}

bool Player::InitFromDb(const DB_PlayerInfo& info, const DB_PlayerData& data)
{
	// 레벨(A2.5): DB 레벨의 기본 스탯 행이 없으면 들이지 않는다(스탯을 지어내지 않는다).
	if (DataManager::GetPlayerStatData(data.level) == nullptr)
	{
		LOG_ERROR("Player", "PlayerId {} 의 Level {} 이 PlayerStatTable에 없습니다", info.playerUID, data.level);
		return false;
	}

	_dbPlayerInfo = info;
	_dbPlayerData = data;
	_objectInfo.set_level(data.level);

	// 액티브 칸(A3.6): DB 값을 그대로 기억하고(lastSavedQuickSlots), 쓸 수 없는 종류(ItemTable에 없음·사용 효과 없음)는 메모리에서만 비운다.
	// 비운 칸은 다음 저장 때 DB에서도 지워진다.
	lastSavedQuickSlots = data.quickSlots;
	quickSlots = data.quickSlots;
	for (int32_t& slotItem : quickSlots)
	{
		if (slotItem == 0) continue;
		const ItemData* slotData = DataManager::GetItemData(slotItem);
		if (slotData == nullptr || slotData->useEffect == ItemUseEffect::None)
		{
			LOG_WARN("Player", "액티브 칸의 아이템을 비웁니다 (PlayerId {}, ItemId {}: ItemTable에 없거나 사용할 수 없는 종류)", info.playerUID, slotItem);
			slotItem = 0;
		}
	}

	// 아이템(A3.3): Player_Item의 인벤토리·장착 행을 메모리에 올린다.
	//  - ItemTable에 없는 종류·수량 0 이하는 경고 후 올리지 않는다(DB 행은 지우지 않는다. 장착 중이었다면 DB에서 인벤토리로만 내린다).
	//  - 장착 행이 맞지 않으면(슬롯 범위 밖, 아이템 슬롯과 다름) 인벤토리로 내리고 pendingEquipFix에 적어 DB도 고치게 한다.
	//  - 인벤토리 행은 DB의 칸 번호(BagSlot)를 그대로 쓴다. 내리는 행의 칸은 모든 행을 읽은 뒤 앞의 빈 칸으로 정한다(A6.1).
	inventory = Inventory();
	pendingEquipFix.clear();
	std::vector<int64_t> demoted;          // 메모리에 올렸지만 인벤토리로 내리는 장착 행
	std::vector<int64_t> demotedUnknown;   // 메모리에 올리지 않는 장착 행(DB에서만 내린다)
	for (const DB_ItemRow& row : data.items)
	{
		const ItemData* item = DataManager::GetItemData(row.itemId);
		if (item == nullptr || row.count < 1)
		{
			LOG_WARN("Player", "Player_Item 행을 올리지 않습니다 (PlayerId {}, ItemDbId {}, ItemId {}, Count {}: ItemTable에 없거나 수량 오류)",
				info.playerUID, row.itemDbId, row.itemId, row.count);
			// 장착 중이던 행이면 DB에서는 인벤토리로 내린다. 그대로 두면 메모리에는 빈 슬롯인데 DB의 장착 슬롯
			// (유니크 인덱스)을 계속 차지해, 그 슬롯에 다른 아이템을 장착하는 요청이 매번 DB_ERROR가 된다.
			// 인벤토리에 있던 행은 그 칸을 계속 차지하므로 다른 행을 넣지 않게 표시해 둔다.
			if (row.location == ITEM_LOC_EQUIPPED)
				demotedUnknown.push_back(row.itemDbId);
			else
				inventory.ReserveSlot(row.bagSlot);
			continue;
		}

		ItemInstance instance{ row.itemDbId, row.itemId, row.count, 0, row.location == ITEM_LOC_EQUIPPED ? -1 : row.bagSlot };
		if (row.location == ITEM_LOC_EQUIPPED)
		{
			const int slot = row.equipSlot;
			const bool valid = slot >= Protocol::EQUIP_PART_HEAD && slot <= Protocol::EQUIP_PART_OFFHAND &&
				static_cast<int>(item->slot) == slot && GetEquippedItem(static_cast<Protocol::EquipPart>(slot)) == 0;
			if (valid)
			{
				instance.equipPart = slot;
				SetEquippedItem(static_cast<Protocol::EquipPart>(slot), row.itemId);
			}
			else
			{
				LOG_WARN("Player", "장착 행을 인벤토리로 내립니다 (PlayerId {}, ItemDbId {}, EquipSlot {}, ItemId {}: 슬롯이 없거나 아이템 슬롯과 다름)",
					info.playerUID, row.itemDbId, slot, row.itemId);
				demoted.push_back(row.itemDbId);
			}
		}
		inventory.Set(instance);
	}

	// 보조손(방패)은 한손검 전용 (MC4.2f). 저장 값이 어긋나 있으면 방패만 인벤토리로 내린다(DB도 고친다).
	if (GetEquippedItem(Protocol::EQUIP_PART_OFFHAND) != 0 && GetWeaponType() != WeaponType::Sword)
	{
		LOG_WARN("Player", "보조손을 인벤토리로 내립니다 (PlayerId {}, ItemId {}: 무기가 한손검이 아님)",
			info.playerUID, GetEquippedItem(Protocol::EQUIP_PART_OFFHAND));
		const int64_t offhandDbId = inventory.GetEquippedDbId(Protocol::EQUIP_PART_OFFHAND);
		if (const ItemInstance* offhand = inventory.Find(offhandDbId))
		{
			ItemInstance moved = *offhand;
			moved.equipPart = 0;
			inventory.Set(moved);
			demoted.push_back(offhandDbId);
		}
		SetEquippedItem(Protocol::EQUIP_PART_OFFHAND, 0);
	}

	// 내린 행에 칸을 준다. 버리지 않기 위해 가득 차 있어도 받는다(칸 수를 넘는 번호 — 새로 들어오는 아이템은 그 칸을 쓰지 못한다).
	for (const int64_t dbId : demoted)
	{
		const ItemInstance* found = inventory.Find(dbId);
		if (found == nullptr) continue;
		ItemInstance moved = *found;
		moved.slot = inventory.FirstFreeSlotUnbounded();
		inventory.Set(moved);
		pendingEquipFix.emplace_back(dbId, moved.slot);
	}
	for (const int64_t dbId : demotedUnknown)
	{
		const int slot = inventory.FirstFreeSlotUnbounded();
		inventory.ReserveSlot(slot);
		pendingEquipFix.emplace_back(dbId, slot);
	}

	// 로그인 HP = DB 값(A2.5)을 장비 반영 최대치 안으로. 0 이하(죽은 채 저장된 옛 값)는 부활 규칙 값으로 살아서 입장한다(D-149).
	// 저장한 적이 없는 캐릭터는 최대치 — 가입 때 넣는 HP는 장비 보너스 전 값(D-113)이라 그대로 쓰면 깎인 채 시작한다.
	RecalcStat();
	const int maxHp = _statInfo.GetMaxHp();
	const int hp = data.neverSaved ? maxHp : (data.hp > 0 ? std::min(data.hp, maxHp) : ReviveHp(maxHp, CurrentWorldData()));
	_objectInfo.mutable_stat()->set_hp(hp);
	// MP는 저장하지 않는다 — 로그인 때 가득(D-254)
	_statInfo.SetMp(_statInfo.GetMaxMp());

	// DB에 있는 값을 기억한다. 위에서 HP를 고쳤다면 스냅숏이 달라 다음 저장 때 DB에도 반영된다.
	lastSavedProgress = DB_PlayerProgress{ data.level, data.exp, data.hp };

	// 퀘스트(Q1): QuestTable에 없는 행(테이블에서 뺀 퀘스트)은 경고 후 올리지 않는다(DB 행은 그대로 둔다).
	// 처치 수는 0 ~ Count로 자르고, 수집형은 0으로 둔다(인벤토리 수량으로 판정). DB 값은 그대로 기억해 커졌을 때만 저장한다.
	quests.clear();
	lastSavedQuestProgress.clear();
	for (const DB_QuestRow& row : data.quests)
	{
		const QuestData* quest = DataManager::GetQuestData(row.questId);
		if (quest == nullptr || (row.state != Protocol::QUEST_STATE_ACTIVE && row.state != Protocol::QUEST_STATE_COMPLETED))
		{
			LOG_WARN("Player", "Player_Quest 행을 올리지 않습니다 (PlayerId {}, QuestId {}, State {}: QuestTable에 없거나 상태 오류)", info.playerUID, row.questId, row.state);
			continue;
		}
		QuestEntry entry;
		entry.state = static_cast<Protocol::QuestState>(row.state);
		entry.progress = quest->kind == QuestKind::Kill ? std::clamp(row.progress, 0, quest->count) : 0;
		quests[row.questId] = entry;
		if (entry.state == Protocol::QUEST_STATE_ACTIVE)
			lastSavedQuestProgress[row.questId] = row.progress;
	}
	hasMailAtLogin = data.hasMail != 0;
	return true;
}

QuestProgressList Player::MakeQuestSaveList() const
{
	QuestProgressList out;
	for (const auto& [questId, entry] : quests)
	{
		if (entry.state != Protocol::QUEST_STATE_ACTIVE) continue;
		const auto saved = lastSavedQuestProgress.find(questId);
		if (saved == lastSavedQuestProgress.end() || entry.progress > saved->second)
			out.emplace_back(questId, entry.progress);
	}
	return out;
}

DB_PlayerProgress Player::MakeProgressSnapshot() const
{
	DB_PlayerProgress snapshot;
	snapshot.level = _objectInfo.level();
	snapshot.exp = _dbPlayerData.exp;   // 메모리의 지금 경험치(AddExp가 갱신 — A2.3b)
	snapshot.hp = _statInfo.IsDead() ? ReviveHp(_statInfo.GetMaxHp(), CurrentWorldData()) : _statInfo.GetHp();
	return snapshot;
}

