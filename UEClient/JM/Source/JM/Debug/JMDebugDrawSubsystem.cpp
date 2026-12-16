#include "Debug/JMDebugDrawSubsystem.h"
#include "JMLog.h"
#include "Character/JMCharacterBase.h"
#include "Character/NpcCharacter.h"
#include "Managers/JMDataManager.h"
#include "Managers/JMObjectManager.h"
#include "Player/JMMyPlayer.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
	// 화면 왼쪽 위 줄 번호(AddOnScreenDebugMessage 키) — 다른 화면 메시지와 겹치지 않게 큰 수
	constexpr int32 ScreenKeyBase = 0x4A4D4400;

	// 원은 지면 위 수평으로, 지형에 묻히지 않게 앞쪽 깊이로 그린다
	void DrawFlatCircle(UWorld* World, const FVector& Center, float Radius, const FColor& Color, float Thickness)
	{
#if ENABLE_DRAW_DEBUG
		if (Radius <= 0.f) return;
		const int32 Segments = FMath::Clamp(FMath::RoundToInt(Radius / 40.f), 32, 256);
		DrawDebugCircle(World, Center + FVector(0, 0, 20), Radius, Segments, Color, false, -1.f, SDPG_Foreground, Thickness, FVector(1, 0, 0), FVector(0, 1, 0), false);
#endif
	}

	// 서버 좌표(지면 z) = 액터 자리에서 서버 z 오프셋을 뺀 것
	FVector GroundOf(const AJMCharacterBase* Character)
	{
		return Character->GetActorLocation() - FVector(0, 0, Character->GetServerZOffset());
	}

	float HorizontalDist(const FVector& A, const FVector& B)
	{
		return FVector::Dist2D(A, B);
	}
}

void UJMDebugDrawSubsystem::SetShowView(bool bShow)
{
	bShowView = bShow;
	LastSeen.Reset();
	bLastSeenValid = false;
}

void UJMDebugDrawSubsystem::SetShowMonsterAi(bool bShow)
{
	bShowMonsterAi = bShow;
}

bool UJMDebugDrawSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UJMDebugDrawSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UJMDebugDrawSubsystem, STATGROUP_Tickables);
}

void UJMDebugDrawSubsystem::Tick(float DeltaTime)
{
#if ENABLE_DRAW_DEBUG
	if (bShowView) DrawView();
	if (bShowMonsterAi) DrawMonsterAi();
#endif
}

