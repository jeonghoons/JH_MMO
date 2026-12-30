#include "Player/Components/MyCastComponent.h"
#include "JMLog.h"
#include "Player/Components/MyMoveSyncComponent.h"
#include "Player/JMMyPlayer.h"
#include "Data/MovementTableRow.h"
#include "Data/SkillTableRow.h"
#include "Managers/JMDataManager.h"
#include "Managers/JMObjectManager.h"
#include "Managers/JMFxManager.h"
#include "UI/JMUIManager.h"
#include "Game/ProjectileFx.h"
#include "Character/NpcCharacter.h"
#include "Network/JMNetworkManager.h"
#include "Protocol/JMProtocol.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Particles/ParticleSystemComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	// 응답(SC_PLAYER_ATTACK·SC_ATTACK_RESULT)이 이 시간 안에 오지 않으면 대기를 풀어 다음 시전을 보낼 수 있게 한다(되돌리지는 않음).
	constexpr double PendingCastTimeoutSec = 2.0;
	// 조준 중 범위 표시는 매 프레임 놓으므로, 새로 들어온 캐릭터의 데칼 받기는 이 간격으로만 끈다
	constexpr double DecalSweepIntervalSec = 0.2;
}

UMyCastComponent::UMyCastComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // AJMMyPlayer::Tick이 순서대로 부른다
}

AJMMyPlayer* UMyCastComponent::GetMyPlayer() const
{
	return CastChecked<AJMMyPlayer>(GetOwner());
}

void UMyCastComponent::Configure(const FMovementTableRow& Row)
{
	AimMinInterval = Row.ServerAimMinIntervalMs / 1000.f;
	AimAssistRadiusCm = Row.AimAssistRadiusCm;
}

void UMyCastComponent::TickAim()
{
	if (bAiming)
	{
		const FSkillTableRow* AimSkill = FindMySkill(AimingSlot);
		FAimResult Aim;
		if (AimSkill == nullptr) EndLocalAim(true);
		else if ((FPlatformTime::Seconds() - AimStartTime) * 1000.0 >= AimMaxMs) EndLocalAim(true);   // 최대 유지 시간: 서버보다 먼저 끈다
		else if (ComputeAim(*AimSkill, Aim)) ShowSkillIndicator(*AimSkill, Aim, -1.f);
	}
	TickSkillIndicator();
}

void UMyCastComponent::TickDevAutoAttack()
{
	if (DevAutoRemain > 0)
	{
		const uint32 Before = AttackSeq;
		CastSkillSlot(DevAutoSlot);
		if (AttackSeq != Before) --DevAutoRemain;
	}
}

const FSkillTableRow* UMyCastComponent::FindMySkill(int32 Slot) const
{
	const AJMMyPlayer* Me = GetMyPlayer();
	UJMDataManager* DataManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	if (DataManager == nullptr) return nullptr;

	return DataManager->FindSkillBySlot(Me->GetWeaponType(), Slot);
}

float UMyCastComponent::AimRangeCm(const FSkillTableRow& Skill, const ANpcCharacter& Target)
{
	return Skill.CastRange + Target.GetBodyRadiusCm();
}

bool UMyCastComponent::IsBlockedByWall(const ANpcCharacter& Npc) const
{
	const AJMMyPlayer* Me = GetMyPlayer();
	const UWorld* World = GetWorld();
	if (World == nullptr) return false;

	const FVector Eye = Me->GetActorLocation() + FVector(0.f, 0.f, Me->BaseEyeHeight);
	const FVector Body = Npc.GetActorLocation();
	const FVector Head = Body + FVector(0.f, 0.f, Npc.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FCollisionObjectQueryParams WallTypes(ECC_WorldStatic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AimWall), false, Me);
	Params.AddIgnoredActor(&Npc);
	return World->LineTraceTestByObjectType(Eye, Body, WallTypes, Params) && World->LineTraceTestByObjectType(Eye, Head, WallTypes, Params);
}

void UMyCastComponent::ShowBlockedNotice() const
{
	const UGameInstance* GameInstance = GetMyPlayer()->GetGameInstance();
	if (UJMUIManager* UIManager = GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr)
		UIManager->ShowRejectNotice(FText::FromString(TEXT("대상이 벽에 가려져 있습니다.")));
}

