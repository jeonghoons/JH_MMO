#include "LevelMarkerPreview.h"
#include "LevelMarker.h"
#include "JMEditorTools.h"
#include "../JM/Data/JMDataSettings.h"
#include "../JM/Data/MonsterTableRow.h"
#include "../JM/Data/NpcTableRow.h"
#include "../JM/Data/UIStyleTableRow.h"
#include "../JM/UI/UIStyle.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/Canvas.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PrimitiveDrawingUtils.h"
#include "PrimitiveSceneProxy.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"

namespace
{
	const FName PreviewTag(TEXT("JM_MarkerPreview"));

	// 외형 미리보기 상한(마커 하나) — 서버 SpawnTable.CountPerSpawn 상한과 같다
	constexpr int32 MaxPreviewMeshes = 20;

	TAutoConsoleVariable<int32> CVarMarkerPreview(
		TEXT("jm.MarkerPreview"), 2,
		TEXT("레벨 마커 미리보기(ED1): 0 끔, 1 반경 원·방향선·이름표, 2 몬스터·NPC 외형까지"),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { LevelMarkerPreview::RefreshAll(); }),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarMarkerAiRadius(
		TEXT("jm.MarkerPreview.AiRadius"), 1,
		TEXT("스폰 마커에 몬스터 AI 반경(ED2, MonsterTable): 0 끔, 1 배회·어그로·추격 제한·무리 호출·거리 유지 원"),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { LevelMarkerPreview::RefreshAll(); }),
		ECVF_Default);

	TAutoConsoleVariable<float> CVarLabelDistM(
		TEXT("jm.MarkerPreview.LabelDistM"), 200.f,
		TEXT("마커 이름표를 그리는 최대 거리(m)"),
		ECVF_Default);

	FAutoConsoleCommand CmdRefresh(
		TEXT("jm.MarkerPreview.Refresh"),
		TEXT("SpawnTable.csv·MonsterTable·NpcTable을 다시 읽어 모든 마커 미리보기를 다시 만든다"),
		FConsoleCommandDelegate::CreateStatic(&LevelMarkerPreview::RefreshAll));

	// 마지막으로 그린 프레임의 이름표 집계(jm.MarkerPreview.Stats) — 이름표가 안 보일 때 어느 단계에서 빠지는지 본다
	struct FLabelStats { int32 Calls = 0, Markers = 0, WithLines = 0, InRange = 0, OnScreen = 0, Lines = 0; FString Font; FVector2D Clip; };
	FLabelStats GLabelStats;

	FAutoConsoleCommand CmdStats(
		TEXT("jm.MarkerPreview.Stats"),
		TEXT("마지막 프레임 이름표 집계를 로그로 찍는다"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			UE_LOG(LogJMEditor, Display, TEXT("[MarkerPreview] calls=%d markers=%d withLines=%d inRange=%d onScreen=%d lines=%d font=%s clip=%.0fx%.0f"),
				GLabelStats.Calls, GLabelStats.Markers, GLabelStats.WithLines, GLabelStats.InRange, GLabelStats.OnScreen, GLabelStats.Lines,
				*GLabelStats.Font, GLabelStats.Clip.X, GLabelStats.Clip.Y);
		}));

	const FColor WarningColor(255, 60, 60);

	// 몬스터 AI 반경(ED2) — 종류별 고정 색. PIE ShowMonsterAi(UJMDebugDrawSubsystem)와 같은 색이다
	struct FAiRadiusKind
	{
		const TCHAR* Label;
		int32 FMonsterTableRow::* Field;
		FColor Color;
	};
	const FAiRadiusKind AiRadiusKinds[] = {
		{ TEXT("배회"),      &FMonsterTableRow::WanderRadiusCm, FColor(90, 220, 120) },
		{ TEXT("어그로"),    &FMonsterTableRow::AggroRangeCm,   FColor(240, 70, 60) },
		{ TEXT("추격 제한"), &FMonsterTableRow::LeashRangeCm,   FColor(255, 210, 80) },
		{ TEXT("무리 호출"), &FMonsterTableRow::CallRadiusCm,   FColor(255, 140, 40) },
		{ TEXT("거리 유지"), &FMonsterTableRow::KeepRangeCm,    FColor(80, 220, 220) },
	};

	FColor TypeColor(EMarkerType Type)
	{
		switch (Type)
		{
		case EMarkerType::PlayerStart:   return FColor(90, 220, 120);
		case EMarkerType::MonsterSpawn:  return FColor(255, 190, 150);   // 경고 이름표의 빨강과 헷갈리지 않는 옅은 살구색
		case EMarkerType::Npc:           return FColor(255, 210, 80);
		case EMarkerType::PortalTrigger: return FColor(170, 120, 255);
		case EMarkerType::SafeZone:      return FColor(80, 200, 255);
		}
		return FColor::White;
	}

	// 마커가 놓인 레벨 이름(= SpawnTable.MapName, 포털 TargetMap과 같은 표기)
	FString MarkerMapName(const ALevelMarker* Marker)
	{
		const UObject* Outer = Marker->GetLevel() ? static_cast<const UObject*>(Marker->GetLevel()) : static_cast<const UObject*>(Marker->GetWorld());
		return Outer ? FPackageName::GetShortName(Outer->GetOutermost()->GetName()) : FString();
	}

	// ---------- SpawnTable.csv (서버 전용 표라 DT가 없어 파일을 직접 읽는다. 파일 시각이 바뀌면 다시 읽음) ----------
	struct FSpawnRow
	{
		FString Map;
		FString Zone;
		int32 Id = 0;           // Name(행 ID)
		int32 TemplateId = 0;
		int32 Count = 0;
		int32 RespawnSec = 0;   // 0 = MonsterTable 값, -1 = 다시 나오지 않음
		bool bBad = false;      // 정수가 아닌 칸·같은 (맵, 구역, 종류) 중복 — 서버는 이 표를 읽지 못해 시작을 멈춘다
	};

	struct FSpawnCache
	{
		bool bLoaded = false;
		bool bTableBad = false;   // 칸이 모자란 행 — 서버는 표 전체를 읽지 못하므로 모든 구역 스폰 마커에 경고
		FDateTime Stamp;
		TArray<FSpawnRow> Rows;
	};
	FSpawnCache GSpawnCache;

	// CSV 칸 하나: 앞뒤 공백과 감싼 따옴표를 뗀다(서버 CsvReader처럼 "forest_n"도 forest_n)
	FString CsvField(const FString& Raw)
	{
		FString V = Raw.TrimStartAndEnd();
		if (V.Len() >= 2 && V.StartsWith(TEXT("\"")) && V.EndsWith(TEXT("\"")))
		{
			V = V.Mid(1, V.Len() - 2).Replace(TEXT("\"\""), TEXT("\""));
		}
		return V;
	}

	// CSV 한 줄을 칸으로 나눈다 — 따옴표로 감싼 칸 안의 쉼표는 나누지 않는다(서버 CSV 규약, Docs/Design/DataTables.md "형식")
	TArray<FString> SplitCsvLine(const FString& Line)
	{
		TArray<FString> Out;
		FString Cur;
		bool bQuoted = false;
		for (int32 i = 0; i < Line.Len(); ++i)
		{
			const TCHAR C = Line[i];
			if (C == TEXT('"'))
			{
				bQuoted = !bQuoted;
			}
			if (C == TEXT(',') && !bQuoted)
			{
				Out.Add(Cur);
				Cur.Reset();
			}
			else
			{
				Cur.AppendChar(C);
			}
		}
		Out.Add(Cur);
		return Out;
	}

	bool ParseCsvInt(const FString& Raw, int32& Out)
	{
		const FString V = CsvField(Raw);
		if (V.IsEmpty() || !(FChar::IsDigit(V[0]) || ((V[0] == TEXT('-') || V[0] == TEXT('+')) && V.Len() > 1)))
		{
			return false;
		}
		for (int32 i = 1; i < V.Len(); ++i)
		{
			if (!FChar::IsDigit(V[i]))
			{
				return false;
			}
		}
		const int64 Value = FCString::Atoi64(*V);
		if (Value < MIN_int32 || Value > MAX_int32)
		{
			return false;
		}
		Out = static_cast<int32>(Value);
		return true;
	}

	const TArray<FSpawnRow>& GetSpawnRows()
	{
		// UEClient/JM/ → 저장소 루트/Common/DataTable
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../../Common/DataTable/SpawnTable.csv")));
		const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Path);
		if (GSpawnCache.bLoaded && GSpawnCache.Stamp == Stamp)
		{
			return GSpawnCache.Rows;
		}
		GSpawnCache = FSpawnCache();
		GSpawnCache.bLoaded = true;
		GSpawnCache.Stamp = Stamp;

		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.Num() == 0)
		{
			UE_LOG(LogJMEditor, Warning, TEXT("[MarkerPreview] SpawnTable.csv를 읽지 못함: %s"), *Path);
			return GSpawnCache.Rows;
		}
		TArray<FString> Header = SplitCsvLine(Lines[0]);
		for (FString& H : Header)
		{
			H = CsvField(H);
		}
		const int32 ColName = Header.IndexOfByKey(FString(TEXT("Name")));
		const int32 ColMap = Header.IndexOfByKey(FString(TEXT("MapName")));
		const int32 ColZone = Header.IndexOfByKey(FString(TEXT("Zone")));
		const int32 ColTemplate = Header.IndexOfByKey(FString(TEXT("MonsterTemplateId")));
		const int32 ColCount = Header.IndexOfByKey(FString(TEXT("CountPerSpawn")));
		const int32 ColRespawn = Header.IndexOfByKey(FString(TEXT("RespawnSec")));
		if (ColName < 0 || ColMap < 0 || ColZone < 0 || ColTemplate < 0 || ColCount < 0 || ColRespawn < 0)
		{
			UE_LOG(LogJMEditor, Warning, TEXT("[MarkerPreview] SpawnTable.csv 열 이름이 예상과 다름: %s"), *Lines[0]);
			return GSpawnCache.Rows;
		}
		for (int32 i = 1; i < Lines.Num(); ++i)
		{
			if (Lines[i].TrimStartAndEnd().IsEmpty())
			{
				continue;
			}
			const TArray<FString> Fields = SplitCsvLine(Lines[i]);
			if (Fields.Num() < Header.Num())
			{
				GSpawnCache.bTableBad = true;
				continue;
			}
			FSpawnRow Row;
			// 서버처럼: 칸 수가 헤더와 다르거나 행 ID(Name)가 정수가 아니거나 겹치면 표 오류
			Row.bBad = Fields.Num() != Header.Num() || !ParseCsvInt(Fields[ColName], Row.Id) || Row.Id < 1001;   // 서버 행 ID는 1001 이상
			Row.Map = CsvField(Fields[ColMap]);
			Row.Zone = CsvField(Fields[ColZone]);
			Row.bBad |= !ParseCsvInt(Fields[ColTemplate], Row.TemplateId) | !ParseCsvInt(Fields[ColCount], Row.Count) | !ParseCsvInt(Fields[ColRespawn], Row.RespawnSec);
			for (FSpawnRow& Prev : GSpawnCache.Rows)
			{
				const bool bSameKey = Prev.Map.Equals(Row.Map, ESearchCase::CaseSensitive) && Prev.Zone.Equals(Row.Zone, ESearchCase::CaseSensitive) && Prev.TemplateId == Row.TemplateId;
				if (bSameKey || Prev.Id == Row.Id)
				{
					Prev.bBad = Row.bBad = true;
				}
			}
			GSpawnCache.Rows.Add(Row);
		}
		return GSpawnCache.Rows;
	}

	// ---------- DataTable 조회 ----------
	// 행 구조체가 JM 모듈 밖으로 내보내지지 않아(JM_API 없음) FindRow<T>를 쓸 수 없다 — 행 구조체 이름을 확인하고 형변환한다.
	// 짧은 이름이 같은 다른 모듈의 구조체를 막으려고 전체 경로(/Script/JM.<이름>)로 비교한다.
	template <typename TRow>
	const TRow* FindRowAs(const TSoftObjectPtr<UDataTable>& Table, const TCHAR* RowStructName, FName RowName)
	{
		const UDataTable* DT = Table.LoadSynchronous();
		if (!DT || !DT->GetRowStruct() || DT->GetRowStruct()->GetPathName() != FString::Printf(TEXT("/Script/JM.%s"), RowStructName))
		{
			return nullptr;
		}
		return reinterpret_cast<const TRow*>(DT->FindRowUnchecked(RowName));
	}

	const FMonsterTableRow* FindMonster(int32 TemplateId)
	{
		return FindRowAs<FMonsterTableRow>(GetDefault<UJMDataSettings>()->MonsterTable, TEXT("MonsterTableRow"), FName(*FString::FromInt(TemplateId)));
	}

	const FNpcTableRow* FindNpc(int32 TemplateId)
	{
		return FindRowAs<FNpcTableRow>(GetDefault<UJMDataSettings>()->NpcTable, TEXT("NpcTableRow"), FName(*FString::FromInt(TemplateId)));
	}

	// 이름표 글꼴 = UI 본문 글꼴(UIStyleTable Body, 한글 포함). 없으면 엔진 글꼴(한글 없음).
	UFont* GetLabelFont(FName& OutTypeface)
	{
		static TWeakObjectPtr<UFont> CachedFont;
		static FName CachedTypeface;
		if (!CachedFont.IsValid())
		{
			UFont* Font = nullptr;
			if (const FUIStyleTableRow* Row = FindRowAs<FUIStyleTableRow>(GetDefault<UJMDataSettings>()->UIStyleTable, TEXT("UIStyleTableRow"), JMUIStyle::Body))
			{
				Font = Row->Font.LoadSynchronous();
				CachedTypeface = Row->Typeface;
			}
			if (!Font && GEngine)
			{
				Font = GEngine->GetSmallFont();
				CachedTypeface = NAME_None;
			}
			CachedFont = Font;
		}
		OutTypeface = CachedTypeface;
		return CachedFont.Get();
	}

	FString RespawnText(int32 RowRespawnSec, const FMonsterTableRow* Monster)
	{
		if (RowRespawnSec < 0)
		{
			return TEXT("리스폰 없음");
		}
		const int32 Sec = RowRespawnSec > 0 ? RowRespawnSec : (Monster ? Monster->RespawnSec : 0);
		return FString::Printf(TEXT("리스폰 %d초"), Sec);
	}

	// ---------- 부품 만들기 ----------
	FVector GroundPoint(UWorld* World, const ALevelMarker* Marker, double X, double Y, double FallbackZ)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(JMMarkerPreview), false, Marker);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, FVector(X, Y, FallbackZ + 3000.0), FVector(X, Y, FallbackZ - 5000.0), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint;
		}
		return FVector(X, Y, FallbackZ);
	}

	void AddPreviewMesh(ALevelMarker* Marker, USkeletalMesh* Mesh, UAnimationAsset* Pose, const FVector& Location, double Yaw, float Scale)
	{
		USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(Marker, NAME_None, RF_Transient);
		Comp->ComponentTags.Add(PreviewTag);
		Comp->bIsEditorOnly = true;
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetSkeletalMeshAsset(Mesh);
		Comp->SetupAttachment(Marker->GetRootComponent());
		Comp->SetWorldLocationAndRotation(Location, FRotator(0.0, Yaw, 0.0));
		Comp->SetWorldScale3D(FVector(Scale));
		Comp->RegisterComponent();
		if (Pose)
		{
			// 정지 자세: 재생하지 않고 0초 자세 한 번만 계산(블렌드스페이스는 입력 0 = 대기)
			Comp->OverrideAnimationData(Pose, false, false, 0.f, 0.f);
		}
	}

	struct FMonsterRequest
	{
		int32 TemplateId = 0;
		int32 Count = 0;
		int32 RespawnSec = 0;
	};
}

