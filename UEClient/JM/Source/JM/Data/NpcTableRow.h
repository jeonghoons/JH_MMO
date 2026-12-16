#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "NpcTableRow.generated.h"

// Common/DataTable/NpcTable.csv 의 한 행. 컬럼명은 CSV 헤더와 1:1이다. RowName = NPC 종류 ID(1001~) = ObjectInfo.template_id.
// 이름·상점·경매·체형·장착 외형은 서버가 권위를 갖고 ObjectInfo로 보낸다(클라이언트는 임포트만 한다).
// 클라이언트가 쓰는 것은 외형 열(Mesh, IdleAnim)과, 의뢰 NPC가 시야 밖일 때 퀘스트 안내("○○에게 돌아가세요.")의 DisplayName이다.
// 보이는 NPC의 이름은 서버가 보낸 ObjectInfo.name이 우선한다 (GP5, D-351, UI11 U6).
USTRUCT(BlueprintType)
struct FNpcTableRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ShopId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Auction = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Body;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Head = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Top = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Bottom = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Gloves = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Boots = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Weapon = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Offhand = 0;

	// 통짜 외형(VARCO 캐릭터 + 사람형 리그). 비면 서버가 보낸 체형·장착 외형(모듈 부위)을 그대로 입힌다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> Mesh;
	// Mesh의 뼈대로 리타깃한 대기 동작. 반복 재생만 한다(NPC는 움직이지 않음)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequence> IdleAnim;
};
