#include "Managers/JMFxManager.h"
#include "JMLog.h"
#include "Managers/JMObjectManager.h"
#include "Managers/JMDataManager.h"
#include "Data/SkillTableRow.h"
#include "Character/JMCharacterBase.h"
#include "Game/FxSpawn.h"
#include "Game/ProjectileFx.h"
#include "Components/CapsuleComponent.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Engine/StaticMesh.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Game/TelegraphDecal.h"
#include "Materials/MaterialInterface.h"
#include "CollisionQueryParams.h"
#include "EngineUtils.h"

const UJMObjectManager* UJMFxManager::GetObjectManager() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMObjectManager>() : nullptr;
}

void UJMFxManager::Clear()
{
	LastAttackSkill.Empty();
	StopOnHitProjectiles.Empty();
	for (TPair<int32, TArray<TWeakObjectPtr<ATelegraphDecal>>>& Pair : Telegraphs)
		for (TWeakObjectPtr<ATelegraphDecal>& Decal : Pair.Value)
			if (Decal.IsValid()) Decal->Destroy();
	Telegraphs.Empty();
}

void UJMFxManager::ShowTelegraph(int32 AttackerId, AJMCharacterBase* Attacker, const FMonsterTelegraphInfo& Telegraph, const FSkillTableRow* Skill)
{
	UWorld* World = GetWorld();
	if (World == nullptr || Telegraph.TelegraphMs <= 0) return;
	if (TelegraphMaterial == nullptr)
	{
		// 몬스터 경고용 머티리얼 인스턴스(빨강). 없으면 내 범위 표시 머티리얼로 그린다
		TelegraphMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/Indicator/MI_TelegraphIndicator.MI_TelegraphIndicator"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (TelegraphMaterial == nullptr)
			TelegraphMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/Indicator/M_SkillIndicator.M_SkillIndicator"));
		if (TelegraphMaterial == nullptr) return;
	}

	// 바닥 높이: 지점마다 위에서 아래로 지형·건물만 찾는다(캐릭터는 무시). 못 찾으면 시전자 발 높이
	float FeetZ = 0.f;
	if (Attacker)
	{
		const UCapsuleComponent* Capsule = Attacker->GetCapsuleComponent();
		FeetZ = Attacker->GetActorLocation().Z - (Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
	}
	auto GroundAt = [World, FeetZ](const FVector2D& P)
	{
		FHitResult Hit;
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		if (World->LineTraceSingleByObjectType(Hit, FVector(P.X, P.Y, FeetZ + 500.f), FVector(P.X, P.Y, FeetZ - 1500.f), Objects))
			return FVector(P.X, P.Y, Hit.ImpactPoint.Z);
		return FVector(P.X, P.Y, FeetZ);
	};

	TArray<FTelegraphShape> Shapes;
	if (Telegraph.bRect)
	{
		if (Attacker == nullptr) return;
		// 서버는 자기가 아는 시전자 위치에서 돌진을 판정한다. 화면의 몸은 보간 때문에 그보다 뒤처져 있으므로 마지막으로 받은 위치를 쓴다
		const Protocol::PositionInfo& ServerPos = Attacker->GetObjectInfo().position();
		const FVector2D From(ServerPos.x(), ServerPos.y());
		const FVector2D Delta = Telegraph.DashEnd - From;
		const float Len = Delta.Size();
		const float Yaw = Len > 1.f ? FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X)) : Attacker->GetActorRotation().Yaw;
		FTelegraphShape& S = Shapes.AddDefaulted_GetRef();
		S.bRect = true;
		S.Center = GroundAt(From + Delta * 0.5f);
		S.Yaw = Yaw;
		S.HalfF = FMath::Max(Len * 0.5f, 50.f);
		S.HalfS = Telegraph.Width * 0.5f;
	}
	else
	{
		for (const FVector2D& P : Telegraph.Points)
		{
			FTelegraphShape& S = Shapes.AddDefaulted_GetRef();
			S.Center = GroundAt(P);
			S.HalfF = S.HalfS = Telegraph.Radius;
		}
	}
	if (Shapes.Num() == 0) return;

	// 경고 데칼은 비탈 때문에 위아래로 깊게 투영하므로 안에 선 캐릭터 몸까지 빨갛게 칠한다
	StopCharactersReceivingDecals(World);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATelegraphDecal* Decal = World->SpawnActor<ATelegraphDecal>(ATelegraphDecal::StaticClass(), FTransform(Shapes[0].Center), Params);
	if (Decal == nullptr) return;
	Decal->Init(TelegraphMaterial, Shapes, Telegraph.TelegraphMs / 1000.f);
	if (UFXSystemAsset* ImpactFx = Skill && !Skill->Fx.IsNull() ? Skill->Fx.LoadSynchronous() : nullptr)
	{
		const float Scale = !Telegraph.bRect && Skill->FxBaseRadius > 0.f ? Telegraph.Radius / Skill->FxBaseRadius : 1.f;
		Decal->SetImpactFx(ImpactFx, Scale, Attacker, Telegraph.bRect ? Telegraph.DashMs / 1000.f : 0.f);
	}
	TArray<TWeakObjectPtr<ATelegraphDecal>>& List = Telegraphs.FindOrAdd(AttackerId);
	List.RemoveAll([](const TWeakObjectPtr<ATelegraphDecal>& D) { return !D.IsValid(); });
	List.Add(Decal);
}