// ================= ULevelMarkerShapeComponent =================

class FLevelMarkerShapeProxy final : public FPrimitiveSceneProxy
{
public:
	explicit FLevelMarkerShapeProxy(const ULevelMarkerShapeComponent* Component)
		: FPrimitiveSceneProxy(Component)
		, Circles(Component->Circles)
		, Lines(Component->Lines)
		, LineColor(Component->LineColor)
	{
		bWillEverBeLit = false;
	}

	virtual SIZE_T GetTypeHash() const override
	{
		static size_t UniquePointer;
		return reinterpret_cast<size_t>(&UniquePointer);
	}

	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
	{
		const FMatrix& ToWorld = GetLocalToWorld();
		const FVector Origin = ToWorld.GetOrigin();
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			if (!(VisibilityMap & (1 << ViewIndex)))
			{
				continue;
			}
			FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);
			for (const ULevelMarkerShapeComponent::FCircle& Circle : Circles)
			{
				DrawCircle(PDI, Origin, FVector::XAxisVector, FVector::YAxisVector, Circle.Color, Circle.Radius, 64, SDPG_World, 3.f, 0.f, true);
			}
			for (const TPair<FVector, FVector>& Line : Lines)
			{
				PDI->DrawLine(ToWorld.TransformPosition(Line.Key), ToWorld.TransformPosition(Line.Value), LineColor, SDPG_World, 3.f, 0.f, true);
			}
		}
	}

	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
	{
		FPrimitiveViewRelevance Result;
		Result.bDrawRelevance = IsShown(View);
		Result.bDynamicRelevance = true;
		Result.bShadowRelevance = false;
		Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
		return Result;
	}

	virtual uint32 GetMemoryFootprint() const override
	{
		return sizeof(*this) + GetAllocatedSize();
	}

