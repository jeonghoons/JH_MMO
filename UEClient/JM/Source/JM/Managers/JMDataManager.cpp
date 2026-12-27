#include "Managers/JMDataManager.h"
#include "JMLog.h"
#include "Data/JMDataSettings.h"
#include "Engine/DataTable.h"
#include "Engine/StreamableManager.h"
#include "Game/JMGameInstance.h"
#include "Managers/JMFxManager.h"

const FUIStyleTableRow* UJMDataManager::FindUIStyle(FName Key) const
{
	if (CachedUIStyleTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->UIStyleTable.IsNull())
		{
			// 위젯마다 불리므로 경고는 한 번만
			if (!bUIStyleTableWarned) UE_LOG(LogJMData, Warning, TEXT("DataManager: UIStyleTable is not set (Project Settings > Game > JM Data)"));
			bUIStyleTableWarned = true;
			return nullptr;
		}
		CachedUIStyleTable = Settings->UIStyleTable.LoadSynchronous();
	}
	if (CachedUIStyleTable == nullptr) return nullptr;
	return CachedUIStyleTable->FindRow<FUIStyleTableRow>(Key, TEXT("FindUIStyle"), false);
}

const FMovementTableRow* UJMDataManager::FindMovementRow(int32 Id) const
{
	if (CachedMovementTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->MovementTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: MovementTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedMovementTable = Settings->MovementTable.LoadSynchronous();
	}

	if (CachedMovementTable == nullptr) return nullptr;

	return CachedMovementTable->FindRow<FMovementTableRow>(FName(*FString::FromInt(Id)), TEXT("FindMovementRow"), false);
}

const FAccountTableRow* UJMDataManager::GetAccountRules() const
{
	if (CachedAccountTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->AccountTable.IsNull())
		{
			if (!bAccountTableWarned) UE_LOG(LogJMData, Warning, TEXT("DataManager: AccountTable is not set (Project Settings > Game > JM Data)"));
			bAccountTableWarned = true;
			return nullptr;
		}
		CachedAccountTable = Settings->AccountTable.LoadSynchronous();
	}
	if (CachedAccountTable == nullptr) return nullptr;
	return CachedAccountTable->FindRow<FAccountTableRow>(FName(TEXT("1001")), TEXT("GetAccountRules"), false);
}

UDataTable* UJMDataManager::GetSkillTable() const
{
	if (CachedSkillTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->SkillTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: SkillTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedSkillTable = Settings->SkillTable.LoadSynchronous();
	}
	return CachedSkillTable;
}

const FSkillTableRow* UJMDataManager::FindSkillById(int32 SkillId) const
{
	UDataTable* Table = GetSkillTable();
	if (Table == nullptr) return nullptr;

	return Table->FindRow<FSkillTableRow>(FName(*FString::FromInt(SkillId)), TEXT("FindSkillById"), false);
}

int32 UJMDataManager::FindSkillIdBySlot(EWeaponType WeaponType, int32 Slot) const
{
	const FSkillTableRow* Found = FindSkillBySlot(WeaponType, Slot);
	if (Found == nullptr) return 0;
	for (const TPair<FName, uint8*>& Pair : CachedSkillTable->GetRowMap())
	{
		if (reinterpret_cast<const FSkillTableRow*>(Pair.Value) == Found)
			return FCString::Atoi(*Pair.Key.ToString());
	}
	return 0;
}

const FSkillTableRow* UJMDataManager::FindSkillBySlot(EWeaponType WeaponType, int32 Slot) const
{
	if (GetSkillTable() == nullptr) return nullptr;
	// 몬스터 스킬은 슬롯이 겹칠 수 있어 슬롯으로 찾지 않는다(서버와 같은 규칙).
	if (WeaponType == EWeaponType::Monster || WeaponType == EWeaponType::None) return nullptr;

	for (const TPair<FName, uint8*>& Pair : CachedSkillTable->GetRowMap())
	{
		const FSkillTableRow* Row = reinterpret_cast<const FSkillTableRow*>(Pair.Value);
		if (Row && Row->WeaponType == WeaponType && Row->Slot == Slot)
			return Row;
	}
	return nullptr;
}

UDataTable* UJMDataManager::GetItemTable() const
{
	if (CachedItemTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->ItemTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: ItemTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedItemTable = Settings->ItemTable.LoadSynchronous();
	}
	return CachedItemTable;
}

const FItemTableRow* UJMDataManager::FindItemById(int32 ItemId) const
{
	UDataTable* Table = GetItemTable();
	if (Table == nullptr) return nullptr;

	return Table->FindRow<FItemTableRow>(FName(*FString::FromInt(ItemId)), TEXT("FindItemById"), false);
}

