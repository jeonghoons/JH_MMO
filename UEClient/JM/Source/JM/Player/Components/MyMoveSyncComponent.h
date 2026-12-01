#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MyMoveSyncComponent.generated.h"

class AJMMyPlayer;
struct FMovementTableRow;

// 내 이동 패킷 송신과 서버 보정 순번(S1, CC9 D-327). AJMMyPlayer가 만들고, Tick은 켜지 않고 AJMMyPlayer::Tick이 TickSend를 부른다.
// 이동 입력(DesiredInput)도 여기 둔다 — 방향키·자동 걷기·시전 잠금이 쓰고, 송신은 입력이 바뀔 때 바로 보낸다.
UCLASS(ClassGroup = (JM))
class JM_API UMyMoveSyncComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UMyMoveSyncComponent();

	// MovementTable 값(AJMMyPlayer::PossessedBy)
	void Configure(const FMovementTableRow& Row);

	// 이동 송신(S1): 움직이는 동안만 MoveSendInterval마다 보내고, 입력이 바뀌거나 멈추면 한 번 더 보낸다.
	// 서버가 MoveMinInterval보다 잦은 패킷을 버리므로 그 안에 생긴 전송은 미뤘다가 보낸다.
	void TickSend(float DeltaTime);
	// 사망·레벨 전환 대기 중에는 보내지 않는다(서버도 버린다). 그동안의 입력·송신 상태를 비운다.
	void ResetWhileBlocked();

	// 서버가 준 보정 순번(보정·부활·순간이동·Room 이동)으로 지금 위치에서 다시 시작한다고 알린다(다음 틱에 보냄).
	void ResumeWithSeq(uint32 Seq);
	// 다음 틱에 지금 위치를 보낸다(멈춘 자리 알리기 등).
	void RequestSend() { bMoveSendPending = true; }
	// 서버의 최소 간격을 지켜 지금 바로 보낼 수 있는가 / 지금 위치를 바로 보낸다(관통 투사체 직전, FP1 D-288).
	bool CanSendNow() const { return TimeSinceMoveSend >= MoveMinInterval; }
	void SendNow();

	// 이동 입력(방향키·자동 걷기). 0 = 멈춤
	FVector2D GetDesiredInput() const { return DesiredInput; }
	void SetDesiredInput(const FVector2D& Input) { DesiredInput = Input; }

	// 레벨 전환 대기(LockForLevelTravel): 이동 패킷을 보내지 않는다. 되돌리지 않는다(액터가 곧 사라짐).
	void SetTravelLocked() { bTravelLocked = true; }
	bool IsTravelLocked() const { return bTravelLocked; }

private:
	AJMMyPlayer* GetMyPlayer() const;

	float MoveSendInterval = 0.2f;
	float MoveMinInterval = 0.05f;
	float MovePacketSendTimer = 0.f;
	float TimeSinceMoveSend = 1.f;
	bool bMoveSendPending = false;
	bool bWasMoving = false;
	// 속도 방향 변화로 보내기(MC4.1b): 마지막으로 보낸 속도 방향, 기준 각도의 cos(MoveSendTurnDeg 0이면 끔)
	FVector2D LastSentVelDir = FVector2D::ZeroVector;
	float MoveSendTurnCos = -2.f;
	// 스킬 조준 중 제자리에서 카메라로 몸을 돌리면 방향만 바뀌어도 보낸다(MC4.2d-2 — 원격도 같은 방향을 봄). 기준 = MoveSendTurnDeg
	float MoveSendTurnDegValue = 0.f;
	float LastSentYaw = 0.f;
	uint32 CorrectionSeq = 0;
	bool bTravelLocked = false;

	FVector2D DesiredInput = FVector2D::ZeroVector;
	FVector2D LastDesiredInput = FVector2D::ZeroVector;
};
