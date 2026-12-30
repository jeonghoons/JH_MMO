#include "Character/JMCharacterBase.h"
#include "JMLog.h"
#include "Game/JMGameInstance.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Data/SkillTableRow.h"
#include "Data/MovementTableRow.h"
#include "Managers/JMDataManager.h"
#include "Network/NetMoveStats.h"
#include "Engine/Engine.h"

AJMCharacterBase::AJMCharacterBase()
{
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	GetCharacterMovement()->bRunPhysicsWithNoController = true;
}

void AJMCharacterBase::PreInitializeComponents()
{
	Super::PreInitializeComponents();

	// 서버에는 캐릭터끼리 몸 충돌이 없다(플레이어·몬스터·마을 NPC 모두 통과, D-376). 서버로 위치를 보내는 것은 내 캐릭터뿐이므로
	// 내 캡슐만 Pawn을 무시해 막힘·밀림(보스 돌진에 2~4m 밀려 서버 위치와 어긋나던 문제)을 없앤다. 몬스터 캡슐은 그대로 둔다(조준 보조 검색이 그 응답을 씀).
	// 스폰 위치 조정(FindTeleportSpot)보다 먼저여야 다른 Pawn이 선 자리에 생성될 때도 서버 좌표에 선다 — BeginPlay는 늦다.
	if (bIsMyPlayer)
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}

void AJMCharacterBase::BeginPlay()
{
	Super::BeginPlay();

	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	if (const FMovementTableRow* Row = DataManager ? DataManager->FindMovementRow(1001) : nullptr)
	{
		RemoteInterpSpeed = Row->RemoteInterpSpeed;
		RemoteSnapSec = Row->RemoteSnapMs / 1000.f;
		RemoteExtrapolateMaxSec = Row->RemoteExtrapolateMaxMs / 1000.f;
		RemoteCatchUpSpeedMul = Row->RemoteCatchUpSpeedMul;
		RemoteTurnInterpSpeed = Row->RemoteTurnInterpSpeed;
	}
}

void AJMCharacterBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 내 캐릭터만 자기 위치를 ObjectInfo에 담아 서버로 보낸다. 원격 캐릭터의 ObjectInfo는 서버 값을 그대로 둔다.
	if (bIsMyPlayer)
		SyncTransformToInfo();

	if (false == bIsMyPlayer && false == bIsDead)
	{
		ApplyNetworkMovement(DeltaTime);
	}
}

