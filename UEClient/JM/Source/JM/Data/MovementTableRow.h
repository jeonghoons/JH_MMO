#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MovementTableRow.generated.h"

// Common/DataTable/MovementTable.csv 의 한 행. 컬럼명은 CSV 헤더와 1:1이다. (Docs/Design/DataTables.md "MovementTable")
// RowName = ID 문자열 (플레이어 기본값 = "1001").
USTRUCT(BlueprintType)
struct FMovementTableRow : public FTableRowBase
{
	GENERATED_BODY()

	// 최고 이동 속도는 여기 두지 않는다. 서버 스탯(PlayerStatTable.MoveSpeed, ObjectInfo.stat.move_speed)을 쓴다. (DECISIONS 2026-10-30 S1)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AccelCmSec2 = 2048.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BrakeDecelCmSec2 = 2048.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RotationRateYawDegSec = 500.f;

	// 3인칭 마우스 회전 카메라(검은사막 방식): 카메라 거리, 시작 피치(음수 = 아래로 내려다봄), 피치 제한, 마우스 감도
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraArmLengthCm = 450.f;
	// 마우스 휠 줌: 거리 범위, 휠 한 칸에 바뀌는 거리, 목표 거리로 따라가는 보간 속도(클수록 빠름). 시작 거리는 CameraArmLengthCm
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraZoomMinCm = 250.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraZoomMaxCm = 700.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraZoomStepCm = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraZoomInterpSpeed = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraDefaultPitchDeg = -15.f;
	// 크로스헤어를 화면 중앙에 두고 캐릭터를 화면 아래쪽에 보이게 하기 위해 카메라 피벗을 캐릭터 위로 올린다(검은사막 방식).
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraPivotHeightCm = 150.f;
	// 어깨 너머 시점: 카메라를 캐릭터 오른쪽(+)/왼쪽(-)으로 옮긴다. 0 = 캐릭터 바로 뒤
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraShoulderOffsetCm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraMinPitchDeg = -60.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CameraMaxPitchDeg = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LookSensitivityYaw = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LookSensitivityPitch = 1.f;

	// 이동 동기화(S1): 이동 중 위치 전송 주기, 원격 캐릭터 보간 속도·순간이동 거리·외삽 시간 상한
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MoveSendIntervalMs = 200;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RemoteInterpSpeed = 10.f;
	// 원격 캐릭터가 서버 yaw로 도는 보간 속도(클수록 빠름)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RemoteTurnInterpSpeed = 10.f;
	// 서버 위치와 이 시간만큼의 이동 거리(이동 속도 스탯 기준)보다 멀면 순간이동한다
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 RemoteSnapMs = 1000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 RemoteExtrapolateMaxMs = 300;
	// MC4.1b: 이동 중 속도 방향이 마지막 송신 때보다 이 각도(°)를 넘게 바뀌면 바로 보낸다(0 = 끔)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MoveSendTurnDeg = 0.f;
	// MC4.1b: 원격 캐릭터가 뒤처진 위치를 따라잡는 화면 속도 상한 = 이동 스탯 × 이 배율(0 = 상한 없음, 비례 추적)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RemoteCatchUpSpeedMul = 0.f;

	// 이동 패킷 전송 간격 하한(클라 전용)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MoveMinIntervalMs = 50;

	// 서버 이동 검증 허용치(서버 전용). ...Ms 여유는 이동 속도 스탯으로 그 시간만큼 가는 거리다
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ServerSpeedTolerance = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerMoveBudgetMs = 1000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerMoveSlackMs = 100;
	// 보낸 시각을 인정하는 범위: 막혔다가 늦게 온 만큼, 도착보다 앞선 만큼
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerMaxLateMs = 2000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerMaxEarlyMs = 150;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ServerNavToleranceCm = 50.f;

	// 장비 교체(MC3.2, 서버 전용): 무기 슬롯이 바뀌면 이 시간 동안 행동 잠금, 캐릭터당 장착 요청 최소 간격
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerWeaponSwapLockMs = 1000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerEquipMinIntervalMs = 200;
	// 스킬 조준 켜기 요청 최소 간격(MC4.2d-1). 클라이언트도 이보다 잦은 켜기는 보내지 않는다(서버가 거부)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerAimMinIntervalMs = 200;
	// 이동 잠금(SkillTable.MoveLockMs) 동안 서버가 인정하는 이동 거리 합계(서버 전용, D-199)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ServerMoveLockSlackMs = 240;
	// 이동 높이(SV8, 서버 전용): 서기 높이 = 내비메시 바닥 + ServerStandUpCm(캡슐 반높이), 이동 z가 이 높이에서 ServerHeightToleranceCm 넘게 어긋나면 서버가 바로잡음
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ServerStandUpCm = 96.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ServerHeightToleranceCm = 150.f;

	// 커서 모드 우클릭(UI6, D-274, 클라 전용): 직선 자동 걷기 시간 상한·막힘 판정 시간, 고를 수 있는 대상 최대 거리·커서와의 화면 거리(1080 기준)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 AutoWalkTimeoutMs = 10000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 AutoWalkStuckMs = 1000;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PickMaxDistCm = 3000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PickScreenRadiusPx = 40.f;
	// 대상 지정 스킬의 조준 보조: 크로스헤어 레이에서 이 반경 안의 몬스터를 대상으로 잡는다(클라 전용 — 사거리·대상 검증은 서버)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AimAssistRadiusCm = 80.f;
};