void UJMDebugDrawSubsystem::DrawView()
{
	UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UJMObjectManager* ObjectManager = GI ? GI->GetSubsystem<UJMObjectManager>() : nullptr;
	const UJMDataManager* DataManager = GI ? GI->GetSubsystem<UJMDataManager>() : nullptr;
	const AJMMyPlayer* Me = ObjectManager ? ObjectManager->GetMyPlayer() : nullptr;
	if (!Me || !DataManager)
	{
		return;
	}

	const FVector MyGround = GroundOf(Me);
	const FString MapName = UWorld::RemovePIEPrefix(World->GetMapName());
	const FWorldTableRow* WorldRow = DataManager->FindWorldByMap(MapName);
	int32 Line = 0;
	auto Screen = [&Line](const FColor& Color, const FString& Text)
	{
		if (GEngine) GEngine->AddOnScreenDebugMessage(ScreenKeyBase + Line, 0.f, Color, Text);
		++Line;
	};

	if (WorldRow)
	{
		const float R = static_cast<float>(WorldRow->ViewRadiusCm);
		const float H = static_cast<float>(WorldRow->ViewHysteresisCm);
		DrawFlatCircle(World, MyGround, R, FColor(80, 200, 255), 12.f);
		DrawFlatCircle(World, MyGround, R + H, FColor(40, 90, 255), 12.f);
		Screen(FColor(80, 200, 255), FString::Printf(TEXT("[ShowView] %s  enter R %.0fcm (light blue)  leave R+H %.0fcm (blue)"), *MapName, R, R + H));
	}
	else
	{
		Screen(FColor::Red, FString::Printf(TEXT("[ShowView] WorldTable has no MapName '%s'"), *MapName));
	}

	// 받은 오브젝트 수: 캐릭터(나 제외 — 몬스터·다른 플레이어), 마을 NPC, 바닥 드랍
	int32 Monsters = 0, Players = 0;
	TMap<int32, FVector> Now;
	for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetObjects())
	{
		const AJMCharacterBase* Character = Pair.Value;
		if (!Character || Character == Me) continue;
		(Cast<ANpcCharacter>(Character) ? Monsters : Players)++;
		Now.Add(Pair.Key, GroundOf(Character));
	}
	Screen(FColor::White, FString::Printf(TEXT("[ShowView] monsters %d  players %d  npcs %d  drops %d"),
		Monsters, Players, ObjectManager->GetNpcs().Num(), ObjectManager->GetDropCount()));

	// 들어옴·나감 거리 로그(켠 뒤 첫 프레임은 기준만 잡는다)
	if (bLastSeenValid)
	{
		for (const TPair<int32, FVector>& Pair : Now)
		{
			if (!LastSeen.Contains(Pair.Key))
				UE_LOG(LogJMCheat, Log, TEXT("ShowView: enter id=%d dist=%.0fcm"), Pair.Key, HorizontalDist(MyGround, Pair.Value));
		}
		for (const TPair<int32, FVector>& Pair : LastSeen)
		{
			if (!Now.Contains(Pair.Key))
				UE_LOG(LogJMCheat, Log, TEXT("ShowView: leave id=%d dist=%.0fcm (last position)"), Pair.Key, HorizontalDist(MyGround, Pair.Value));
		}
	}
	LastSeen = MoveTemp(Now);
	bLastSeenValid = true;
}

void UJMDebugDrawSubsystem::DrawMonsterAi()
{
	UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UJMObjectManager* ObjectManager = GI ? GI->GetSubsystem<UJMObjectManager>() : nullptr;
	const UJMDataManager* DataManager = GI ? GI->GetSubsystem<UJMDataManager>() : nullptr;
	if (!ObjectManager || !DataManager)
	{
		return;
	}

	const FColor Wander(90, 220, 120), Aggro(240, 70, 60), Leash(255, 210, 80), Call(255, 140, 40), Keep(80, 220, 220);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(ScreenKeyBase + 10, 0.f, FColor::White,
			TEXT("[ShowMonsterAi] aggro red / call orange / keep cyan = monster   wander green / leash yellow = first seen (home?)"));
	}

	for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetObjects())
	{
		const ANpcCharacter* Monster = Cast<ANpcCharacter>(Pair.Value);
		if (!Monster) continue;
		const FMonsterTableRow* Row = DataManager->FindMonster(Monster->GetObjectInfo().template_id());
		if (!Row) continue;

		const FVector At = GroundOf(Monster);
		DrawFlatCircle(World, At, Row->AggroRangeCm, Aggro, 4.f);
		DrawFlatCircle(World, At, Row->CallRadiusCm, Call, 4.f);
		DrawFlatCircle(World, At, Row->KeepRangeCm, Keep, 4.f);

		const FVector Home = Monster->GetFirstSeenLocation();
		DrawFlatCircle(World, Home, Row->WanderRadiusCm, Wander, 4.f);
		DrawFlatCircle(World, Home, Row->LeashRangeCm, Leash, 4.f);
		DrawDebugLine(World, Home + FVector(0, 0, 20), At + FVector(0, 0, 20), Wander, false, -1.f, SDPG_Foreground, 2.f);
		DrawDebugString(World, Home + FVector(0, 0, 120), FString::Printf(TEXT("home? %d"), Pair.Key), nullptr, Wander, 0.f, true);
	}
}
