#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/MovementTableRow.h"
#include "Data/SkillTableRow.h"
#include "Data/ItemTableRow.h"
#include "Data/BodyTableRow.h"
#include "Data/WeaponTypeTableRow.h"
#include "Data/MonsterTableRow.h"
#include "Data/NpcTableRow.h"
#include "Data/PlayerStatTableRow.h"
#include "Data/QuestTableRow.h"
#include "Data/MonsterPhaseTableRow.h"
#include "Data/MonsterSkillTableRow.h"
#include "Data/UIStyleTableRow.h"
#include "Data/WorldTableRow.h"
#include "Data/AccountTableRow.h"
#include "JMDataManager.generated.h"

// DataTable 조회 창구. 애셋 경로는 UJMDataSettings(DefaultGame.ini)에서만 읽는다. (Docs/Design/DataTables.md "공통 규약")
UCLASS()
class JM_API UJMDataManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// 행이 없거나 테이블이 지정되지 않았으면 nullptr
	const FMovementTableRow* FindMovementRow(int32 Id) const;

	// 무기 타입의 슬롯(0 = 기본 공격, 1~5 = 숫자키)에 해당하는 스킬 행. 없으면 nullptr (몬스터 스킬은 ID로 찾는다)
	const FSkillTableRow* FindSkillBySlot(EWeaponType WeaponType, int32 Slot) const;
	// 위와 같은 행의 스킬 ID(RowName). 없으면 0
	int32 FindSkillIdBySlot(EWeaponType WeaponType, int32 Slot) const;

	// 아이템 ID(ItemTable의 RowName)로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr
	const FItemTableRow* FindItemById(int32 ItemId) const;

	// 체형(PlayerType 숫자, BodyTable의 RowName)으로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr
	const FBodyTableRow* FindBody(int32 PlayerType) const;

	// 무기 타입(WeaponTypeTable의 RowName = enum 값)으로 찾는다. 행의 WeaponType 열이 RowName과 어긋나면 경고하고 nullptr.
	// None·Monster는 플레이어 무기가 아니므로 nullptr.
	const FWeaponTypeTableRow* FindWeaponType(EWeaponType WeaponType) const;

	// 몬스터 종류 ID(MonsterTable의 RowName = ObjectInfo.template_id)로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr (MN1)
	const FMonsterTableRow* FindMonster(int32 TemplateId) const;

	// 마을 NPC 종류 ID(NpcTable의 RowName = ObjectInfo.template_id)로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr (GP5, D-351)
	const FNpcTableRow* FindNpc(int32 TemplateId) const;

	// 스킬 ID(SkillTable의 RowName, SC_PLAYER_ATTACK.skill_id)로 찾는다. 없으면 nullptr
	const FSkillTableRow* FindSkillById(int32 SkillId) const;

	// 그 레벨에서 다음 레벨까지 필요한 경험치(PlayerStatTable.ExpToNext — Level 열로 찾음). 최대 레벨·행 없음·테이블 미지정은 0 (A2.3b)
	int64 GetExpToNext(int32 Level) const;

	// 퀘스트 ID(QuestTable의 RowName)로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr (Q1)
	const FQuestTableRow* FindQuest(int32 QuestId) const;
	// 그 NPC(NpcTable ID)가 주는 퀘스트 ID들(권장 레벨순 — SortQuestIds). 없으면 빈 배열
	TArray<int32> GetQuestIdsByNpc(int32 NpcTemplateId) const;
	// 퀘스트 ID들을 권장 레벨순으로, 같으면 ID 순으로 정렬한다. 표에 없는 ID는 맨 뒤(ID 순).
	// 진행은 DB에 ID로 저장되므로 ID는 그대로 두고 보여 주는 순서만 정한다(D-348).
	void SortQuestIds(TArray<int32>& Ids) const;

	// 보스 단계 행(MonsterPhaseTable의 RowName = SC_BOSS_PHASE.phase_row_id)으로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr (보스 전투, D-338)
	const FMonsterPhaseTableRow* FindMonsterPhase(int32 PhaseRowId) const;
	// 몬스터 종류의 단계 행들(행 번호 → 행, 행 번호순). 서버 없는 보스 패턴 미리보기(ED4)만 쓴다
	TArray<TPair<int32, const FMonsterPhaseTableRow*>> GetMonsterPhaseRows(int32 MonsterId) const;
	// 몬스터 종류의 패턴 행들(MonsterSkillTable — 행 번호 → 행, 행 번호순). 서버 없는 보스 패턴 미리보기(ED4)만 쓴다
	TArray<TPair<int32, const FMonsterSkillTableRow*>> GetMonsterSkillRows(int32 MonsterId) const;

	// 레벨 이름(WorldTable.MapName, 클라이언트 레벨 짧은 이름)으로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr — 개발 표시(ED2 ShowView)만 쓴다
	const FWorldTableRow* FindWorldByMap(const FString& MapName) const;

	// 공용 UI 스타일 키(UIStyleTable의 RowName — Body·Title …)로 찾는다. 없거나 테이블이 지정되지 않았으면 nullptr (D-270)
	const FUIStyleTableRow* FindUIStyle(FName Key) const;

	// 계정 입력 규칙(AccountTable의 한 행, RowName 1001). 테이블이 지정되지 않았거나 행이 없으면 nullptr — 그때는 클라이언트 검사를 건너뛰고 서버가 거른다 (SV1, D-372)
	const FAccountTableRow* GetAccountRules() const;

	// 방 입장 전에 플레이어 외형(BodyTable·ItemTable 전체)과 스킬 몽타주·이펙트·아이콘(SkillTable 전체)을 미리 로드한다.
	// 스폰 직후 메시가 없는 상태(투명 캐릭터)와 스킬 첫 사용 시 동기 로딩을 막는다. 로드한 에셋은 이 핸들이 붙잡아 둔다.
	// 이미 로드돼 있으면 OnDone을 바로 부른다.
	void PreloadGameAssets(FSimpleDelegate OnDone);

private:
	UDataTable* GetSkillTable() const;
	UDataTable* GetItemTable() const;
	UDataTable* GetMonsterTable() const;
	UDataTable* GetNpcTable() const;
	UDataTable* GetQuestTable() const;
	UDataTable* GetMonsterPhaseTable() const;
	UDataTable* GetMonsterSkillTable() const;

	TSharedPtr<struct FStreamableHandle> PreloadHandle;

private:
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedMovementTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedSkillTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedItemTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedBodyTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedWeaponTypeTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedMonsterTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedNpcTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedQuestTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedMonsterPhaseTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedMonsterSkillTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedUIStyleTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedWorldTable;
	UPROPERTY(Transient) mutable TObjectPtr<UDataTable> CachedAccountTable;
	mutable bool bAccountTableWarned = false;
	mutable bool bUIStyleTableWarned = false;
	// Level → ExpToNext (처음 조회 때 PlayerStatTable 전체에서 만든다)
	mutable TMap<int32, int64> ExpToNextByLevel;
	mutable bool bExpTableBuilt = false;
};