void UJMFxManager::StopCharactersReceivingDecals(UWorld* World)
{
	if (World == nullptr) return;
	for (TActorIterator<AJMCharacterBase> It(World); It; ++It)
	{
		TInlineComponentArray<UPrimitiveComponent*> Prims(*It);
		for (UPrimitiveComponent* Prim : Prims)
			if (Prim && Prim->bReceivesDecals) Prim->SetReceivesDecals(false);
	}
}

void UJMFxManager::CancelTelegraphs(int32 AttackerId)
{
	if (TArray<TWeakObjectPtr<ATelegraphDecal>>* List = Telegraphs.Find(AttackerId))
	{
		for (TWeakObjectPtr<ATelegraphDecal>& Decal : *List)
			if (Decal.IsValid()) Decal->Destroy();
		Telegraphs.Remove(AttackerId);
	}
}

bool UJMFxManager::FStopOnHitProjectile::IsFinished() const
{
	if (!Gate->bLaunched) return !Caster.IsValid();
	const AProjectileFx* Proj = Cast<AProjectileFx>(Actor->Get());
	return Proj == nullptr || Proj->IsFinished();
}

void UJMFxManager::NoteAttack(int32 AttackerId, int32 SkillId)
{
	// 피격 이펙트 대신 고르기용(D-254, SC_DAMAGE.skill_id가 0일 때만 — D-359). 내 시전도 SC_PLAYER_ATTACK이 오므로 시전 확정과 상관없이 적는다.
	LastAttackSkill.Add(AttackerId, SkillId);
}

void UJMFxManager::PlayAttackFx(AJMCharacterBase* Attacker, int32 AttackerId, int32 SkillId, const FSkillTableRow& Skill, int32 TargetId, float AimYaw, float AimX, float AimY)
{
	if (Skill.HitShape == ESkillHitShape::Pierce && Skill.MaxTargets > 0)
	{
		// 연출 액터는 타격 시점에 만들어지므로 담을 자리를 먼저 넘긴다
		TArray<FStopOnHitProjectile>& List = StopOnHitProjectiles.FindOrAdd(AttackerId);
		List.RemoveAll([](const FStopOnHitProjectile& E) { return E.IsFinished(); });
		// 보통 1~2개. 끝난 것(비행 끝·발사 전 시전자 소멸)은 위에서 지우고, 혹시 남는 것에 대비해 수를 막는다
		constexpr int32 MaxTrackedPerAttacker = 4;
		if (List.Num() >= MaxTrackedPerAttacker) List.RemoveAt(0);
		FStopOnHitProjectile& Entry = List.AddDefaulted_GetRef();
		Entry.Actor = MakeShared<TWeakObjectPtr<AActor>>();
		Entry.Gate = MakeShared<FProjectileLaunchGate>();
		Entry.Caster = Attacker;
		Entry.SkillId = SkillId;
		Entry.RemainHits = Skill.MaxTargets;
		SpawnSkillFx(Attacker, Skill, TargetId, AimYaw, AimX, AimY, nullptr, nullptr, Entry.Actor, Entry.Gate);
	}
	else
	{
		SpawnSkillFx(Attacker, Skill, TargetId, AimYaw, AimX, AimY);
	}
}