// 화면 중앙(크로스헤어)을 지나는 카메라 레이로 시전 방향/대상/지면 지점을 구한다.
bool UMyCastComponent::ComputeAim(const FSkillTableRow& Skill, FAimResult& Out) const
{
	const AJMMyPlayer* Me = GetMyPlayer();
	Out = FAimResult();
	if (Me->GetController() == nullptr || GetWorld() == nullptr) return false;

	FVector CamLoc;
	FRotator CamRot;
	Me->GetController()->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector CamForward = CamRot.Vector();
	const FVector Self = Me->GetActorLocation();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AimTrace), false, Me);

	if (Skill.TargetingType == ESkillTargetingType::Targeted)
	{
		// 카메라와 캐릭터 사이의 물체는 무시하도록 캐릭터 위치쯤에서 시작한다. 크로스헤어 아래의 몬스터 중 가장 가까운 것을 고른다.
		const FVector Start = CamLoc + CamForward * Me->GetCameraBoom()->TargetArmLength;
		const FVector End = Start + CamForward * (Skill.CastRange + 200.f);

		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByChannel(Hits, Start, End, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(AimAssistRadiusCm), Params);

		const ANpcCharacter* Best = nullptr;
		float BestDistSq = TNumericLimits<float>::Max();
		for (const FHitResult& Hit : Hits)
		{
			const ANpcCharacter* Npc = Cast<ANpcCharacter>(Hit.GetActor());
			if (Npc == nullptr || Npc->IsDeadActor()) continue;

			const float DistSq = FVector::DistSquaredXY(Self, Npc->GetActorLocation());
			if (DistSq > FMath::Square(AimRangeCm(Skill, *Npc))) continue;   // 사거리 + 몸 반경 밖
			if (IsBlockedByWall(*Npc)) { Out.bBlockedByWall = true; continue; }
			if (DistSq < BestDistSq) { BestDistSq = DistSq; Best = Npc; }
		}
		if (Best == nullptr)
		{
			// 근접(투사체 속도 0)은 대상이 없어도 카메라 방향으로 허공에 휘두른다(SK2, D-278 — 서버도 대상 0을 헛스윙으로 받음).
			// 원거리(활 기본 공격)는 지금처럼 아무 일도 하지 않는다.
			if (Skill.ProjSpeed > 0.f) return false;
			Out.TargetId = 0;
			Out.Yaw = CamRot.Yaw;
			Out.Point = FVector2D(Self.X, Self.Y);
			Out.bValid = true;
			return true;
		}

		const FVector Dir = Best->GetActorLocation() - Self;
		Out.TargetId = Best->GetObjectInfo().id();
		Out.Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		Out.Point = FVector2D(Best->GetActorLocation().X, Best->GetActorLocation().Y);
		Out.bValid = true;
		return true;
	}

	if (Skill.HitShape == ESkillHitShape::Zone)
	{
		// 크로스헤어가 가리키는 지면 지점. 트레이스가 지면을 못 맞히면(콜리전이 Visibility를 무시하는 바닥 등)
		// 발밑 높이 평면과 카메라 레이의 교점을 쓴다. 평면과도 만나지 않으면(하늘을 볼 때) 정면 사거리 끝으로 한다.
		FVector Target;
		FHitResult Hit;
		const float FeetZ = Self.Z - Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (GetWorld()->LineTraceSingleByChannel(Hit, CamLoc, CamLoc + CamForward * 20000.f, ECC_Visibility, Params))
		{
			Target = Hit.ImpactPoint;
		}
		else if (CamForward.Z < -KINDA_SMALL_NUMBER && CamLoc.Z > FeetZ)
		{
			Target = CamLoc + CamForward * ((FeetZ - CamLoc.Z) / CamForward.Z);
		}
		else
		{
			const FVector Flat = FVector(CamForward.X, CamForward.Y, 0.f).GetSafeNormal();
			Target = Self + Flat * Skill.CastRange;
		}

		// 사거리를 넘으면 사거리 끝으로 제한한다. (서버도 같은 보정을 한다)
		FVector2D Offset(Target.X - Self.X, Target.Y - Self.Y);
		const float Dist = Offset.Size();
		if (Dist > Skill.CastRange && Dist > KINDA_SMALL_NUMBER)
			Offset *= Skill.CastRange / Dist;

		Out.Point = FVector2D(Self.X + Offset.X, Self.Y + Offset.Y);
		Out.Yaw = (Dist > KINDA_SMALL_NUMBER) ? FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X)) : CamRot.Yaw;
		Out.bValid = true;
		return true;
	}

	// 방향 지정(부채꼴/직선 등): 카메라가 바라보는 방향
	Out.Yaw = CamRot.Yaw;
	Out.bValid = true;
	return true;
}

bool UMyCastComponent::IsMoveLocked() const
{
	return GetWorld() != nullptr && GetWorld()->GetTimeSeconds() < MoveLockUntil;
}

bool UMyCastComponent::IsCasting() const
{
	return IsMoveLocked() || (GetWorld() != nullptr && GetWorld()->GetTimeSeconds() < LocalActionUntil);
}