const FBodyTableRow* UJMDataManager::FindBody(int32 PlayerType) const
{
	if (CachedBodyTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->BodyTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: BodyTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedBodyTable = Settings->BodyTable.LoadSynchronous();
	}
	if (CachedBodyTable == nullptr) return nullptr;

	return CachedBodyTable->FindRow<FBodyTableRow>(FName(*FString::FromInt(PlayerType)), TEXT("FindBody"), false);
}

const FWeaponTypeTableRow* UJMDataManager::FindWeaponType(EWeaponType WeaponType) const
{
	if (WeaponType == EWeaponType::None || WeaponType == EWeaponType::Monster) return nullptr;

	if (CachedWeaponTypeTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->WeaponTypeTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: WeaponTypeTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedWeaponTypeTable = Settings->WeaponTypeTable.LoadSynchronous();
	}
	if (CachedWeaponTypeTable == nullptr) return nullptr;

	const int32 Id = static_cast<int32>(WeaponType);
	const FWeaponTypeTableRow* Row = CachedWeaponTypeTable->FindRow<FWeaponTypeTableRow>(FName(*FString::FromInt(Id)), TEXT("FindWeaponType"), false);
	if (Row == nullptr)
	{
		UE_LOG(LogJMData, Warning, TEXT("DataManager: WeaponTypeTable has no row %d"), Id);
		return nullptr;
	}
	if (Row->WeaponType != WeaponType)
	{
		// RowName(숫자)과 WeaponType 열이 어긋난 CSV — 조용히 다른 무기 레이어를 쓰지 않도록 막는다.
		UE_LOG(LogJMData, Warning, TEXT("DataManager: WeaponTypeTable row %d has WeaponType %d (expected %d)"), Id, static_cast<int32>(Row->WeaponType), Id);
		return nullptr;
	}
	return Row;
}

UDataTable* UJMDataManager::GetMonsterTable() const
{
	if (CachedMonsterTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->MonsterTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: MonsterTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedMonsterTable = Settings->MonsterTable.LoadSynchronous();
	}
	return CachedMonsterTable;
}

const FMonsterTableRow* UJMDataManager::FindMonster(int32 TemplateId) const
{
	UDataTable* Table = GetMonsterTable();
	if (Table == nullptr) return nullptr;
	return Table->FindRow<FMonsterTableRow>(FName(*FString::FromInt(TemplateId)), TEXT("FindMonster"), false);
}

UDataTable* UJMDataManager::GetNpcTable() const
{
	if (CachedNpcTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->NpcTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: NpcTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedNpcTable = Settings->NpcTable.LoadSynchronous();
	}
	return CachedNpcTable;
}

const FNpcTableRow* UJMDataManager::FindNpc(int32 TemplateId) const
{
	UDataTable* Table = GetNpcTable();
	if (Table == nullptr) return nullptr;
	return Table->FindRow<FNpcTableRow>(FName(*FString::FromInt(TemplateId)), TEXT("FindNpc"), false);
}

UDataTable* UJMDataManager::GetQuestTable() const
{
	if (CachedQuestTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->QuestTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: QuestTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedQuestTable = Settings->QuestTable.LoadSynchronous();
	}
	return CachedQuestTable;
}

const FQuestTableRow* UJMDataManager::FindQuest(int32 QuestId) const
{
	UDataTable* Table = GetQuestTable();
	if (Table == nullptr) return nullptr;
	return Table->FindRow<FQuestTableRow>(FName(*FString::FromInt(QuestId)), TEXT("FindQuest"), false);
}

UDataTable* UJMDataManager::GetMonsterPhaseTable() const
{
	if (CachedMonsterPhaseTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->MonsterPhaseTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: MonsterPhaseTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedMonsterPhaseTable = Settings->MonsterPhaseTable.LoadSynchronous();
	}
	return CachedMonsterPhaseTable;
}

const FMonsterPhaseTableRow* UJMDataManager::FindMonsterPhase(int32 PhaseRowId) const
{
	UDataTable* Table = GetMonsterPhaseTable();
	if (Table == nullptr) return nullptr;
	return Table->FindRow<FMonsterPhaseTableRow>(FName(*FString::FromInt(PhaseRowId)), TEXT("FindMonsterPhase"), false);
}

UDataTable* UJMDataManager::GetMonsterSkillTable() const
{
	if (CachedMonsterSkillTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->MonsterSkillTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: MonsterSkillTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedMonsterSkillTable = Settings->MonsterSkillTable.LoadSynchronous();
	}
	return CachedMonsterSkillTable;
}

