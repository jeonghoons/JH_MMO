#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Protocol/JMProtocol.h"
#include "Player/QuickSlot.h"
#include "JMObjectManager.generated.h"

class AJMCharacterBase;
class AJMMyPlayer;
class ADropItemActor;
enum class EWeaponType : uint8;

// ---- 내 캐릭터 HUD 이벤트(CC9, D-327) ----
// 패킷 처리·시전·상호작용이 HUD 위젯을 직접 찾지 않고 UJMObjectManager의 델리게이트로 알린다. HUD(UCombatHudWidget)가 NativeConstruct에서 구독한다.
// 내 HP·MP·경험치·정체: Fields에 든 항목만 HUD에 반영한다(보낸 값 그대로 — 사망 0, 피해 뒤 남은 HP 등은 ObjectInfo와 다를 수 있다).
struct FJMMyStats
{
	enum EField : uint8 { Identity = 1, Hp = 2, Mp = 4, Exp = 8 };
	uint8 Fields = 0;
	FString Name;
	int32 Level = 0;
	int32 HpValue = 0, MaxHp = 0;
	int32 MpValue = 0, MaxMp = 0;
	int64 ExpValue = 0;
	int32 ExpLevel = 0;

	FJMMyStats& WithIdentity(const FString& InName, int32 InLevel) { Fields |= Identity; Name = InName; Level = InLevel; return *this; }
	FJMMyStats& WithHp(int32 InHp, int32 InMaxHp) { Fields |= Hp; HpValue = InHp; MaxHp = InMaxHp; return *this; }
	FJMMyStats& WithMp(int32 InMp, int32 InMaxMp) { Fields |= Mp; MpValue = InMp; MaxMp = InMaxMp; return *this; }
	FJMMyStats& WithExp(int64 InExp, int32 InLevel) { Fields |= Exp; ExpValue = InExp; ExpLevel = InLevel; return *this; }
};
// 쿨타임: 스킬은 Id = 스킬 슬롯, 아이템은 Id = 아이템 종류. Start는 RemainMs = 전체 길이
enum class EJMCooldownEvent : uint8 { SkillStart, SkillRemain, ItemStart, ItemRemain };
struct FJMCooldownEvent
{
	EJMCooldownEvent Kind = EJMCooldownEvent::SkillStart;
	int32 Id = 0;
	int32 RemainMs = 0;
	int32 TotalMs = 0;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FOnJMMyStatsChanged, const FJMMyStats&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnJMMyQuickSlotsChanged, const TArray<FQuickSlot>&, EWeaponType);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnJMMyCooldown, const FJMCooldownEvent&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnJMDungeonStateChanged, int32 /*State*/, double /*ClearEndSec*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnJMInteractPromptChanged, const FText&);

UCLASS()
class JM_API UJMObjectManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	void ClearObjects();

	void HandleSpawn(const Protocol::ObjectInfo& ObjInfo);
	void HandleDespawn(int32 ObjectId);
	// 내 캐릭터에 대한 SC_MOVE는 서버가 내 이동을 거부했다는 보정이다(CorrectionSeq와 함께 적용).
	void HandleMove(const Protocol::ObjectInfo& ObjInfo, uint32 CorrectionSeq);
	// 다른 대상의 이동(SC_MOVE_OBJECT의 남의 이동, SC_MOVE_BATCH의 항목 — P2 D-307). 내 캐릭터 id면 무시한다(보정은 SC_MOVE_OBJECT로만 옴)
	void HandleRemoteMove(int32 ObjectId, const Protocol::PositionInfo& Position, int32 TargetId);
	// 파티 구성이 바뀌었다(UJMPartyManager가 부름): 다른 플레이어 이름표 색을 다시 칠한다(UI12, D-379)
	void RefreshPlayerNameplates();
	// SC_PLAYER_ATTACK. CooldownMs: 서버가 적용한 쿨타임. 내 시전이면 HUD 슬롯에 표시한다.
	// Seq: 시전자가 보낸 요청 순번. 내 시전은 입력 때 이미 시작했으므로(CP1) 순번이 있으면 다시 재생하지 않는다.
	// TargetId: 대상 지정 스킬의 대상. 투사체 연출이 이 대상을 향해 날아간다.
	void HandlePlayerAttack(int32 AttackerId, int32 SkillId, int32 TargetId, float AimYaw, float AimX, float AimY, int32 CooldownMs, uint32 Seq);
	// SC_MONSTER_ATTACK(D-337). 경고 패턴(Telegraph.TelegraphMs > 0, 보스 전투 D-338)이면 경고 칸을 그리고, 몽타주는 타격 순간이 경고 끝에 오게 늦추고,
	// 돌진은 경고가 끝나면 끝점으로 따라가게 한다
	void HandleMonsterAttack(int32 AttackerId, int32 SkillId, int32 TargetId, float AimYaw, float AimX, float AimY, const struct FMonsterTelegraphInfo& Telegraph);
	// SC_MONSTER_ATTACK_CANCEL: 몬스터가 복귀하거나 잠들어 경고 공격을 그만뒀다. 경고 칸·예약된 동작·돌진을 지운다
	void HandleMonsterAttackCancel(int32 AttackerId);
	// SC_BOSS_PHASE(보스 전투, D-338): 단계 행의 알림 문구를 띄운다(1단계 되돌림은 문구 없음)
	void HandleBossPhase(int32 BossId, int32 Phase, int32 PhaseRowId);
	// SC_ATTACK_RESULT(CP1): 서버가 내 시전을 거부했다. Result = Protocol::AttackResult
	void HandleAttackResult(int32 Result, uint32 Seq, int32 RemainMs);
	void HandleDamage(int32 AttackerId, int32 TargetId, int32 Damage, int32 RemainHp, int32 SkillId);
	// ReviveDelayMs: 내 캐릭터가 죽었을 때 부활 버튼이 켜지기까지의 시간(SC_DEAD.revive_delay_ms, 서버 값)
	void HandleDead(int32 CharacterId, int32 ReviveDelayMs);
	// SC_REVIVE(A2.4): 사망 해제·순간이동·HP 반영. 내 캐릭터면 보정 순번·HUD·부활 창까지.
	void HandleRevive(int32 CharacterId, const Protocol::PositionInfo& Pos, int32 Hp, uint32 CorrectionSeq);
	// SC_TELEPORT(L5): 보간 없이 서버가 정한 자리로 옮긴다. 내 캐릭터면 보정 순번까지.
	void HandleTeleport(int32 CharacterId, const Protocol::PositionInfo& Pos, uint32 CorrectionSeq);
	// SC_ROOM_CHANGE: Room이 바뀌었다.
	// 같은 레벨(DG3b): 다른 Room의 주변 오브젝트를 지우고 내 캐릭터는 남겨 새 자리로 옮긴다.
	// 다른 레벨(DG3c-2, 던전 입장·퇴장): 내 캐릭터의 순번·쿨타임을 TravelCarry에 담고 UJMNetworkManager::TravelToRoomLevel로 레벨을 연다.
	// 새 레벨에서 AJMPlayerController::BeginPlay가 CS_ENTER_ROOM("로딩 끝")을 보내면 본인 SC_ADD_OBJECT가 오고 HandleSpawn이 담아 둔 값을 넣는다.
	void HandleRoomChange(const Protocol::SC_ROOM_CHANGE_PACKET& Pkt);
	// SC_DUNGEON_STATE(DG3c): 던전에 들어온 직후 한 번, 우두머리를 잡으면 한 번 온다. 나갈 때는 오지 않으므로 Room이 바뀔 때 지운다.
	void HandleDungeonState(const Protocol::SC_DUNGEON_STATE_PACKET& Pkt);
	// 지금 던전 상태(Protocol::DungeonState)와 클리어 뒤 내보내는 시각(FPlatformTime::Seconds, 클리어가 아니면 0). HUD가 만들어질 때 읽는다.
	int32 GetDungeonState() const { return DungeonState; }
	double GetDungeonClearEndSec() const { return DungeonClearEndSec; }

	// 내 캐릭터 HUD 이벤트(위 FJMMyStats 설명). 시전(UMyCastComponent)·상호작용(UMyInteractionComponent)도 여기로 알린다.
	FOnJMMyStatsChanged OnMyStatsChanged;
	FOnJMMyQuickSlotsChanged OnMyQuickSlotsChanged;
	FOnJMMyCooldown OnMyCooldown;
	FOnJMDungeonStateChanged OnDungeonStateChanged;
	FOnJMInteractPromptChanged OnInteractPromptChanged;
	// 내 아이템 재사용 대기의 남은 시간(ms, 없으면 0)과 전체 길이
	int32 GetMyItemCooldownRemainMs(int32 ItemId, int32& OutTotalMs) const;
	void BroadcastCooldown(EJMCooldownEvent Kind, int32 Id, int32 RemainMs, int32 TotalMs) { OnMyCooldown.Broadcast({ Kind, Id, RemainMs, TotalMs }); }

	// 레벨이 바뀌는 Room 이동이 진행 중인가(SC_ROOM_CHANGE를 받은 뒤 새 레벨에서 내 캐릭터가 스폰되기 전까지)
	bool IsRoomTravelActive() const { return TravelCarry.bActive; }
	// CS_ENTER_ROOM을 보낸 시각을 적는다(로딩 시간 로그용). UJMNetworkManager::SendEnterRoom이 부른다
	void NoteEnterRoomSent();
	// 로그인 화면으로 돌아가거나 새로 로그인할 때: 넘기려던 값·사망 시각을 버린다(UJMNetworkManager::SwitchGameMapLevel)
	void ResetRoomTravel();
	// SC_PORTAL_LIST(L5): 방 입장 직후 서버가 알려 주는, 지금 쓸 수 있는 포털의 위치·반경
	void HandlePortalList(const Protocol::SC_PORTAL_LIST_PACKET& Pkt);
	// SC_CHANGE_EQUIP: 장착 목록·스탯 반영, 내 캐릭터면 HUD(HP·무기 타입별 스킬 슬롯) 갱신
	void HandleChangeEquip(int32 ObjectId, Protocol::EquipPart Part, int32 ItemId, const Protocol::StatInfo& Stat);
	// SC_SKILL_AIM(MC4.2d-1): 원격은 그대로 반영, 내 캐릭터는 해제(거부·시간 초과)만 Seq가 맞을 때 반영한다.
	void HandleSkillAim(int32 ObjectId, int32 SkillId, bool bActive, uint32 Seq);
	// SC_USE_ITEM(A3.6): 쓴 캐릭터의 HP 반영. 내 캐릭터면 HUD HP와 그 종류가 든 액티브 칸의 재사용 표시까지.
	void HandleUseItem(int32 ObjectId, int32 ItemId, int32 Hp, int32 CooldownMs);
	// SC_CHANGE_HP(L3): 피격 연출 없이 HP만 반영(몬스터가 홈으로 돌아가 회복). 내 캐릭터면 HUD HP까지.
	void HandleChangeHp(int32 ObjectId, int32 Hp);
	// 성장·MP(A2.3b, D-254). 값만 반영하고 로그를 남긴다(경험치·MP HUD는 다음 항목).
	// SC_GAIN_EXP: 내 캐릭터의 경험치(지금 레벨 안의 누적). SC_CHANGE_MP: 내 캐릭터의 MP.
	void HandleGainExp(int64 Exp, int64 Gained);
	void HandleChangeMp(int32 Mp);
	// SC_LEVEL_UP(AOI, 본인 포함): 그 캐릭터의 레벨·스탯(HP·MP 가득). 내 캐릭터면 HUD HP까지.
	void HandleLevelUp(int32 ObjectId, int32 Level, const Protocol::StatInfo& Stat);

	// From에서 수평 거리 RangeCm 안의 가장 가까운 바닥 드랍(A6.2). 없으면 nullptr. 서버도 수평 거리로 판정한다.
	ADropItemActor* FindNearestDrop(const FVector& From, float RangeCm) const;

	// 마을 NPC(L4). From에서 RangeCm 안(수평 거리 — 서버와 같은 기준)의 가장 가까운 NPC. 없으면 0
	// KindFilter = 찾을 NPC의 일(Protocol::NpcKind — 상점·경매, A4.3·D-234). 0이면 가리지 않는다
	int32 FindNearestNpc(const FVector& From, float RangeCm, float& OutDistSq, int32 KindFilter = 0) const;
	// 그 NPC가 하는 일(Protocol::NpcKind). 없는 NPC면 0
	int32 GetNpcKind(int32 NpcId) const;
	FString GetNpcName(int32 NpcId) const;
	bool GetNpcLocation(int32 NpcId, FVector& OutLocation) const;
	// NPC 종류 ID(NpcTable ID = ObjectInfo.template_id). 없으면 0 (Q1 — QuestTable.NpcId와 맞춘다)
	int32 GetNpcTemplateId(int32 NpcId) const;
	// 시야 안에서 그 종류 ID의 NPC 이름. 없으면 빈 글
	FString FindNpcNameByTemplate(int32 TemplateId) const;

	// 포털(L5). From이 반경 안(수평 거리 — 서버와 같은 기준)에 든 포털 중 가장 가까운 것의 id. 없으면 0
	// OutKind = 그 포털의 종류(Protocol::PortalKind — 일반·던전 입구·던전 출구, 안내 문구용)
	int32 FindNearestPortal(const FVector& From, float& OutDistSq, int32* OutKind = nullptr) const;

	// 서버가 알려 준 포털(SC_PORTAL_LIST, L5). 클라이언트는 위치·반경만 알고 도착지는 서버가 정한다.
	struct FPortalEntry
	{
		int32 Id = 0;
		FVector Location = FVector::ZeroVector;
		float RadiusCm = 0.f;
		int32 Kind = 0;   // Protocol::PortalKind
	};

	// ---- 서버 사본 읽기(CC12, D-340) ----
	// 사본은 패킷 처리 함수(HandleX)만 바꾼다. 밖에서는 아래 함수로 읽기만 한다.
	AJMMyPlayer* GetMyPlayer() const { return MyPlayer; }
	// 시야 안의 캐릭터(플레이어·몬스터, 내 캐릭터 포함). 없으면 nullptr
	AJMCharacterBase* FindObject(int32 ObjectId) const;
	const TMap<int32, TObjectPtr<AJMCharacterBase>>& GetObjects() const { return Objects; }
	const TMap<int32, TObjectPtr<AJMCharacterBase>>& GetNpcs() const { return Npcs; }
	// 시야 안의 바닥 드랍 수(개발 표시 ShowView, ED2)
	int32 GetDropCount() const { return Drops.Num(); }
	const TArray<FPortalEntry>& GetPortals() const { return Portals; }
	// 그 id의 포털. 없으면 nullptr
	const FPortalEntry* FindPortal(int32 PortalId) const;

private:
	UPROPERTY()
	TObjectPtr<AJMMyPlayer> MyPlayer;
	UPROPERTY()
	TMap<int32, TObjectPtr<AJMCharacterBase>> Objects;
	// 바닥 드랍(OBJECT_TYPE_ITEM). Objects는 캐릭터 전용이라 따로 둔다 (A6.2, D-157)
	UPROPERTY()
	TMap<int32, TObjectPtr<ADropItemActor>> Drops;
	// 마을 NPC(OBJECT_TYPE_NPC, L4·D-202). 서버가 준 체형·장비 외형을 플레이어 액터 클래스로 그린다(매니퀸 + 기존 장비, D-170).
	// Objects(전투·거래 대상 탐색에 쓰는 캐릭터 목록)에는 넣지 않는다 — NPC는 공격·거래 대상이 아니다.
	UPROPERTY()
	TMap<int32, TObjectPtr<AJMCharacterBase>> Npcs;
	TArray<FPortalEntry> Portals;

	class UJMFxManager* GetFxManager() const;
	void ClearDungeonState();

	// SC_PLAYER_ATTACK·SC_MONSTER_ATTACK 공통: 시전 방향·몽타주를 반영하고 연출은 UJMFxManager에 알린다. 시전자가 없거나 내 시전을 확정만 했으면 nullptr.
	// OutSkill = 찾은 스킬 행(몬스터 스킬은 없을 수 있음)
	class AJMCharacterBase* PlayAttack(int32 AttackerId, int32 SkillId, int32 TargetId, float AimYaw, float AimX, float AimY, uint32 Seq, const struct FSkillTableRow*& OutSkill);

	// 경고가 끝날 때로 늦춰 둔 몬스터의 시전 동작(시전자 id → 타이머). 시전자가 죽거나 사라지거나 시전을 그만두면 경고 칸과 함께 지운다
	TMap<int32, FTimerHandle> DelayedMonsterAttacks;
	void DropMonsterTelegraph(int32 AttackerId);
	void DropAllMonsterTelegraphs();

	// 오브젝트 id가 나 또는 내 파티원인가(몬스터 HP바 표시, FP1 D-286). 0은 아님
	bool IsAllyId(int32 ObjectId) const;

	// 머리 위 이름표(NPC Q1, 플레이어 UI12 D-379): 주인 루트에서 HeightCm 위에 붙인다
	class UNameplateComponent* AttachNameplate(AActor* Owner, float HeightCm);
	// 다른 플레이어 이름표의 `Lv.N 이름`과 색(파티원은 초록). 스폰·레벨업·파티 변경 때 부른다
	void RefreshPlayerNameplate(AJMCharacterBase* Actor);

	// 방금 생긴 드랍을 떨어뜨릴 높이(FP1 D-287): 최근 죽은 몬스터(몸 가운데) 또는 가까운 플레이어(버리기). 없으면 0 = 바닥에 그대로
	struct FRecentDeath { FVector Location; double Time; };
	TArray<FRecentDeath> RecentMonsterDeaths;
	bool FindDropFallStart(const FVector& DropLoc, float& OutZ);

	// 레벨이 바뀌는 Room 이동에서 새 레벨의 내 캐릭터에 넘길 값(DG3c-2). 이 매니저는 GameInstance 수명이라 레벨 전환에도 남는다.
	// 서버는 Room 이동 때 보정 순번을 +1만 하고 쿨타임도 이어 가는데, SC_ADD_OBJECT에는 그 값이 없어 SC_ROOM_CHANGE에서 받아 둬야 한다.
	struct FRoomTravelCarry
	{
		bool bActive = false;
		FString MapName;                      // 가는 중인 레벨(짧은 이름). 도착 전의 "지금 레벨" 비교에 쓴다
		uint32 CorrectionSeq = 0;             // SC_ROOM_CHANGE.correction_seq
		uint32 AttackSeq = 0;
		uint32 AimSeq = 0;
		TMap<int32, double> SkillCooldownEnd; // 스킬 ID → 끝 시각(FPlatformTime::Seconds)
		float CameraZoomCm = 0.f;             // 맞춰 둔 카메라 거리(0 = 없음)
		double RecvSec = 0.0;                 // SC_ROOM_CHANGE를 받은 시각
		double EnterSentSec = 0.0;            // CS_ENTER_ROOM을 보낸 시각
	};
	FRoomTravelCarry TravelCarry;

	// 내 아이템 재사용 대기(아이템 ID → 끝 시각·전체 길이). 스킬 쿨타임과 달리 HUD에만 있어 레벨 전환 뒤 다시 그리려고 둔다(CL1 리뷰 C2).
	// 로그인 화면으로 돌아갈 때(ResetRoomTravel) 비운다.
	struct FItemCooldown { double EndSec = 0.0; int32 TotalMs = 0; };
	TMap<int32, FItemCooldown> MyItemCooldowns;

	// 내 캐릭터가 부활할 수 있게 되는 시각(FPlatformTime::Seconds, 0 = 죽지 않음). 죽은 채 다른 레벨에 도착하면(파티장 따라가기·내보냄)
	// 서버가 SC_DEAD를 다시 보내지 않으므로, 이 값으로 부활 창의 남은 시간을 다시 맞춘다.
	double MyReviveReadySec = 0.0;

	int32 DungeonState = 0;            // Protocol::DungeonState
	double DungeonClearEndSec = 0.0;
};