void UJMFxManager::OnHit(int32 AttackerId, int32 SkillId, AJMCharacterBase* Target)
{
	SpawnHitFx(AttackerId, SkillId, Target);
	TArray<FStopOnHitProjectile>* List = StopOnHitProjectiles.Find(AttackerId);
	if (List == nullptr) return;
	List->RemoveAll([](const FStopOnHitProjectile& E) { return E.IsFinished(); });

	// 가장 먼저 쏜 같은 스킬 투사체가 받는다. 다른 스킬의 피해(장판 등)는 세지 않고, 스킬 번호가 없는 피해(0)는 예전처럼 센다
	const int32 Index = List->IndexOfByPredicate([SkillId](const FStopOnHitProjectile& E) { return SkillId == 0 || E.SkillId == SkillId; });
	if (Index != INDEX_NONE && --(*List)[Index].RemainHits <= 0)
	{
		FStopOnHitProjectile& Stop = (*List)[Index];
		if (AProjectileFx* Proj = Cast<AProjectileFx>(Stop.Actor->Get()))
			Proj->StopNow();
		else if (!Stop.Gate->bLaunched)
			Stop.Gate->bSkip = true;   // 아직 타격 시점 전 — 발사 타이머가 보고 만들지 않는다
		List->RemoveAt(Index);
	}
	if (List->Num() == 0) StopOnHitProjectiles.Remove(AttackerId);
}