// 행 번호(RowName 숫자)순으로 MonsterId가 같은 행을 모은다 — 단계 표·패턴 표 공용
template <typename RowType>
static TArray<TPair<int32, const RowType*>> CollectMonsterRows(UDataTable* Table, int32 MonsterId)
{
	TArray<TPair<int32, const RowType*>> Rows;
	if (Table == nullptr) return Rows;
	for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
	{
		const RowType* Row = reinterpret_cast<const RowType*>(Pair.Value);
		if (Row && Row->MonsterId == MonsterId)
			Rows.Emplace(FCString::Atoi(*Pair.Key.ToString()), Row);
	}
	Rows.Sort([](const TPair<int32, const RowType*>& A, const TPair<int32, const RowType*>& B) { return A.Key < B.Key; });
	return Rows;
}

TArray<TPair<int32, const FMonsterPhaseTableRow*>> UJMDataManager::GetMonsterPhaseRows(int32 MonsterId) const
{
	return CollectMonsterRows<FMonsterPhaseTableRow>(GetMonsterPhaseTable(), MonsterId);
}

TArray<TPair<int32, const FMonsterSkillTableRow*>> UJMDataManager::GetMonsterSkillRows(int32 MonsterId) const
{
	return CollectMonsterRows<FMonsterSkillTableRow>(GetMonsterSkillTable(), MonsterId);
}

const FWorldTableRow* UJMDataManager::FindWorldByMap(const FString& MapName) const
{
	if (CachedWorldTable == nullptr)
	{
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		if (Settings == nullptr || Settings->WorldTable.IsNull())
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: WorldTable is not set (Project Settings > Game > JM Data)"));
			return nullptr;
		}
		CachedWorldTable = Settings->WorldTable.LoadSynchronous();
		if (CachedWorldTable == nullptr) return nullptr;
	}
	// 행이 몇 개뿐이라 MapName 열을 차례로 본다(서버처럼 대소문자 구분)
	for (const TPair<FName, uint8*>& Pair : CachedWorldTable->GetRowMap())
	{
		const FWorldTableRow* Row = reinterpret_cast<const FWorldTableRow*>(Pair.Value);
		if (Row && Row->MapName.Equals(MapName, ESearchCase::CaseSensitive))
		{
			return Row;
		}
	}
	return nullptr;
}

TArray<int32> UJMDataManager::GetQuestIdsByNpc(int32 NpcTemplateId) const
{
	TArray<int32> Ids;
	UDataTable* Table = GetQuestTable();
	if (Table == nullptr || NpcTemplateId == 0) return Ids;
	Table->ForeachRow<FQuestTableRow>(TEXT("GetQuestIdsByNpc"), [&Ids, NpcTemplateId](const FName& Key, const FQuestTableRow& Row)
	{
		if (Row.NpcId == NpcTemplateId) Ids.Add(FCString::Atoi(*Key.ToString()));
	});
	SortQuestIds(Ids);
	return Ids;
}

void UJMDataManager::SortQuestIds(TArray<int32>& Ids) const
{
	Ids.Sort([this](int32 A, int32 B)
	{
		const FQuestTableRow* RowA = FindQuest(A);
		const FQuestTableRow* RowB = FindQuest(B);
		const int32 LevelA = RowA ? RowA->RecommendLevel : MAX_int32;
		const int32 LevelB = RowB ? RowB->RecommendLevel : MAX_int32;
		return LevelA != LevelB ? LevelA < LevelB : A < B;
	});
}

int64 UJMDataManager::GetExpToNext(int32 Level) const
{
	if (!bExpTableBuilt)
	{
		bExpTableBuilt = true;
		const UJMDataSettings* Settings = GetDefault<UJMDataSettings>();
		UDataTable* Table = (Settings && !Settings->PlayerStatTable.IsNull()) ? Settings->PlayerStatTable.LoadSynchronous() : nullptr;
		if (Table == nullptr)
		{
			UE_LOG(LogJMData, Warning, TEXT("DataManager: PlayerStatTable is not set (Project Settings > Game > JM Data)"));
		}
		else
		{
			Table->ForeachRow<FPlayerStatTableRow>(TEXT("GetExpToNext"), [this](const FName&, const FPlayerStatTableRow& Row)
			{
				ExpToNextByLevel.Add(Row.Level, Row.ExpToNext);
			});
		}
	}
	const int64* Found = ExpToNextByLevel.Find(Level);
	return Found ? *Found : 0;
}