void UMyCastComponent::ShowSkillIndicator(const FSkillTableRow& Skill, const FAimResult& Aim, float FillSec)
{
	AJMMyPlayer* Me = GetMyPlayer();
	UDecalComponent* SkillIndicator = Me->SkillIndicator;
	// 대상 지정(근접·활 기본 공격)과 대상 투사체는 범위가 없으니 표시하지 않는다.
	if (SkillIndicator == nullptr || Skill.TargetingType == ESkillTargetingType::Targeted || Skill.HitShape == ESkillHitShape::Projectile)
	{
		if (FillSec >= 0.f) HideSkillIndicator();
		return;
	}
	if (SkillIndicatorMID == nullptr)
	{
		UMaterialInterface* Mat = Me->SkillIndicatorMaterial.LoadSynchronous();
		if (Mat == nullptr) return;
		SkillIndicator->SetDecalMaterial(Mat);
		SkillIndicatorMID = SkillIndicator->CreateDynamicMaterialInstance();
		if (SkillIndicatorMID == nullptr) return;
	}

	const float FeetZ = Me->GetActorLocation().Z - Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector2D Self(Me->GetActorLocation().X, Me->GetActorLocation().Y);
	const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(Aim.Yaw)), FMath::Sin(FMath::DegreesToRadians(Aim.Yaw)));

	// 모양: 0 = 원·부채꼴(가운데가 시전자 또는 장판 지점), 1 = 직사각형(Pierce·Line — 시전자에서 앞으로 Range, 폭 Width)
	float Shape = 0.f, AngleDeg = 360.f, HalfF = 0.f, HalfS = 0.f, Yaw = Aim.Yaw;
	FVector2D Center = Self;
	if (Skill.HitShape == ESkillHitShape::Zone)
	{
		Center = Aim.Point;
		HalfF = HalfS = Skill.Radius;
		Yaw = 0.f;
	}
	else if (Skill.HitShape == ESkillHitShape::Sector)
	{
		AngleDeg = Skill.Angle;
		HalfF = HalfS = Skill.Radius;
	}
	else
	{
		Shape = 1.f;
		const float Length = FMath::Max(Skill.Range, Skill.CastRange);
		HalfF = Length * 0.5f;
		HalfS = FMath::Max(Skill.Width * 0.5f, 10.f);
		Center = Self + Dir * HalfF;
	}
	if (HalfF <= 0.f) return;

	constexpr float BorderCm = 8.f;
	const float Extent = FMath::Max(HalfF, HalfS) + 20.f;
	// (위아래 투영 깊이, 바닥 두 축) — 깊이를 얕게 해 캐릭터 몸에 덜 묻게. 단 멀리 뻗는 모양(장판 지점·관통 25m)은 비탈에서
	// 발 높이와 지면 차이가 1.2m를 넘으면 잘려 보였다 — 크기에 비례해 깊게(FP1)
	const float Depth = (Skill.HitShape == ESkillHitShape::Sector) ? 120.f
		: (Skill.HitShape == ESkillHitShape::Zone) ? 400.f : FMath::Max(120.f, Extent * 0.25f);
	SkillIndicator->DecalSize = FVector(Depth, Extent, Extent);
	// 깊어진 투영이 나와 범위 안 다른 캐릭터의 몸·장비에 칠해지지 않게 한다. 시전 표시는 한 번만 놓으므로 늘, 조준 중에는 간격을 두고 끈다
	const double DecalNow = GetWorld()->GetTimeSeconds();
	if (FillSec >= 0.f || DecalNow >= NextDecalSweepTime)
	{
		UJMFxManager::StopCharactersReceivingDecals(GetWorld());
		NextDecalSweepTime = DecalNow + DecalSweepIntervalSec;
	}
	SkillIndicator->SetWorldLocation(FVector(Center.X, Center.Y, FeetZ));
	SkillIndicator->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
	SkillIndicatorMID->SetScalarParameterValue(TEXT("CenterX"), Center.X);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("CenterY"), Center.Y);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("Yaw"), Yaw);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("HalfF"), HalfF);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("HalfS"), HalfS);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("Shape"), Shape);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("AngleDeg"), AngleDeg);
	SkillIndicatorMID->SetScalarParameterValue(TEXT("BorderU"), FMath::Min(0.5f, BorderCm / HalfF));
	SkillIndicatorMID->SetScalarParameterValue(TEXT("BorderV"), FMath::Min(0.5f, BorderCm / HalfS));

	if (FillSec >= 0.f)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		IndicatorFillStart = Now;
		IndicatorFillEnd = Now + FMath::Max(FillSec, 0.05f);
		bIndicatorFilling = true;
		SkillIndicatorMID->SetScalarParameterValue(TEXT("Fill"), 0.001f);
	}
	else
	{
		bIndicatorFilling = false;
		SkillIndicatorMID->SetScalarParameterValue(TEXT("Fill"), 0.f);
	}
	SkillIndicator->SetVisibility(true);
}

void UMyCastComponent::HideSkillIndicator()
{
	bIndicatorFilling = false;
	if (UDecalComponent* SkillIndicator = GetMyPlayer()->SkillIndicator) SkillIndicator->SetVisibility(false);
}

void UMyCastComponent::TickSkillIndicator()
{
	const UDecalComponent* SkillIndicator = GetMyPlayer()->SkillIndicator;
	if (SkillIndicator == nullptr || !SkillIndicator->IsVisible()) return;
	if (bIndicatorFilling)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		const float Alpha = static_cast<float>((Now - IndicatorFillStart) / FMath::Max(IndicatorFillEnd - IndicatorFillStart, 0.01));
		if (SkillIndicatorMID) SkillIndicatorMID->SetScalarParameterValue(TEXT("Fill"), FMath::Clamp(Alpha, 0.001f, 1.f));
		if (Now > IndicatorFillEnd + 0.15) HideSkillIndicator();   // 타격 순간 꽉 찬 모습을 잠깐 보여 주고 끈다
	}
	else if (!bAiming)
	{
		HideSkillIndicator();
	}
}