private:
	TArray<ULevelMarkerShapeComponent::FCircle> Circles;
	TArray<TPair<FVector, FVector>> Lines;
	FColor LineColor;
};

ULevelMarkerShapeComponent::ULevelMarkerShapeComponent()
{
	bIsEditorOnly = true;
	bHiddenInGame = true;
	bUseEditorCompositing = true;
	SetCastShadow(false);
	SetGenerateOverlapEvents(false);
	SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
}

FPrimitiveSceneProxy* ULevelMarkerShapeComponent::CreateSceneProxy()
{
	return new FLevelMarkerShapeProxy(this);
}

FBoxSphereBounds ULevelMarkerShapeComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	double Extent = 50.0;
	for (const FCircle& Circle : Circles)
	{
		Extent = FMath::Max(Extent, static_cast<double>(Circle.Radius));
	}
	for (const TPair<FVector, FVector>& Line : Lines)
	{
		Extent = FMath::Max3(Extent, Line.Key.Size(), Line.Value.Size());
	}
	return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector(Extent, Extent, 100.0), Extent);
}

// ================= 미리보기 만들기 =================

void LevelMarkerPreview::Clear(ALevelMarker* Marker)
{
	if (!Marker)
	{
		return;
	}
	TInlineComponentArray<UActorComponent*> Components(Marker);
	for (UActorComponent* Component : Components)
	{
		if (Component && Component->ComponentHasTag(PreviewTag))
		{
			Component->DestroyComponent();
		}
	}
	Marker->PreviewLines.Reset();
	Marker->bPreviewWarning = false;
}