void AJMCharacterBase::ApplyNetworkMovement(float DeltaTime)
{
	FVector CurrentLoc = GetActorLocation();
	FRotator CurrentRot = GetActorRotation();

	FRotator TargetRot(0, DestPosition.yaw(), 0);
	SetActorRotation(FMath::RInterpTo(CurrentRot, TargetRot, DeltaTime, RemoteTurnInterpSpeed));

	// 돌진(보스 전투, D-338): 서버는 판정 순간 끝점으로 옮기고 위치를 한 번 보낸다. 그대로 따라가면 8m가 순간이동 거리를 넘어 튀므로 DashMs 동안 곧게 옮긴다
	if (bDashPending && GetWorld() && GetWorld()->GetTimeSeconds() >= DashStartTime)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (!bDashStarted)
		{
			bDashStarted = true;
			DashFrom = CurrentLoc;
		}
		const float Alpha = static_cast<float>(FMath::Clamp((Now - DashStartTime) / FMath::Max(DashEndTime - DashStartTime, 0.01), 0.0, 1.0));
		const FVector2D P = FMath::Lerp(FVector2D(DashFrom.X, DashFrom.Y), DashTo, Alpha);
		// 높이는 지나는 자리의 지면을 따라간다(비탈에서 묻히거나 뜨지 않게). 지면을 못 찾으면 지금 높이 그대로
		const float DashZOffset = GetServerZOffset();
		SetActorLocation(FVector(P.X, P.Y, FindDisplayFeetZ(FVector(P.X, P.Y, CurrentLoc.Z - DashZOffset)) + DashZOffset), false);
		if (Alpha >= 1.f) bDashPending = false;
		return;
	}

	// 원격 플레이어는 이동 중 주기적으로 위치를 보내므로, 다음 패킷이 늦으면 외삽을 멈춘다(속도 0).
	// 몬스터는 서버가 방향이 바뀔 때·멈출 때만 보내고 그 사이는 속도로 외삽하는 방식이라 상한을 두지 않는다.
	if (ObjectInfo.object_type() == Protocol::OBJECT_TYPE_PLAYER &&
		GetWorld() && GetWorld()->GetTimeSeconds() - LastNetUpdateTime > RemoteExtrapolateMaxSec)
	{
		DestPosition.set_v_x(0.f);
		DestPosition.set_v_y(0.f);
		DestPosition.set_v_z(0.f);
	}

	FVector DestPos(DestPosition.x(), DestPosition.y(), DestPosition.z());
	FVector DestVel(DestPosition.v_x(), DestPosition.v_y(), DestPosition.v_z());

	const bool bRemotePlayer = ObjectInfo.object_type() == Protocol::OBJECT_TYPE_PLAYER;
	// 서버 z가 지면인 몬스터는 캡슐 중심 높이로 올려 따라간다. 지면을 따라가면 매 프레임 땅속으로 끌려 내려갔다가
	// 이동 컴포넌트가 다시 밀어 올려, 서 있는 몬스터가 위아래로 떨었다(FP1 측정: 프레임마다 10~20cm 당김, 3~4cm 진동).
	// 발 높이는 서버 z 대신 FindDisplayFeetZ(몬스터는 화면 지면)로 잡고, DestPosition에는 서버 값을 그대로 둔다.
	auto ToDisplay = [this](const FVector& ServerPos)
	{
		return FVector(ServerPos.X, ServerPos.Y, FindDisplayFeetZ(ServerPos) + GetServerZOffset());
	};
	const FVector DisplayPos = ToDisplay(DestPos);
	const float WalkSpeed = GetCharacterMovement() ? GetCharacterMovement()->MaxWalkSpeed : 0.f;
	const float StatSpeed = ObjectInfo.stat().move_speed() > 0.f ? ObjectInfo.stat().move_speed() : WalkSpeed;
	if (FVector::Dist(CurrentLoc, DisplayPos) > StatSpeed * RemoteSnapSec)
	{
		SetActorLocation(DisplayPos);
		if (bRemotePlayer) FNetMoveStats::Get().AddSnap();
	}
	else
	{
		DestPos += DestVel * DeltaTime;
		DestPosition.set_x(DestPos.X);
		DestPosition.set_y(DestPos.Y);
		DestPosition.set_z(DestPos.Z);
		FVector NewLoc = FMath::VInterpTo(CurrentLoc, ToDisplay(DestPos), DeltaTime, RemoteInterpSpeed);
		// 따라잡기 속도 상한(MC4.1b): 비례 추적은 차이가 크면(급회전 직후) 순간 속도가 이동 스탯의 몇 배가 된다.
		// 한 프레임 이동량을 이동 스탯 × 배율로 자른다. 차이가 RemoteSnapSec만큼의 거리를 넘으면 위에서 순간이동한다.
		if (RemoteCatchUpSpeedMul > 0.f && WalkSpeed > 0.f)
			NewLoc = CurrentLoc + (NewLoc - CurrentLoc).GetClampedToMaxSize(WalkSpeed * RemoteCatchUpSpeedMul * DeltaTime);
		SetActorLocation(NewLoc, false);

		// 측정(MC4.1b): 화면 속도 ÷ 이동 스탯
		const float MoveSpeed = GetCharacterMovement() ? GetCharacterMovement()->MaxWalkSpeed : 0.f;
		const float Moved = FVector::Dist2D(CurrentLoc, GetActorLocation());
		if (bRemotePlayer && DeltaTime > 0.f && MoveSpeed > 0.f && Moved > 0.01f)
			FNetMoveStats::Get().AddFrame(Moved / DeltaTime / MoveSpeed);
	}

	if (GetCharacterMovement())
	{
		GetCharacterMovement()->Velocity = DestVel;
	}
}