UJMObjectManager* UMyCastComponent::GetObjectManager() const
{
	const UGameInstance* GameInstance = GetMyPlayer()->GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UJMObjectManager>() : nullptr;
}

bool UMyCastComponent::CanCastLocally(int32 SkillId)
{
	if (GetMyPlayer()->bIsDead || GetWorld() == nullptr) return false;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < LocalActionUntil) return false;   // 앞 동작이 끝나지 않았다(서버가 ACTING으로 거부한다)
	if (const double* CooldownEnd = SkillCooldownEnd.Find(SkillId); CooldownEnd && FPlatformTime::Seconds() < *CooldownEnd) return false;
	if (PendingCast.bActive)
	{
		if (Now - PendingCast.StartTime < PendingCastTimeoutSec) return false;
		UE_LOG(LogJMPlayer, Warning, TEXT("[Cast] 응답 없음 seq=%u skill=%d — 대기 해제"), PendingCast.Seq, PendingCast.SkillId);
		PendingCast.bActive = false;
		NoteUnansweredCast();
		++StatCastTimeout;
	}
	return true;
}

void UMyCastComponent::CastSkillSlot(int32 Slot)
{
	AJMMyPlayer* Me = GetMyPlayer();
	const FSkillTableRow* Skill = FindMySkill(Slot);
	UJMDataManager* DataManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const int32 SkillId = DataManager ? DataManager->FindSkillIdBySlot(Me->GetWeaponType(), Slot) : 0;
	if (Skill == nullptr || SkillId == 0)
	{
		EndLocalAim(true);
		return;
	}

	// 로컬 사전 검사(CP1, D-213): 서버가 거부할 것이 분명한 요청은 보내지 않는다. 조준 중이면 조준을 유지한다.
	if (!CanCastLocally(SkillId)) return;

	FAimResult Aim;
	if (!ComputeAim(*Skill, Aim))   // 대상 없음: 조준 중이면 조준을 유지한다.
	{
		if (Aim.bBlockedByWall) ShowBlockedNotice();
		return;
	}

	UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me);
	if (NetManager == nullptr) return;

	const double Now = GetWorld()->GetTimeSeconds();
	const double* PrevCooldown = SkillCooldownEnd.Find(SkillId);

	PendingCast = FPendingCast();
	PendingCast.bActive = true;
	PendingCast.Seq = ++AttackSeq;
	PendingCast.SkillId = SkillId;
	PendingCast.Slot = Slot;
	PendingCast.StartTime = Now;
	PendingCast.PrevCooldownEnd = PrevCooldown ? *PrevCooldown : 0.0;
	PendingCast.PrevLocalActionUntil = LocalActionUntil;
	PendingCast.PrevMoveLockUntil = MoveLockUntil;
	++StatCastSent;

	UMyMoveSyncComponent* MoveSync = Me->MoveSync;

	// 움직이던 중이면 멈춘 자리를 공격보다 먼저 보낸다. 공격이 먼저 닿으면 마지막 전송 뒤에 정상으로 걸은 거리를 서버가 이동 잠금 중 이동으로 보아,
	// 프레임이 느린 PC에서는 거부되고 의심 점수가 쌓인다. 관통 투사체의 끝점(벽)도 묵은 위치로 계산되지 않는다(FP1 D-288).
	// 최소 전송 간격(MoveMinIntervalMs) 안이면 묵은 거리가 짧으므로 보내지 않는다.
	if (Skill->MoveLockMs > 0 && MoveSync->CanSendNow() && Me->GetVelocity().SizeSquared2D() > 1.f)
	{
		if (UCharacterMovementComponent* MoveComp = Me->GetCharacterMovement()) MoveComp->StopMovementImmediately();
		Me->SyncTransformToInfo();
		MoveSync->SendNow();
	}

	NetManager->SendAttack(Slot, Aim.TargetId, Aim.Yaw, Aim.Point.X, Aim.Point.Y, PendingCast.Seq);

	// 여기부터 서버 답을 기다리지 않고 바로 시작한다(CP1, D-212). 서버가 거부하면 RollbackCast가 되돌린다.
	// 실제 판정 방향·피해는 서버가 확정한다.
	Me->SetActorRotation(FRotator(0.f, Aim.Yaw, 0.f));
	Me->LockFacingForSkill(*Skill);

	// 이동 잠금 + 범위 표시(D-199). 동작 시간은 서버와 같은 길이(AnimMs ÷ 재생 배율)로 잰다.
	const float Rate = FMath::Max(Me->GetAttackPlayRate(Skill), 0.01f);
	LocalActionUntil = Now + Skill->AnimMs / 1000.0 / Rate;
	const float LockSec = Skill->MoveLockMs / 1000.f / Rate;
	if (LockSec > 0.f)
	{
		MoveLockUntil = Now + LockSec;
		MoveSync->SetDesiredInput(FVector2D::Zero());
		// 이 프레임에 이미 넣은 이동 입력도 버린다. 남으면 잠금 중에 한 프레임만큼 더 걸어, 프레임이 느린 PC에서는 서버가 잠금 중 이동으로 거부한다.
		Me->ConsumeMovementInputVector();
		if (UCharacterMovementComponent* MoveComp = Me->GetCharacterMovement()) MoveComp->StopMovementImmediately();
		// 몸 방향도 같은 시간 동안 고정한다(잠금이 풀리기 전에 이동 방향으로 몸 전체가 돌지 않게).
		Me->LockFacing(LockSec);
		// 멈춘 자리를 바로 알린다(서버는 잠금 동안 ServerMoveLockSlackMs 분량까지만 받는다).
		Me->SyncTransformToInfo();
		MoveSync->RequestSend();
	}
	// 판정이 나는 순간까지 판정 범위를 바닥에 채워 보여 준다(SK2 데칼).
	ShowSkillIndicator(*Skill, Aim, FMath::Max(Skill->HitDelayMs / 1000.f / Rate, 0.15f));

	// 서버는 CS_ATTACK을 받으며 조준을 해제한다(성공이든 실패든). 끄기를 따로 보내지 않는다.
	EndLocalAim(false);

	// 몽타주·무기 꺼내기
	Me->OnAttack(Skill);
	if (UAnimInstance* AnimInst = Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr)
		PendingCast.Montage = AnimInst->GetCurrentActiveMontage();

	// 이펙트(장판은 내가 조준한 지점 — 서버도 같은 식으로 사거리 보정을 한다)
	if (UJMFxManager* Fx = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMFxManager>() : nullptr)
	{
		PendingCast.Projectile = MakeShared<TWeakObjectPtr<AActor>>();
		Fx->SpawnSkillFx(Me, *Skill, Aim.TargetId, Aim.Yaw, Aim.Point.X, Aim.Point.Y, &PendingCast.FxComp, &PendingCast.FxTimer, PendingCast.Projectile);
	}

	// 쿨타임 표시(길이는 SkillTable 값 = 서버가 적용하는 값)
	if (Skill->CooldownMs > 0)
	{
		if (UJMObjectManager* ObjectManager = GetObjectManager()) ObjectManager->BroadcastCooldown(EJMCooldownEvent::SkillStart, Skill->Slot, Skill->CooldownMs, Skill->CooldownMs);
		NoteSkillCooldown(SkillId, Skill->CooldownMs);
	}

	UE_LOG(LogJMPlayer, Verbose, TEXT("[Cast] 시작 seq=%u slot=%d skill=%d"), PendingCast.Seq, Slot, SkillId);
}

