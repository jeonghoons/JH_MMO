#include "Player/Components/MyMoveSyncComponent.h"
#include "Player/JMMyPlayer.h"
#include "Data/MovementTableRow.h"
#include "Network/JMNetworkManager.h"
#include "Network/NetMoveStats.h"
#include "Protocol/JMProtocol.h"

UMyMoveSyncComponent::UMyMoveSyncComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // AJMMyPlayer::Tick이 순서대로 부른다
}

AJMMyPlayer* UMyMoveSyncComponent::GetMyPlayer() const
{
	return CastChecked<AJMMyPlayer>(GetOwner());
}

void UMyMoveSyncComponent::Configure(const FMovementTableRow& Row)
{
	MoveSendInterval = Row.MoveSendIntervalMs / 1000.f;
	MoveMinInterval = Row.MoveMinIntervalMs / 1000.f;
	MoveSendTurnCos = Row.MoveSendTurnDeg > 0.f ? FMath::Cos(FMath::DegreesToRadians(Row.MoveSendTurnDeg)) : -2.f;
	MoveSendTurnDegValue = Row.MoveSendTurnDeg;
}

void UMyMoveSyncComponent::ResetWhileBlocked()
{
	DesiredInput = FVector2D::Zero();
	LastDesiredInput = DesiredInput;
	bMoveSendPending = false;
	bWasMoving = false;
}

void UMyMoveSyncComponent::ResumeWithSeq(uint32 Seq)
{
	CorrectionSeq = Seq;
	GetMyPlayer()->SyncTransformToInfo();
	bMoveSendPending = true;
}

bool UMyMoveSyncComponent::CanSendNow() const
{
	return GetWorld()->GetTimeSeconds() - LastMoveSendTime >= MoveMinInterval;
}

void UMyMoveSyncComponent::SendNow()
{
	AJMMyPlayer* Me = GetMyPlayer();
	UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me);
	if (NetManager == nullptr) return;
	NetManager->SendMove(Me->ObjectInfo.position(), CorrectionSeq);
	FNetMoveStats::Get().AddSend();
	MovePacketSendTimer = MoveSendInterval;
	LastMoveSendTime = GetWorld()->GetTimeSeconds();
}

void UMyMoveSyncComponent::TickSend(float DeltaTime)
{
	AJMMyPlayer* Me = GetMyPlayer();
	UJMNetworkManager* NetManager = UJMNetworkManager::Get(Me);
	if (NetManager == nullptr) return;

	// 입력이 바뀌면(멈춤 포함) 바로 보낸다.
	if (LastDesiredInput != DesiredInput)
	{
		bMoveSendPending = true;
		LastDesiredInput = DesiredInput;
	}

	if (DesiredInput == FVector2D::Zero())
		Me->ObjectInfo.mutable_position()->set_state(Protocol::MOVE_STATE_IDLE);
	else
		Me->ObjectInfo.mutable_position()->set_state(Protocol::MOVE_STATE_RUN);

	// 입력을 놓아도 감속하며 조금 더 미끄러진다. 완전히 멈춘 순간의 위치를 한 번 더 보내 서버 위치를 맞춘다.
	const bool bMoving = DesiredInput != FVector2D::Zero() || Me->GetVelocity().SizeSquared2D() > 1.f;
	if (bWasMoving && !bMoving) bMoveSendPending = true;

	// 속도 방향이 마지막 송신 때보다 MoveSendTurnDeg 넘게 바뀌면 바로 보낸다(가속 중 회전·마우스로 시점을 돌리며 이동). 원격 외삽 오차를 줄인다(MC4.1b).
	const FVector2D VelDir = FVector2D(Me->GetVelocity()).GetSafeNormal();
	if (bMoving && !VelDir.IsZero() && !LastSentVelDir.IsZero() && FVector2D::DotProduct(VelDir, LastSentVelDir) < MoveSendTurnCos)
		bMoveSendPending = true;
	// 조준 중 제자리 회전(카메라 방향)도 원격에 보이도록 방향이 MoveSendTurnDeg 넘게 바뀌면 보낸다(MC4.2d-2)
	if (!bMoving && Me->IsSkillAiming() && MoveSendTurnDegValue > 0.f &&
		FMath::Abs(FMath::FindDeltaAngleDegrees(LastSentYaw, Me->GetActorRotation().Yaw)) > MoveSendTurnDegValue)
		bMoveSendPending = true;
	bWasMoving = bMoving;

	MovePacketSendTimer -= DeltaTime;

	// 정지 중에는 보내지 않는다. 패킷이 몰리지 않게 MoveMinInterval 안의 전송은 다음 틱으로 미룬다.
	const bool bPeriodic = bMoving && MovePacketSendTimer <= 0.f;
	if ((bMoveSendPending || bPeriodic) && CanSendNow())
	{
		NetManager->SendMove(Me->ObjectInfo.position(), CorrectionSeq);
		FNetMoveStats::Get().AddSend();
		MovePacketSendTimer = MoveSendInterval;
		LastMoveSendTime = GetWorld()->GetTimeSeconds();
		bMoveSendPending = false;
		LastSentVelDir = VelDir;
		LastSentYaw = Me->GetActorRotation().Yaw;
	}
}