void AJMCharacterBase::SyncTransformToInfo()
{
	FVector CurrentLoc = GetActorLocation();
	FRotator CurrentRot = GetActorRotation();
	FVector CurrentVel = GetVelocity();

	Protocol::PositionInfo* PosInfo = ObjectInfo.mutable_position();
	
	PosInfo->set_x(CurrentLoc.X);
	PosInfo->set_y(CurrentLoc.Y);
	PosInfo->set_z(CurrentLoc.Z);
	PosInfo->set_yaw(CurrentRot.Yaw);
	PosInfo->set_v_x(CurrentVel.X);
	PosInfo->set_v_y(CurrentVel.Y);
	PosInfo->set_v_z(CurrentVel.Z);
}

void AJMCharacterBase::SetPierceEnd(const FVector2D& End)
{
	bHasPierceEnd = true;
	PierceEnd = End;
	PierceEndTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

bool AJMCharacterBase::ConsumePierceEnd(FVector2D& OutEnd)
{
	if (!bHasPierceEnd) return false;
	bHasPierceEnd = false;
	// 타격 시점(수백 ms) 안에 쓰이지 않은 값은 다른 시전의 것이다(거부·취소된 시전)
	constexpr double MaxAgeSec = 2.0;
	if (GetWorld() && GetWorld()->GetTimeSeconds() - PierceEndTime > MaxAgeSec) return false;
	OutEnd = PierceEnd;
	return true;
}

void AJMCharacterBase::SetDestInfo(const Protocol::PositionInfo& PosInfo)
{
	// 측정(MC4.1b): 패킷이 도착한 순간 화면 위치와 받은 위치의 차이(원격 플레이어만)
	if (!bIsMyPlayer && ObjectInfo.object_type() == Protocol::OBJECT_TYPE_PLAYER)
		FNetMoveStats::Get().AddPacketError(FVector::Dist2D(GetActorLocation(), FVector(PosInfo.x(), PosInfo.y(), PosInfo.z())));

	DestPosition.CopyFrom(PosInfo);
	ObjectInfo.mutable_position()->CopyFrom(PosInfo);
	if (GetWorld()) LastNetUpdateTime = GetWorld()->GetTimeSeconds();
}

void AJMCharacterBase::SetPlayerData(const Protocol::ObjectInfo& ObjInfo)
{
	ObjectInfo = ObjInfo;
	DestPosition.CopyFrom(ObjectInfo.position());
	if (GetWorld()) LastNetUpdateTime = GetWorld()->GetTimeSeconds();

	// 이동 속도의 기준은 서버 스탯(× 조준 배율)이다. 서버도 같은 값으로 내 이동을 검증한다.
	// 늦게 시야에 들어온 캐릭터가 이미 조준 중이면 스폰 정보로 받는다(MC4.2d-1).
	SetSkillAiming(ObjectInfo.aim_skill_id());
}

void AJMCharacterBase::SetSkillAiming(int32 SkillId)
{
	float Mul = 1.f;
	if (SkillId != 0)
	{
		const UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
		const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillById(SkillId) : nullptr;
		if (Skill && Skill->AimMoveSpeedMul > 0.f) Mul = Skill->AimMoveSpeedMul;
	}
	const bool bChanged = (AimSkillId != SkillId);
	AimSkillId = SkillId;
	AimSpeedMul = Mul;
	RefreshMoveSpeed();
	ApplyAimRotationMode(SkillId != 0);

	if (bChanged)
	{
		UE_LOG(LogJMGame, Log, TEXT("[SkillAim] %s id=%d %s skill=%d mul=%.2f"), bIsMyPlayer ? TEXT("Me") : TEXT("Remote"), ObjectInfo.id(),
			SkillId != 0 ? TEXT("ON") : TEXT("OFF"), SkillId, Mul);
		// 화면 임시 표시는 활 조준 애니메이션 확인(MC4.2d-2, FP1 D-289)이 끝나 지웠다 — 로그만 남김
	}
}

void AJMCharacterBase::ApplyAimRotationMode(bool bAim)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (Move == nullptr || !IsLocallyControlled()) return;

	const bool bFacingLocked = GetWorldTimerManager().IsTimerActive(FacingLockTimer);
	if (bAim)
	{
		// 조준 중: 이동 방향 대신 컨트롤러(카메라) 방향으로 RotationRate만큼 돌아 4방향 조준 걷기(옆·뒤 걸음)
		if (!bAimRotationActive)
		{
			bAimSavedOrient = bFacingLocked ? bSavedOrientToMovement : Move->bOrientRotationToMovement;
			bAimRotationActive = true;
		}
		Move->bOrientRotationToMovement = false;
		Move->bUseControllerDesiredRotation = true;
	}
	else if (bAimRotationActive)
	{
		bAimRotationActive = false;
		Move->bUseControllerDesiredRotation = false;
		// 시전 방향 고정(LockFacing) 중이면 고정이 풀릴 때 원래 값으로 돌아가게 한다
		if (bFacingLocked) bSavedOrientToMovement = bAimSavedOrient;
		else Move->bOrientRotationToMovement = bAimSavedOrient;
	}
}