bool UMyCastComponent::ConfirmCast(uint32 Seq, int32 SkillId, float AimX, float AimY)
{
	if (Seq == 0) return false;   // 내가 먼저 시작한 시전이 아니다

	if (!PendingCast.bActive || PendingCast.Seq != Seq)
	{
		// 이미 정리된 시전의 늦은 확정: 다시 재생하지 않는다. 쿨타임은 서버가 받은 것이 맞으므로 그대로 둔다
		UnansweredCasts.RemoveAll([Seq](const FUnansweredCast& Cast) { return Cast.Seq == Seq; });
		return true;
	}

	if (PendingCast.SkillId != SkillId)
	{
		// 서버가 다른 스킬로 확정했다(무기가 서로 달랐던 순간). 먼저 시작한 것을 되돌리고 서버 값으로 재생하게 한다.
		UE_LOG(LogJMPlayer, Warning, TEXT("[Cast] 확정 스킬 불일치 seq=%u local=%d server=%d"), Seq, PendingCast.SkillId, SkillId);
		UndoPendingCast();
		return false;
	}

	// 관통 투사체가 확정보다 먼저 나갔으면(타격 시점이 왕복보다 짧음) 서버 끝점에서 멈추게 한다(FP1).
	if (PendingCast.Projectile.IsValid())
	{
		FVector2D End;
		if (AProjectileFx* Proj = Cast<AProjectileFx>(PendingCast.Projectile->Get()); Proj && GetMyPlayer()->ConsumePierceEnd(End))
			Proj->SetEndPoint(End);
	}

	// 서버가 장판 지점을 다르게 보정했으면 이펙트를 그 자리로 옮긴다.
	if (UFXSystemComponent* FxComp = PendingCast.FxComp.Get())
	{
		const FVector Loc = FxComp->GetComponentLocation();
		if (FVector2D::DistSquared(FVector2D(Loc), FVector2D(AimX, AimY)) > FMath::Square(10.f))
			FxComp->SetWorldLocation(FVector(AimX, AimY, Loc.Z));
	}

	UE_LOG(LogJMPlayer, Verbose, TEXT("[Cast] 확정 seq=%u skill=%d (%.0fms)"), Seq, SkillId, GetWorld() ? (GetWorld()->GetTimeSeconds() - PendingCast.StartTime) * 1000.0 : 0.0);
	PendingCast.bActive = false;
	++StatCastConfirmed;
	return true;
}

