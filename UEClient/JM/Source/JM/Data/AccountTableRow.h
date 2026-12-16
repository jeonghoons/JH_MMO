#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "AccountTableRow.generated.h"

// Common/DataTable/AccountTable.csv 의 한 행(행 하나, RowName 1001). 서버와 같은 표를 읽는다(SV1, D-372).
// 클라이언트는 입력칸 글자 수 상한과 가입 전 규칙 검사에만 쓴다 — 판정(입력 규칙·실패 잠금)은 서버가 한다.
// 아이디: 영문·숫자·밑줄, 비밀번호: 출력 가능한 ASCII(공백 포함). 길이는 글자 수(= ASCII 바이트 수).
USTRUCT(BlueprintType)
struct FAccountTableRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 IdMinLen = 4;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 IdMaxLen = 16;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PwMinLen = 4;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PwMaxLen = 20;
	// 연속으로 비밀번호를 이만큼 틀리면 LoginLockSec초 동안 잠긴다(서버 전용 — 클라이언트는 읽지 않음)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LoginFailLimit = 5;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LoginLockSec = 30;
};