void UJMFxManager::SpawnSkillFx(AJMCharacterBase* Attacker, const FSkillTableRow& Skill, int32 TargetId, float AimYaw, float AimX, float AimY,
	TWeakObjectPtr<UFXSystemComponent>* OutComp, FTimerHandle* OutTimer, TSharedPtr<TWeakObjectPtr<AActor>> OutProjectile, TSharedPtr<FProjectileLaunchGate> LaunchGate)
{
	UWorld* World = GetWorld();
	if (World == nullptr || Attacker == nullptr) return;

	UFXSystemAsset* Fx = Skill.Fx.IsNull() ? nullptr : Skill.Fx.LoadSynchronous();
	if (Fx == nullptr && !Skill.Fx.IsNull())
	{
		UE_LOG(LogJMGame, Warning, TEXT("SpawnSkillFx: Fx load failed (%s)"), *Skill.Fx.ToString());
	}
	// 이펙트 크기는 스킬 범위(Radius) 기준이다. 서버 판정·조준 인디케이터와 같은 값을 쓴다.
	const float FxScale = Skill.FxBaseRadius > 0.f ? Skill.Radius / Skill.FxBaseRadius : 1.f;
	const float FeetZOffset = -Attacker->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f;

	// 지면 장판: 서버가 사거리로 보정한 지점에 지속시간 동안 재생한다. 이펙트가 없으면 디버그 원으로 표시한다.
	if (Skill.HitShape == ESkillHitShape::Zone)
	{
		if (Skill.DurationMs <= 0) return;
		const FVector Center(AimX, AimY, Attacker->GetActorLocation().Z + FeetZOffset);
		const float DurationSec = Skill.DurationMs / 1000.f;

		UFXSystemComponent* FxComp = JMFx::SpawnAtLocation(World, Fx, Center, FRotator::ZeroRotator, FxScale);
		if (FxComp)
		{
			// 반복 재생 이펙트도 지속시간이 끝나면 멈춘다. 비활성화 후 남은 파티클이 사라지면 자동 삭제된다.
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(FxComp, [FxComp]() { FxComp->Deactivate(); }), DurationSec, false);
			if (OutComp) *OutComp = FxComp;
			if (OutTimer) *OutTimer = Handle;
		}
		else
		{
			DrawDebugCircle(World, Center, Skill.Radius, 48, FColor(255, 80, 80), false, DurationSec, 0, 4.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
		}
		return;
	}

	// 투사체(D-254): 타격 시점(= 시위를 놓는 순간)에 화살 연출을 대상 쪽으로 날린다. 판정·피해는 서버가 따로 계산한다(SC_DAMAGE).
	// 느린 관통 투사체(Pierce, D-278): 대상 없이 조준 방향으로 사거리(Range)까지 곧게 날리고, ProjMesh(빛의 화살)가 있으면 싣는다.
	if (Skill.HitShape == ESkillHitShape::Pierce)
	{
		UStaticMesh* Mesh = Skill.ProjMesh.IsNull() ? nullptr : Skill.ProjMesh.LoadSynchronous();
		if ((Fx == nullptr && Mesh == nullptr) || Skill.ProjSpeed <= 0.f)
		{
			if (LaunchGate.IsValid()) LaunchGate->bLaunched = true;   // 보일 것이 없다 — 세기 목록에 남기지 않는다
			return;
		}

		TWeakObjectPtr<AJMCharacterBase> WeakAttacker = Attacker;
		TWeakObjectPtr<UFXSystemAsset> WeakFx = Fx;
		TWeakObjectPtr<UStaticMesh> WeakMesh = Mesh;
		const float Speed = Skill.ProjSpeed;
		const float MaxRange = Skill.Range;
		const float StartScale = Skill.ProjStartScale, EndScale = Skill.ProjMeshScale, GrowSec = Skill.ProjGrowMs / 1000.f;
		const float StartFwd = Skill.ProjStartFwdCm, WidthCm = Skill.Width;
		auto Launch = [WeakAttacker, WeakFx, WeakMesh, AimYaw, Speed, MaxRange, StartScale, EndScale, GrowSec, StartFwd, WidthCm, OutProjectile, LaunchGate]()
			{
				if (!WeakAttacker.IsValid()) return;
				if (LaunchGate.IsValid() && LaunchGate->bSkip) return;   // 발사 전에 서버 명중을 다 받았다(GP7)
				AProjectileFx* Proj = AProjectileFx::Launch(WeakAttacker.Get(), nullptr, WeakFx.Get(), AimYaw, Speed, MaxRange, StartFwd);
				if (Proj && WeakMesh.IsValid()) Proj->AttachMesh(WeakMesh.Get(), StartScale, EndScale, GrowSec, WidthCm);
				if (Proj && OutProjectile.IsValid()) *OutProjectile = Proj;
				if (LaunchGate.IsValid()) LaunchGate->bLaunched = true;   // 만들지 못했어도 비행 끝으로 본다(세기 목록에서 지워짐)
			};
		if (Skill.HitDelayMs > 0)
		{
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Attacker, Launch), Skill.HitDelayMs / 1000.f / Attacker->GetAttackPlayRate(&Skill), false);
			if (OutTimer) *OutTimer = Handle;
		}
		else
		{
			Launch();
		}
		return;
	}

	if (Skill.HitShape == ESkillHitShape::Projectile)
	{
		if (Fx == nullptr || Skill.ProjSpeed <= 0.f) return;

		TWeakObjectPtr<AJMCharacterBase> WeakAttacker = Attacker;
		TWeakObjectPtr<AJMCharacterBase> WeakTarget;
		if (TargetId != 0)
		{
			if (const UJMObjectManager* ObjectManager = GetObjectManager()) WeakTarget = ObjectManager->FindObject(TargetId);
		}
		TWeakObjectPtr<UFXSystemAsset> WeakFx = Fx;
		TWeakObjectPtr<UStaticMesh> WeakMesh = Skill.ProjMesh.IsNull() ? nullptr : Skill.ProjMesh.LoadSynchronous();
		const float MeshScale = Skill.ProjMeshScale;
		const float Speed = Skill.ProjSpeed;
		const float MaxRange = FMath::Max(Skill.Range, Skill.CastRange) * 1.2f + 100.f;
		auto Launch = [WeakAttacker, WeakTarget, WeakFx, WeakMesh, MeshScale, AimYaw, Speed, MaxRange, OutProjectile]()
			{
				if (!WeakAttacker.IsValid() || !WeakFx.IsValid()) return;
				AProjectileFx* Proj = AProjectileFx::Launch(WeakAttacker.Get(), WeakTarget.Get(), WeakFx.Get(), AimYaw, Speed, MaxRange);
				if (Proj && WeakMesh.IsValid()) Proj->AttachMesh(WeakMesh.Get(), MeshScale, MeshScale, /*GrowSec*/ 0.f, /*WidthCm*/ 0.f);
				if (Proj && OutProjectile.IsValid()) *OutProjectile = Proj;
			};

		if (Skill.HitDelayMs > 0)
		{
			FTimerHandle Handle;
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Attacker, Launch), Skill.HitDelayMs / 1000.f / Attacker->GetAttackPlayRate(&Skill), false);
			if (OutTimer) *OutTimer = Handle;
		}
		else
		{
			Launch();
		}
		return;
	}

	// 부채꼴·직선: 타격 시점(HitDelayMs)에 시전자 발밑에서 시전 방향으로 한 번 재생한다. 이펙트가 없으면 표시하지 않는다.
	if (Fx == nullptr || (Skill.HitShape != ESkillHitShape::Sector && Skill.HitShape != ESkillHitShape::Line)) return;

	TWeakObjectPtr<AJMCharacterBase> WeakAttacker = Attacker;
	TWeakObjectPtr<UFXSystemAsset> WeakFx = Fx;
	auto Play = [WeakAttacker, WeakFx, AimYaw, FxScale, FeetZOffset]()
		{
			if (!WeakAttacker.IsValid() || !WeakFx.IsValid()) return;
			// 바닥 층(균열·먼지)이 데칼이라 범위 안 캐릭터 몸에도 칠해진다. 남의 시전은 범위 표시를 거치지 않으므로 여기서 끈다
			StopCharactersReceivingDecals(WeakAttacker->GetWorld());
			const FVector Location = WeakAttacker->GetActorLocation() + FVector(0.f, 0.f, FeetZOffset);
			JMFx::SpawnAtLocation(WeakAttacker->GetWorld(), WeakFx.Get(), Location, FRotator(0.f, AimYaw, 0.f), FxScale);
		};

	if (Skill.HitDelayMs > 0)
	{
		// 서버 판정 시점과 같게 재생 배율(기본 공격은 AttackSpeed)로 나눈다.
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Attacker, Play), Skill.HitDelayMs / 1000.f / Attacker->GetAttackPlayRate(&Skill), false);
		if (OutTimer) *OutTimer = Handle;
	}
	else
	{
		Play();
	}
}