void UMyCastComponent::UndoPendingCast()
{
	if (!PendingCast.bActive) return;
	PendingCast.bActive = false;
	AJMMyPlayer* Me = GetMyPlayer();

	// 몽타주: 먼저 재생한 그 몽타주만 멈춘다(그 사이 시작된 피격·사망 몽타주는 건드리지 않는다).
	if (UAnimMontage* Montage = PendingCast.Montage.Get())
	{
		if (UAnimInstance* AnimInst = Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr)
			if (AnimInst->Montage_IsPlaying(Montage)) AnimInst->Montage_Stop(0.1f, Montage);
	}

	// 이펙트
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(PendingCast.FxTimer);
	if (UFXSystemComponent* FxComp = PendingCast.FxComp.Get()) FxComp->DestroyComponent();
	if (PendingCast.Projectile.IsValid())
		if (AActor* Proj = PendingCast.Projectile->Get()) Proj->Destroy();

	// 쿨타임: 시전 전 값으로
	SetSkillCooldownEnd(PendingCast.SkillId, PendingCast.Slot, PendingCast.PrevCooldownEnd);

	// 잠금·방향 고정·범위 표시
	LocalActionUntil = PendingCast.PrevLocalActionUntil;
	MoveLockUntil = PendingCast.PrevMoveLockUntil;
	if (Me->GetWorldTimerManager().IsTimerActive(Me->FacingLockTimer))
	{
		Me->GetWorldTimerManager().ClearTimer(Me->FacingLockTimer);
		Me->UnlockFacing();
	}
	HideSkillIndicator();
}

void UMyCastComponent::SetSkillCooldownEnd(int32 SkillId, int32 Slot, double EndSec)
{
	const double Now = FPlatformTime::Seconds();
	if (EndSec > Now) SkillCooldownEnd.Add(SkillId, EndSec);
	else SkillCooldownEnd.Remove(SkillId);

	// HUD 칸은 무기가 그대로일 때만 고친다(무기를 바꿨으면 그 칸은 이미 다른 스킬이다).
	const AJMMyPlayer* Me = GetMyPlayer();
	UJMDataManager* DataManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillById(SkillId) : nullptr;
	if (Skill == nullptr || Skill->CooldownMs <= 0 || DataManager->FindSkillIdBySlot(Me->GetWeaponType(), Slot) != SkillId) return;
	if (UJMObjectManager* ObjectManager = GetObjectManager())
		ObjectManager->BroadcastCooldown(EJMCooldownEvent::SkillRemain, Skill->Slot, GetSkillCooldownRemainMs(SkillId), Skill->CooldownMs);
}

int32 UMyCastComponent::GetSkillCooldownRemainMs(int32 SkillId) const
{
	const double* End = SkillCooldownEnd.Find(SkillId);
	return End ? FMath::Max(0, FMath::CeilToInt32((*End - FPlatformTime::Seconds()) * 1000.0)) : 0;
}

void UMyCastComponent::NoteUnansweredCast()
{
	const double Now = FPlatformTime::Seconds();
	UnansweredCasts.RemoveAll([Now](const FUnansweredCast& Cast) { return Cast.CooldownEnd <= Now; });
	const double* CooldownEnd = SkillCooldownEnd.Find(PendingCast.SkillId);
	if (CooldownEnd == nullptr || *CooldownEnd <= Now) return;
	UnansweredCasts.Add({ PendingCast.Seq, PendingCast.SkillId, PendingCast.Slot, *CooldownEnd });
}

void UMyCastComponent::ReleaseUnansweredCooldown(const FUnansweredCast& Cast, int32 RemainMs)
{
	const double* CooldownEnd = SkillCooldownEnd.Find(Cast.SkillId);
	if (CooldownEnd == nullptr || *CooldownEnd != Cast.CooldownEnd) return;
	SetSkillCooldownEnd(Cast.SkillId, Cast.Slot, FPlatformTime::Seconds() + RemainMs / 1000.0);
}