void LevelMarkerPreview::Rebuild(ALevelMarker* Marker)
{
	if (!Marker || Marker->IsTemplate())
	{
		return;
	}
	Clear(Marker);

	UWorld* World = Marker->GetWorld();
	// 에디터 월드에서만(PIE·커맨드렛·미리보기 창 제외) — MapExport 커맨드렛이 표·메시를 읽지 않게
	if (!World || World->WorldType != EWorldType::Editor || IsRunningCommandlet())
	{
		return;
	}
	const int32 Mode = CVarMarkerPreview.GetValueOnGameThread();
	if (Mode <= 0)
	{
		return;
	}

	const FColor Color = TypeColor(Marker->MarkerType);
	Marker->PreviewColor = Color;
	TArray<FString>& Lines = Marker->PreviewLines;
	float Radius = 0.f;
	bool bDirection = false;
	TArray<FMonsterRequest> Monsters;
	TArray<ULevelMarkerShapeComponent::FCircle> AiCircles;
	const FNpcTableRow* NpcRow = nullptr;

	switch (Marker->MarkerType)
	{
	case EMarkerType::PlayerStart:
		Lines.Add(TEXT("시작 지점"));
		bDirection = true;
		break;

	case EMarkerType::MonsterSpawn:
		if (const FMonsterSpawnParams* Params = Marker->MarkerParams.GetPtr<FMonsterSpawnParams>())
		{
			Radius = Params->SpawnRadius;
			if (Params->ZoneName.IsEmpty())
			{
				// 구역 없는 마커(옛 맵): 서버가 마커 값을 그대로 쓴다(Room::InitRoom)
				Monsters.Add({ Params->MonsterTemplateId, FMath::Max(1, Params->MaxCount), 0 });
			}
			else
			{
				Lines.Add(Params->ZoneName);
				const FString MapName = MarkerMapName(Marker);
				const TArray<FSpawnRow>& SpawnRows = GetSpawnRows();
				if (GSpawnCache.bTableBad)
				{
					Lines.Add(TEXT("SpawnTable 표 오류"));
					Marker->bPreviewWarning = true;
				}
				for (const FSpawnRow& Row : SpawnRows)
				{
					// 서버(std::string 비교)처럼 대소문자를 구분한다
					if (Row.Map.Equals(MapName, ESearchCase::CaseSensitive) && Row.Zone.Equals(Params->ZoneName, ESearchCase::CaseSensitive))
					{
						Monsters.Add({ Row.TemplateId, Row.Count, Row.RespawnSec });
						const FMonsterTableRow* Mon = FindMonster(Row.TemplateId);
						const bool bRespawnTooShort = Row.RespawnSec > 0 && Mon && Row.RespawnSec < Mon->DeathRemoveDelaySec;
						if (Row.bBad || bRespawnTooShort || Row.Count < 1 || Row.Count > 20 || Row.RespawnSec < -1 || Row.RespawnSec > 86400)
						{
							// 서버는 이 값이면 표를 읽지 못해 시작을 멈춘다(ServerData SpawnTable 로더)
							Lines.Add(FString::Printf(TEXT("SpawnTable 값 오류 %d"), Row.TemplateId));
							Marker->bPreviewWarning = true;
						}
					}
				}
				if (Monsters.IsEmpty())
				{
					// 서버도 이 구역은 스폰하지 않고 ERROR를 남긴다
					Lines.Add(FString::Printf(TEXT("SpawnTable에 구역 없음 %s"), *MapName));
					Marker->bPreviewWarning = true;
				}
			}

			TArray<FString> RespawnLines;
			for (const FMonsterRequest& Request : Monsters)
			{
				const FMonsterTableRow* Row = FindMonster(Request.TemplateId);
				if (!Row)
				{
					Lines.Add(FString::Printf(TEXT("MonsterTable에 없음 %d"), Request.TemplateId));
					Marker->bPreviewWarning = true;
					continue;
				}
				const FString Name = Row->DisplayName.IsEmpty() ? FString::FromInt(Request.TemplateId) : Row->DisplayName;
				Lines.Add(FString::Printf(TEXT("%s %d마리"), *Name, Request.Count));
				RespawnLines.Add(Monsters.Num() > 1 ? FString::Printf(TEXT("%s %s"), *Name, *RespawnText(Request.RespawnSec, Row)) : RespawnText(Request.RespawnSec, Row));
			}
			Lines.Append(RespawnLines);

			// AI 반경(ED2): 서버는 배회·추격 제한을 실제 스폰 자리(반경 안 무작위), 나머지를 몬스터 자리에서 잰다 — 여기서는 모두 마커 중심의 대표값
			if (CVarMarkerAiRadius.GetValueOnGameThread() > 0)
			{
				for (const FMonsterRequest& Request : Monsters)
				{
					const FMonsterTableRow* Row = FindMonster(Request.TemplateId);
					if (!Row)
					{
						continue;
					}
					const FString Prefix = Monsters.Num() > 1 ? (Row->DisplayName.IsEmpty() ? FString::FromInt(Request.TemplateId) : Row->DisplayName) + TEXT(" ") : FString();
					for (const FAiRadiusKind& Kind : AiRadiusKinds)
					{
						const int32 Value = Row->*Kind.Field;
						if (Value <= 0)
						{
							continue;
						}
						const bool bSame = AiCircles.ContainsByPredicate([&](const ULevelMarkerShapeComponent::FCircle& C) { return C.Radius == Value && C.Color == Kind.Color; });
						if (!bSame)
						{
							AiCircles.Add({ static_cast<float>(Value), Kind.Color });
						}
						Lines.Add(FString::Printf(TEXT("%s%s %dcm"), *Prefix, Kind.Label, Value));
					}
				}
			}
		}
		else
		{
			Lines.Add(TEXT("스폰 값 없음"));
			Marker->bPreviewWarning = true;
		}
		break;

	case EMarkerType::Npc:
		bDirection = true;
		if (const FNpcSpawnParams* Params = Marker->MarkerParams.GetPtr<FNpcSpawnParams>())
		{
			NpcRow = FindNpc(Params->NpcTemplateId);
			if (NpcRow)
			{
				Lines.Add(NpcRow->DisplayName);
			}
			else
			{
				Lines.Add(FString::Printf(TEXT("NpcTable에 없음 %d"), Params->NpcTemplateId));
				Marker->bPreviewWarning = true;
			}
		}
		break;

	case EMarkerType::PortalTrigger:
		Lines.Add(TEXT("포털"));
		if (const FPortalTriggerParams* Params = Marker->MarkerParams.GetPtr<FPortalTriggerParams>())
		{
			Radius = Params->TriggerRadius;
			Lines.Add(Params->TargetMap.IsEmpty() ? FString(TEXT("도착 맵 없음")) : Params->TargetMap);
			Marker->bPreviewWarning |= Params->TargetMap.IsEmpty();
		}
		break;

	case EMarkerType::SafeZone:
		Lines.Add(TEXT("안전 구역"));
		if (const FSafeZoneParams* Params = Marker->MarkerParams.GetPtr<FSafeZoneParams>())
		{
			Radius = Params->Radius;
		}
		break;
	}

	// 반경 원·중심 원·방향선
	ULevelMarkerShapeComponent* Shape = NewObject<ULevelMarkerShapeComponent>(Marker, NAME_None, RF_Transient);
	Shape->ComponentTags.Add(PreviewTag);
	if (Radius > 0.f)
	{
		Shape->Circles.Add({ Radius, Color });
	}
	Shape->Circles.Add({ 40.f, Color });
	Shape->Circles.Append(AiCircles);
	if (bDirection)
	{
		Shape->Lines.Add({ FVector::ZeroVector, FVector(150.0, 0.0, 0.0) });
	}
	Shape->LineColor = Color;
	Shape->SetupAttachment(Marker->GetRootComponent());
	Shape->RegisterComponent();

	if (Mode < 2)
	{
		return;
	}

	// 외형: 마커는 지면 + 100cm에 놓인다(jm_kit.world.place_markers) — 선 추적이 실패하면 그 높이로
	const FVector Center = Marker->GetActorLocation();
	const double FallbackZ = Center.Z - 100.0;
	if (NpcRow)
	{
		if (USkeletalMesh* Mesh = NpcRow->Mesh.LoadSynchronous())
		{
			AddPreviewMesh(Marker, Mesh, NpcRow->IdleAnim.LoadSynchronous(), GroundPoint(World, Marker, Center.X, Center.Y, FallbackZ), Marker->GetActorRotation().Yaw, 1.f);
		}
	}

	int32 Total = 0;
	for (const FMonsterRequest& Request : Monsters)
	{
		Total += FMath::Max(0, Request.Count);
	}
	Total = FMath::Min(Total, MaxPreviewMeshes);
	// 대표 배치: 반경 안에 황금각 나선으로 고르게(서버는 반경 안 무작위)
	const double SpreadRadius = (Radius > 0.f ? Radius : 150.0) * 0.85;
	int32 Index = 0;
	for (const FMonsterRequest& Request : Monsters)
	{
		const FMonsterTableRow* Row = FindMonster(Request.TemplateId);
		USkeletalMesh* Mesh = Row ? Row->Mesh.LoadSynchronous() : nullptr;
		UAnimationAsset* Pose = Row ? Row->Locomotion.LoadSynchronous() : nullptr;
		const float Scale = (Row && Row->Scale > 0.f) ? Row->Scale : 1.f;
		for (int32 n = 0; n < Request.Count && Index < Total; ++n, ++Index)
		{
			if (!Mesh)
			{
				continue;
			}
			const double Distance = SpreadRadius * FMath::Sqrt((Index + 0.5) / Total);
			const double Angle = Index * 2.399963229728653;   // 황금각(라디안)
			const double X = Center.X + Distance * FMath::Cos(Angle);
			const double Y = Center.Y + Distance * FMath::Sin(Angle);
			const double Yaw = FMath::Fmod(Index * 137.5 + Marker->PointId * 31.0, 360.0);
			AddPreviewMesh(Marker, Mesh, Pose, GroundPoint(World, Marker, X, Y, FallbackZ), Yaw, Scale);
		}
	}
}