void AJMCharacterBase::RefreshMoveSpeed()
{
	if (ObjectInfo.stat().move_speed() > 0.f && GetCharacterMovement())
		GetCharacterMovement()->MaxWalkSpeed = ObjectInfo.stat().move_speed() * AimSpeedMul;
}

void AJMCharacterBase::OnDamaged(int32_t Damage, int32_t RemainHP)
{
	ObjectInfo.mutable_stat()->set_hp(RemainHP);
	UAnimInstance* AnimInst = GetMesh()->GetAnimInstance();
	// 서버는 피격 경직 동안 새 시전만 막고 이미 시작한 공격의 타격은 그대로 낸다(D-269).
	// 피격 몽타주가 같은 슬롯의 공격 몽타주를 끊으면 "끊긴 공격이 맞는" 모습이 되므로 공격 중에는 피격 동작을 생략한다.
	if (AnimInst && CurrentHitMontage && !IsAttackMontagePlaying())
	{
		AnimInst->Montage_Play(CurrentHitMontage);
		FOnMontageEnded EndDelegate;
		EndDelegate.BindUObject(this, &AJMCharacterBase::OnHitMontageEnded);
		AnimInst->Montage_SetEndDelegate(EndDelegate, CurrentHitMontage);
	}
}

void AJMCharacterBase::BeginDash(const FVector2D& End, float DelaySec, float DurationSec)
{
	if (GetWorld() == nullptr || bIsMyPlayer) return;
	bDashPending = true;
	bDashStarted = false;
	DashStartTime = GetWorld()->GetTimeSeconds() + FMath::Max(DelaySec, 0.f);
	DashEndTime = DashStartTime + FMath::Max(DurationSec, 0.05f);
	DashTo = End;
}

void AJMCharacterBase::CancelAttack()
{
	bDashPending = false;
	if (IsAttackMontagePlaying())
		GetMesh()->GetAnimInstance()->Montage_Stop(0.2f, ActiveAttackMontage.Get());
	if (GetWorldTimerManager().IsTimerActive(FacingLockTimer))
	{
		GetWorldTimerManager().ClearTimer(FacingLockTimer);
		UnlockFacing();
	}
}

void AJMCharacterBase::OnDead()
{
	bIsDead = true;
	bDashPending = false;
	SetSkillAiming(0);
	GetCharacterMovement()->StopMovementImmediately();
	UAnimInstance* AnimInst = GetMesh()->GetAnimInstance();
	if (AnimInst && CurrentDeadMontage)
	{
		bDeadPoseApplied = true;
		const float MontageLength = AnimInst->Montage_Play(CurrentDeadMontage);
		FOnMontageEnded EndDelegate;
		EndDelegate.BindUObject(this, &AJMCharacterBase::OnDeathMontageEnded);
		AnimInst->Montage_SetEndDelegate(EndDelegate, CurrentDeadMontage);

		// 쓰러진 마지막 자세를 유지하기 위해 몽타주의 마지막 프레임에서 일시정지한다.
		// 몽타주 에셋의 "Enable Auto Blend Out"이 켜져 있으면 끝나기 BlendOut 시간 전부터 원래 포즈(A포즈)로 섞여 나가므로
		// 그 직전에 멈출 수밖에 없고, 그러면 쓰러지는 도중 포즈에서 굳는다. 사망 몽타주는 Auto Blend Out을 끄는 것을 권장한다.
		if (MontageLength > 0.f)
		{
			const float BlendOutTime = CurrentDeadMontage->bEnableAutoBlendOut ? CurrentDeadMontage->GetDefaultBlendOutTime() : 0.f;
			const float FreezeDelay = FMath::Max(MontageLength - BlendOutTime - 0.03f, 0.01f);

			TWeakObjectPtr<AJMCharacterBase> WeakThis(this);
			TWeakObjectPtr<UAnimMontage> WeakMontage(CurrentDeadMontage);
			GetWorldTimerManager().SetTimer(DeathFreezeTimer, FTimerDelegate::CreateLambda([WeakThis, WeakMontage]()
				{
					if (!WeakThis.IsValid() || !WeakMontage.IsValid() || !WeakThis->GetMesh()) return;
					if (UAnimInstance* Anim = WeakThis->GetMesh()->GetAnimInstance())
						Anim->Montage_Pause(WeakMontage.Get());
				}), FreezeDelay, false);
		}
	}
}