void UMyCastComponent::RollbackCast(uint32 Seq, int32 Result, int32 RemainMs)
{
	++StatCastRejected;
	if (Result >= 0 && Result < static_cast<int32>(UE_ARRAY_COUNT(StatCastRejectedBy))) ++StatCastRejectedBy[Result];

	if (!PendingCast.bActive || PendingCast.Seq != Seq)
	{
		UE_LOG(LogJMPlayer, Log, TEXT("[Cast] 거부(이미 정리됨) seq=%u result=%d"), Seq, Result);
		const int32 Index = UnansweredCasts.IndexOfByPredicate([Seq](const FUnansweredCast& Cast) { return Cast.Seq == Seq; });
		if (Index == INDEX_NONE) return;
		ReleaseUnansweredCooldown(UnansweredCasts[Index], Result == Protocol::ATTACK_RESULT_COOLDOWN ? RemainMs : 0);
		UnansweredCasts.RemoveAt(Index);
		return;
	}

	const AJMMyPlayer* Me = GetMyPlayer();
	const int32 SkillId = PendingCast.SkillId;
	const int32 Slot = PendingCast.Slot;
	UE_LOG(LogJMPlayer, Log, TEXT("[Cast] 거부 → 되돌림 seq=%u skill=%d result=%d remain=%dms (%.0fms 뒤)"), Seq, SkillId, Result, RemainMs,
		GetWorld() ? (GetWorld()->GetTimeSeconds() - PendingCast.StartTime) * 1000.0 : 0.0);
	UndoPendingCast();

	// MP 부족(A2.3b, D-254): 되돌리기만 한다(남은 시간 없음). 안내 문구·HUD 표시는 MP HUD 항목에서
	if (Result == Protocol::ATTACK_RESULT_NOT_ENOUGH_MP)
	{
		UE_LOG(LogJMPlayer, Log, TEXT("[Cast] MP 부족 skill=%d mp=%d/%d"), SkillId, Me->GetObjectInfo().stat().mp(), Me->GetObjectInfo().stat().max_mp());
		return;
	}

	// 서버 기준 남은 시간에 로컬 시각을 맞춘다(그 전에는 다시 보내지 않게).
	if (RemainMs <= 0) return;
	if (Result == Protocol::ATTACK_RESULT_ACTING)
	{
		if (GetWorld()) LocalActionUntil = FMath::Max(LocalActionUntil, GetWorld()->GetTimeSeconds() + RemainMs / 1000.0);
	}
	else if (Result == Protocol::ATTACK_RESULT_COOLDOWN)
	{
		SetSkillCooldownEnd(SkillId, Slot, FPlatformTime::Seconds() + RemainMs / 1000.0);
	}
}

void UMyCastComponent::DevAutoAttack(int32 Count, int32 Slot)
{
	DevAutoRemain = FMath::Max(Count, 0);
	DevAutoSlot = Slot;
}

FString UMyCastComponent::DevAttackStats(bool bReset)
{
	FString By;
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(StatCastRejectedBy)); ++Index)
		if (StatCastRejectedBy[Index] > 0) By += FString::Printf(TEXT(" %d=%d"), Index, StatCastRejectedBy[Index]);
	const FString Out = FString::Printf(TEXT("[AttackStats] sent=%d confirmed=%d rejected=%d timeout=%d autoRemain=%d byResult:%s"),
		StatCastSent, StatCastConfirmed, StatCastRejected, StatCastTimeout, DevAutoRemain, By.IsEmpty() ? TEXT(" none") : *By);
	if (bReset)
	{
		StatCastSent = StatCastConfirmed = StatCastRejected = StatCastTimeout = 0;
		for (int32& Value : StatCastRejectedBy) Value = 0;
	}
	return Out;
}

FString UMyCastComponent::DevAimProbe(int32 Slot) const
{
	const FSkillTableRow* Skill = FindMySkill(Slot);
	const UJMObjectManager* ObjectManager = GetObjectManager();
	if (Skill == nullptr || ObjectManager == nullptr) return FString::Printf(TEXT("[AimProbe] slot=%d 스킬 없음"), Slot);

	const FVector Self = GetMyPlayer()->GetActorLocation();
	FString Out = FString::Printf(TEXT("[AimProbe] slot=%d castRange=%.0f"), Slot, Skill->CastRange);
	for (const TPair<int32, TObjectPtr<AJMCharacterBase>>& Pair : ObjectManager->GetObjects())
	{
		const ANpcCharacter* Npc = Cast<ANpcCharacter>(Pair.Value.Get());
		if (Npc == nullptr || Npc->IsDeadActor()) continue;
		const float Dist = FVector::DistXY(Self, Npc->GetActorLocation());
		if (Dist > Skill->CastRange * 1.5f + 500.f) continue;   // 먼 몬스터는 생략
		Out += FString::Printf(TEXT("\n  id=%d tmpl=%d dist=%.1f client=%.0f server=%.0f speed=%.0f"),
			Pair.Key, Npc->GetObjectInfo().template_id(), Dist, AimRangeCm(*Skill, *Npc),
			Skill->CastRange * 1.1f + Npc->GetBodyRadiusCm(), Npc->GetVelocity().Size2D());
	}
	FAimResult Aim;
	const bool bAim = ComputeAim(*Skill, Aim);
	Out += FString::Printf(TEXT("\n  aim=%s target=%d yaw=%.1f"), bAim ? TEXT("ok") : TEXT("none"), Aim.TargetId, Aim.Yaw);
	return Out;
}