void LevelMarkerPreview::RefreshAll()
{
	if (!GEditor || IsRunningCommandlet())
	{
		return;
	}
	GSpawnCache = FSpawnCache();   // 파일 시각이 같아도 다시 읽는다(같은 시각으로 되돌린 파일·지난번 읽기 실패)
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ALevelMarker> It(World); It; ++It)
	{
		Rebuild(*It);
	}
	GEditor->RedrawLevelEditingViewports();
}

// ================= 이름표·포털 연결선 (에디터 뷰포트 캔버스) =================

void LevelMarkerPreview::DrawCanvas(UCanvas* Canvas, APlayerController* PC)
{
	if (CVarMarkerPreview.GetValueOnGameThread() <= 0 || !Canvas || !Canvas->SceneView || !Canvas->SceneView->Family || !Canvas->SceneView->Family->Scene)
	{
		return;
	}
	UWorld* World = Canvas->SceneView->Family->Scene->GetWorld();
	if (!World || World->WorldType != EWorldType::Editor)
	{
		return;
	}
	GLabelStats = FLabelStats();
	GLabelStats.Calls = 1;
	GLabelStats.Clip = FVector2D(Canvas->ClipX, Canvas->ClipY);
	FName Typeface;
	UFont* Font = GetLabelFont(Typeface);
	GLabelStats.Font = Font ? FString::Printf(TEXT("%s/%s"), *Font->GetName(), *Typeface.ToString()) : TEXT("없음");
	if (!Font)
	{
		return;
	}
	const FSlateFontInfo FontInfo(Font, 11, Typeface);
	constexpr float LineHeight = 17.f;
	const FVector ViewOrigin = Canvas->SceneView->ViewMatrices.GetViewOrigin();
	const double MaxDistSq = FMath::Square(CVarLabelDistM.GetValueOnGameThread() * 100.0);

	TArray<const ALevelMarker*> Markers;
	TMap<int32, const ALevelMarker*> ById;
	for (TActorIterator<ALevelMarker> It(World); It; ++It)
	{
		if (!It->IsHiddenEd())
		{
			Markers.Add(*It);
			ById.Add(It->PointId, *It);
		}
	}

	GLabelStats.Markers = Markers.Num();
	for (const ALevelMarker* Marker : Markers)
	{
		const FVector Location = Marker->GetActorLocation();
		GLabelStats.WithLines += Marker->PreviewLines.IsEmpty() ? 0 : 1;

		// 포털 → 같은 레벨의 도착 마커 연결선(매 프레임 지금 자리로 그림)
		if (Marker->MarkerType == EMarkerType::PortalTrigger)
		{
			const FPortalTriggerParams* Params = Marker->MarkerParams.GetPtr<FPortalTriggerParams>();
			const ALevelMarker* const* Target = Params ? ById.Find(Params->TargetPointId) : nullptr;
			if (Target && Params->TargetMap == MarkerMapName(Marker))
			{
				const FVector A = Canvas->Project(Location);
				const FVector B = Canvas->Project((*Target)->GetActorLocation());
				if (A.Z > 0.0 && B.Z > 0.0)
				{
					FCanvasLineItem LineItem(FVector2D(A.X, A.Y), FVector2D(B.X, B.Y));
					LineItem.SetColor(Marker->PreviewColor);
					LineItem.LineThickness = 2.f;
					Canvas->DrawItem(LineItem);
				}
			}
		}

		if (Marker->PreviewLines.IsEmpty() || FVector::DistSquared(ViewOrigin, Location) > MaxDistSq)
		{
			continue;
		}
		++GLabelStats.InRange;
		const FVector Screen = Canvas->Project(Location + FVector(0.0, 0.0, 250.0));
		if (Screen.Z <= 0.0)
		{
			continue;
		}
		++GLabelStats.OnScreen;
		const FLinearColor TextColor = Marker->bPreviewWarning ? FLinearColor(WarningColor) : FLinearColor(Marker->PreviewColor);
		float Y = Screen.Y - LineHeight * Marker->PreviewLines.Num();
		for (const FString& Line : Marker->PreviewLines)
		{
			FCanvasTextItem TextItem(FVector2D(Screen.X, Y), FText::FromString(Line), FontInfo, TextColor);
			TextItem.bCentreX = true;
			TextItem.EnableShadow(FLinearColor::Black);
			Canvas->DrawItem(TextItem);
			Y += LineHeight;
			++GLabelStats.Lines;
		}
	}
}