float AJMCharacterBase::GetDeathFreezePosition() const
{
	if (CurrentDeadMontage == nullptr) return 0.f;
	const float BlendOutTime = CurrentDeadMontage->bEnableAutoBlendOut ? CurrentDeadMontage->GetDefaultBlendOutTime() : 0.f;
	return FMath::Max(CurrentDeadMontage->GetPlayLength() - BlendOutTime - 0.03f, 0.01f);
}

void AJMCharacterBase::EnterDeadPose()
{
	bIsDead = true;
	SetSkillAiming(0);
	if (GetCharacterMovement()) GetCharacterMovement()->StopMovementImmediately();

	UAnimInstance* AnimInst = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInst == nullptr || CurrentDeadMontage == nullptr || bDeadPoseApplied) return;

	// 쓰러지는 과정을 건너뛰고 멈출 위치로 바로 옮겨 일시정지한다.
	bDeadPoseApplied = true;
	AnimInst->Montage_Play(CurrentDeadMontage);
	AnimInst->Montage_SetPosition(CurrentDeadMontage, GetDeathFreezePosition());
	AnimInst->Montage_Pause(CurrentDeadMontage);
}

void AJMCharacterBase::OnRevive(const Protocol::PositionInfo& Pos, int32 Hp)
{
	bIsDead = false;
	bDeadPoseApplied = false;
	GetWorldTimerManager().ClearTimer(DeathFreezeTimer);
	ObjectInfo.mutable_stat()->set_hp(Hp);

	// 멈춰 둔 사망 몽타주를 풀고 짧게 섞어 내보낸다(일시정지 상태에서는 블렌드 아웃이 진행되지 않을 수 있어 먼저 재개).
	UAnimInstance* AnimInst = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInst && CurrentDeadMontage)
	{
		AnimInst->Montage_Resume(CurrentDeadMontage);
		AnimInst->Montage_Stop(0.2f, CurrentDeadMontage);
	}

	// 서버가 정한 부활 위치로 순간이동한다(보간하면 죽은 자리에서 미끄러져 온다).
	TeleportToServerPosition(Pos);
}

void AJMCharacterBase::TeleportToServerPosition(const Protocol::PositionInfo& Pos)
{
	Protocol::PositionInfo Target = Pos;
	Target.set_v_x(0.f); Target.set_v_y(0.f); Target.set_v_z(0.f);
	bDashPending = false;
	DestPosition.CopyFrom(Target);
	ObjectInfo.mutable_position()->CopyFrom(Target);
	if (GetWorld()) LastNetUpdateTime = GetWorld()->GetTimeSeconds();
	SetActorLocation(FVector(Target.x(), Target.y(), Target.z()), false, nullptr, ETeleportType::TeleportPhysics);
	if (GetCharacterMovement()) GetCharacterMovement()->StopMovementImmediately();
}