FSoftObjectPath UJMFxManager::GetLifeFxPath(EJMLifeFx Kind)
{
	switch (Kind)
	{
	case EJMLifeFx::LevelUp: return FSoftObjectPath(TEXT("/Game/FX/Life/NS_Life_LevelUp.NS_Life_LevelUp"));
	case EJMLifeFx::Revive:  return FSoftObjectPath(TEXT("/Game/FX/Life/NS_Life_Revive.NS_Life_Revive"));
	case EJMLifeFx::HealHp:  return FSoftObjectPath(TEXT("/Game/FX/Life/NS_Life_Heal.NS_Life_Heal"));
	case EJMLifeFx::HealMp:  return FSoftObjectPath(TEXT("/Game/FX/Life/NS_Life_Mana.NS_Life_Mana"));
	default:                 return FSoftObjectPath();
	}
}

void UJMFxManager::PlayLifeFx(EJMLifeFx Kind, AJMCharacterBase* Character)
{
	if (Character == nullptr) return;
	UFXSystemAsset* Fx = Cast<UFXSystemAsset>(GetLifeFxPath(Kind).TryLoad());   // 미리 로드됨(UJMDataManager) — 보통 바로 돌아온다
	if (Fx == nullptr) return;
	// 발밑 고리가 데칼이라 몸에 칠해지지 않게 한다
	StopCharactersReceivingDecals(GetWorld());
	JMFx::SpawnAttached(Fx, Character->GetMesh(), EAttachLocation::SnapToTarget, /*bAutoDestroy*/ true);
}

void UJMFxManager::SpawnHitFx(int32 AttackerId, int32 SkillId, AJMCharacterBase* Target)
{
	if (Target == nullptr) return;
	// 서버가 피해를 낸 스킬을 실어 준다(D-359). 0(스킬 없는 피해)이면 공격자의 마지막 시전으로 대신 고른다
	if (SkillId == 0)
	{
		const int32* LastSkillId = LastAttackSkill.Find(AttackerId);
		if (LastSkillId == nullptr) return;
		SkillId = *LastSkillId;
	}

	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillById(SkillId) : nullptr;
	if (Skill == nullptr || Skill->HitFx.IsNull()) return;

	UFXSystemAsset* HitFx = Skill->HitFx.LoadSynchronous();   // 미리 로드됨(UJMDataManager) — 보통 바로 돌아온다
	if (HitFx == nullptr) return;

	// 몸 가운데(캡슐 중심)에서 공격자 쪽을 보게 재생한다.
	FRotator Facing = Target->GetActorRotation();
	const UJMObjectManager* ObjectManager = GetObjectManager();
	if (const AJMCharacterBase* Attacker = ObjectManager ? ObjectManager->FindObject(AttackerId) : nullptr)
	{
		Facing = (Attacker->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D().Rotation();
	}
	JMFx::SpawnAtLocation(Target->GetWorld(), HitFx, Target->GetActorLocation(), Facing);
}