void UMyCastComponent::BeginLocalAim(int32 Slot)
{
	AJMMyPlayer* Me = GetMyPlayer();
	if (Me->bIsDead) return;
	UJMDataManager* DataManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = FindMySkill(Slot);
	const int32 SkillId = DataManager ? DataManager->FindSkillIdBySlot(Me->GetWeaponType(), Slot) : 0;
	if (Skill == nullptr || SkillId == 0) return;

	const double Now = FPlatformTime::Seconds();
	if (const double* CooldownEnd = SkillCooldownEnd.Find(SkillId); CooldownEnd && Now < *CooldownEnd) return;

	// 조준 단계가 없는 스킬(AimMaxMs 0)은 바로 시전한다.
	if (Skill->AimMaxMs <= 0)
	{
		EndLocalAim(true);
		CastSkillSlot(Slot);
		return;
	}

	if (Now - LastAimOnTime < AimMinInterval) return;   // 서버가 거부할 빈도

	if (bAiming) EndLocalAim(true);   // 다른 슬롯으로 바꿔 조준

	LastAimOnTime = Now;
	AimStartTime = Now;
	AimMaxMs = Skill->AimMaxMs;
	NextDecalSweepTime = 0.0;   // 조준을 시작한 첫 프레임에 바로 끈다
	bAiming = true;
	AimingSlot = Slot;
	if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me))
		NetManager->SendSkillAim(Slot, true, ++AimSeq);
	Me->SetSkillAiming(SkillId);   // 이동 속도 배율을 바로 적용(서버 예산과 같은 배율)
}

void UMyCastComponent::EndLocalAim(bool bSendOff)
{
	if (!bAiming) return;
	bAiming = false;
	AJMMyPlayer* Me = GetMyPlayer();
	if (bSendOff)
	{
		if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me))
			NetManager->SendSkillAim(AimingSlot, false, ++AimSeq);
	}
	Me->SetSkillAiming(0);
}

void UMyCastComponent::OnServerAimOff(uint32 Seq)
{
	if (bAiming && Seq == AimSeq)
	{
		UE_LOG(LogJMPlayer, Log, TEXT("[SkillAim] 서버 해제(거부·시간 초과) seq=%u"), Seq);
		EndLocalAim(false);
	}
}

void UMyCastComponent::NoteSkillCooldown(int32 SkillId, int32 CooldownMs)
{
	if (CooldownMs > 0)
		SkillCooldownEnd.Add(SkillId, FPlatformTime::Seconds() + CooldownMs / 1000.0);
}

void UMyCastComponent::ResetForRoomChange()
{
	// 응답을 기다리던 시전은 서버가 받지 않은 것이다(받았다면 SC_PLAYER_ATTACK이 먼저 와서 이미 확정됐다): 몽타주·이펙트·쿨타임·잠금을 되돌린다.
	UndoPendingCast();
	for (const FUnansweredCast& Cast : UnansweredCasts) ReleaseUnansweredCooldown(Cast, 0);
	UnansweredCasts.Reset();

	// 조준은 서버가 이미 해제했으므로 끄기 패킷 없이 로컬에서만 끈다.
	EndLocalAim(false);
	HideSkillIndicator();

	// 이동·행동 잠금: 옛 Room에서 걸린 시간은 새 Room에 가져가지 않는다.
	MoveLockUntil = 0.0;
	LocalActionUntil = 0.0;

	// 개발용 자동 공격도 멈춘다.
	DevAutoRemain = 0;
}

void UMyCastComponent::GetTravelState(uint32& OutAttackSeq, uint32& OutAimSeq, TMap<int32, double>& OutSkillCooldownEnd) const
{
	OutAttackSeq = AttackSeq;
	OutAimSeq = AimSeq;
	OutSkillCooldownEnd = SkillCooldownEnd;   // 끝 시각이 FPlatformTime::Seconds 기준이라 레벨이 바뀌어도 그대로 쓸 수 있다
}

void UMyCastComponent::ApplyTravelState(uint32 InAttackSeq, uint32 InAimSeq, const TMap<int32, double>& InSkillCooldownEnd, int32 NumQuickSlots)
{
	// 요청 순번은 서버가 검사하지 않지만, 늦게 온 옛 응답과 겹치지 않게 이어 간다.
	AttackSeq = InAttackSeq;
	AimSeq = InAimSeq;

	// 쿨타임도 서버에서 이어진다. 로컬 판정과 HUD 표시를 남은 시간으로 맞춘다(액티브 칸 = 현재 무기의 스킬 슬롯).
	SkillCooldownEnd = InSkillCooldownEnd;
	const AJMMyPlayer* Me = GetMyPlayer();
	UJMDataManager* DataManager = Me->GetGameInstance() ? Me->GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	UJMObjectManager* ObjectManager = GetObjectManager();
	if (DataManager == nullptr || ObjectManager == nullptr) return;
	const double Now = FPlatformTime::Seconds();
	for (int32 Slot = 1; Slot <= NumQuickSlots; ++Slot)
	{
		const FSkillTableRow* Skill = FindMySkill(Slot);
		const int32 SkillId = DataManager->FindSkillIdBySlot(Me->GetWeaponType(), Slot);
		const double* End = (Skill && SkillId != 0) ? SkillCooldownEnd.Find(SkillId) : nullptr;
		if (End == nullptr || *End <= Now) continue;
		ObjectManager->BroadcastCooldown(EJMCooldownEvent::SkillRemain, Skill->Slot, FMath::CeilToInt32((*End - Now) * 1000.0), Skill->CooldownMs);
	}
}