void UJMDataManager::PreloadGameAssets(FSimpleDelegate OnDone)
{
	TArray<FSoftObjectPath> AssetsToLoad;
	auto AddPath = [&AssetsToLoad](const FSoftObjectPath& Path)
	{
		if (!Path.IsNull()) AssetsToLoad.AddUnique(Path);
	};

	UJMGameInstance* GameInst = Cast<UJMGameInstance>(GetGameInstance());

	// 플레이어 외형(MC4.1): 체형 2개 + 장비 전체. 스폰 직후 맨몸·투명으로 보이는 것을 막는다(지금 14개 × 남녀라 전부 미리 로드).
	for (int32 PlayerType : { 1, 2 })
	{
		if (const FBodyTableRow* Body = FindBody(PlayerType))
		{
			AddPath(Body->Leader.ToSoftObjectPath());
			AddPath(Body->Eyes.ToSoftObjectPath());
			AddPath(Body->Teeth.ToSoftObjectPath());
			AddPath(Body->Hair.ToSoftObjectPath());
			AddPath(Body->BodyMaterial.ToSoftObjectPath());
			AddPath(Body->AnimClass.ToSoftObjectPath());
			AddPath(Body->HitMontage.ToSoftObjectPath());
			AddPath(Body->DeathMontage.ToSoftObjectPath());
		}
	}
	// 무기 타입별 레이어 AnimBP(MC4.2): 무기 교체 순간 레이어를 바로 연결할 수 있게 미리 로드
	for (EWeaponType WeaponType : { EWeaponType::Unarmed, EWeaponType::Sword, EWeaponType::Bow, EWeaponType::TwoHandSword })
	{
		if (const FWeaponTypeTableRow* Row = FindWeaponType(WeaponType))
			AddPath(Row->AnimLayer.ToSoftObjectPath());
	}
	if (UDataTable* ItemTable = GetItemTable())
	{
		for (const TPair<FName, uint8*>& Pair : ItemTable->GetRowMap())
		{
			const FItemTableRow* Row = reinterpret_cast<const FItemTableRow*>(Pair.Value);
			if (Row == nullptr) continue;
			AddPath(Row->MeshM.ToSoftObjectPath());
			AddPath(Row->MeshF.ToSoftObjectPath());
			AddPath(Row->HelmetHairM.ToSoftObjectPath());
			AddPath(Row->HelmetHairF.ToSoftObjectPath());
			AddPath(Row->StaticMesh.ToSoftObjectPath());
			AddPath(Row->Icon.ToSoftObjectPath());   // 바닥 드랍의 아이콘 판(FP1 D-287)
		}
	}

	// 몬스터 종류별 메시(MN1): 처음 보는 종류가 시야에 들어올 때의 동기 로딩을 막는다.
	if (UDataTable* MonsterTable = GetMonsterTable())
	{
		for (const TPair<FName, uint8*>& Pair : MonsterTable->GetRowMap())
		{
			const FMonsterTableRow* Row = reinterpret_cast<const FMonsterTableRow*>(Pair.Value);
			if (Row == nullptr) continue;
			AddPath(Row->Mesh.ToSoftObjectPath());
			AddPath(Row->AnimClass.ToSoftObjectPath());
			AddPath(Row->Locomotion.ToSoftObjectPath());
			AddPath(Row->HitMontage.ToSoftObjectPath());
			AddPath(Row->DeathMontage.ToSoftObjectPath());
			AddPath(Row->WeaponMesh.ToSoftObjectPath());
		}
	}

	// 마을 NPC 통짜 외형(GP5): 마을에 들어설 때의 동기 로딩을 막는다.
	if (UDataTable* NpcTable = GetNpcTable())
	{
		// ForeachRow는 행 구조가 다른 표가 연결되면 순회하지 않는다
		NpcTable->ForeachRow<FNpcTableRow>(TEXT("PreloadNpc"), [&AddPath](const FName&, const FNpcTableRow& Row)
		{
			AddPath(Row.Mesh.ToSoftObjectPath());
			AddPath(Row.IdleAnim.ToSoftObjectPath());
		});
	}

	if (UDataTable* SkillTable = GetSkillTable())
	{
		for (const TPair<FName, uint8*>& Pair : SkillTable->GetRowMap())
		{
			const FSkillTableRow* Row = reinterpret_cast<const FSkillTableRow*>(Pair.Value);
			if (Row == nullptr) continue;
			AddPath(Row->Montage.ToSoftObjectPath());
			AddPath(Row->Fx.ToSoftObjectPath());
			AddPath(Row->HitFx.ToSoftObjectPath());
			AddPath(Row->Icon.ToSoftObjectPath());
			AddPath(Row->ProjMesh.ToSoftObjectPath());
		}
	}
	for (uint8 Kind = 0; Kind < static_cast<uint8>(EJMLifeFx::Count); ++Kind)
		AddPath(UJMFxManager::GetLifeFxPath(static_cast<EJMLifeFx>(Kind)));

	if (GameInst == nullptr || AssetsToLoad.Num() == 0)
	{
		OnDone.ExecuteIfBound();
		return;
	}

	// 이미 로드된 에셋이면 RequestAsyncLoad가 완료 콜백을 곧바로 부른다.
	PreloadHandle = GameInst->AssetLoader.RequestAsyncLoad(AssetsToLoad, OnDone);
	if (!PreloadHandle.IsValid())
	{
		OnDone.ExecuteIfBound();
	}
}