void AJMCharacterBase::OnAttack(const FSkillTableRow* Skill)
{
	const float PlayRate = GetAttackPlayRate(Skill);

	UAnimMontage* SkillMontage = (Skill && !Skill->Montage.IsNull()) ? Skill->Montage.LoadSynchronous() : nullptr;
	if (SkillMontage == nullptr)
	{
		if (Skill && !Skill->Montage.IsNull())
		{
			UE_LOG(LogJMGame, Warning, TEXT("OnAttack: skill montage load failed (%s)"), *Skill->Montage.ToString());
		}
		PlayAttackAnim(PlayRate);
		return;
	}

	if (UAnimInstance* AnimInst = GetMesh()->GetAnimInstance())
	{
		if (AnimInst->Montage_Play(SkillMontage, PlayRate) > 0.f) ActiveAttackMontage = SkillMontage;
	}
}

bool AJMCharacterBase::IsAttackMontagePlaying() const
{
	UAnimMontage* Montage = ActiveAttackMontage.Get();
	UAnimInstance* AnimInst = (Montage && GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInst == nullptr) return false;
	const FAnimMontageInstance* Inst = AnimInst->GetActiveInstanceForMontage(Montage);
	// 블렌드 아웃 중(동작이 거의 끝남)이면 피격 동작을 허용한다.
	return Inst && Inst->IsPlaying() && !Inst->IsStopped();
}

float AJMCharacterBase::GetAttackPlayRate(const FSkillTableRow* Skill) const
{
	if (Skill && Skill->Slot != 0) return 1.f;

	const float AttackSpeed = ObjectInfo.stat().attack_speed();
	return AttackSpeed > 0.f ? AttackSpeed : 1.f;
}

void AJMCharacterBase::FaceYaw(float Yaw)
{
	// 원격 캐릭터는 매 프레임 DestPosition.yaw로 회전을 맞추므로 그 값도 함께 갱신한다.
	DestPosition.set_yaw(Yaw);
	SetActorRotation(FRotator(0.f, Yaw, 0.f));
}

void AJMCharacterBase::LockFacing(float Seconds)
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (Move == nullptr || Seconds <= 0.f) return;

	// 이미 잠겨 있으면 원래 값을 덮어쓰지 않고 해제 시점만 연장한다.
	if (!GetWorldTimerManager().IsTimerActive(FacingLockTimer))
		bSavedOrientToMovement = Move->bOrientRotationToMovement;

	Move->bOrientRotationToMovement = false;
	GetWorldTimerManager().SetTimer(FacingLockTimer, this, &AJMCharacterBase::UnlockFacing, Seconds, false);
}

void AJMCharacterBase::LockFacingForSkill(const FSkillTableRow& Skill)
{
	// 타격 시점이 지난 뒤에도 잠깐 더 유지해 모션이 끝나기 전에 몸이 돌아가지 않게 한다.
	constexpr float MarginSec = 0.2f;
	LockFacing(Skill.HitDelayMs / 1000.f / GetAttackPlayRate(&Skill) + MarginSec);
}

void AJMCharacterBase::UnlockFacing()
{
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		// 고정 중에 조준을 시작했으면 조준 회전(카메라 방향)을 유지하고, 조준이 끝날 때 bAimSavedOrient로 돌아간다
		if (bAimRotationActive) bAimSavedOrient = bSavedOrientToMovement;
		else Move->bOrientRotationToMovement = bSavedOrientToMovement;
	}
}

void AJMCharacterBase::OnHitMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{

}

void AJMCharacterBase::OnDeathMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
}

void AJMCharacterBase::SetReactionMontages(UAnimMontage* Hit, UAnimMontage* Dead)
{
	CurrentHitMontage = Hit;
	CurrentDeadMontage = Dead;
	// 죽은 채로 시야에 들어온 캐릭터: 몽타주가 로드된 지금 사망 자세를 잡는다.
	if (bIsDead && !bDeadPoseApplied) EnterDeadPose();
}

void AJMCharacterBase::PlayAttackAnim(float PlayRate)
{
	UAnimInstance* AnimInst = GetMesh()->GetAnimInstance();
	if (AnimInst && CurrentAttackMontage)
	{
		if (AnimInst->Montage_Play(CurrentAttackMontage, PlayRate) > 0.f) ActiveAttackMontage = CurrentAttackMontage;
	}
}









