#include "Character/NpcCharacter.h"
#include "JMLog.h"
#include "Game/GroundTrace.h"
#include "Components/WidgetComponent.h"
#include "UI/HpBarWidget.h"
#include "UI/NameplateComponent.h"
#include "UI/NameplateWidget.h"
#include "UI/UIStyle.h"
#include "Blueprint/UserWidget.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Managers/JMDataManager.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimMontage.h"
#include "Animation/BlendSpace.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"

namespace
{
	// 지면을 다시 찾는 조건: 이만큼 움직였거나, 못 찾은 채 이 시간이 지났을 때(레벨 스트리밍이 늦을 수 있음)
	constexpr float GroundRetraceDistCm = 10.f;
	constexpr double GroundRetrySec = 0.1;
}

ANpcCharacter::ANpcCharacter()
{
    HpBarComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("HpBarComponent"));

    HpBarComponent->SetupAttachment(GetMesh());
    HpBarComponent->SetWidgetSpace(EWidgetSpace::Screen);
    HpBarComponent->SetDrawSize(FVector2D(150.f, 20.f));
    HpBarComponent->SetRelativeLocation(FVector(0.f, 0.f, 100.f));
    // 기본은 숨김 — 나·파티원이 때렸을 때만 보인다(FP1, D-286). 화면 공간 위젯 컴포넌트는 숨긴 채 시작하면 나중에 켜도
    // 화면 층에 붙지 않아, 컴포넌트는 켜 두고 위젯 자체의 표시를 바꾼다(ApplyHpBarVisibility).

	// HP 바와 같은 점에 두고 피벗으로 HP 바(높이 20px) 위에 올린다. 표시는 ApplyHpBarVisibility가 HP 바와 맞춘다
	NameplateComponent = CreateDefaultSubobject<UNameplateComponent>(TEXT("NameplateComponent"));
	NameplateComponent->SetupAttachment(HpBarComponent);
	NameplateComponent->SetPivot(FVector2D(0.5f, 1.6f));
	NameplateComponent->SetWanted(false);
}

void ANpcCharacter::RefreshHpBar()
{
	if (UHpBarWidget* HpWidget = Cast<UHpBarWidget>(HpBarComponent->GetUserWidgetObject()))
		HpWidget->UpdateHp(ObjectInfo.stat().hp(), ObjectInfo.stat().max_hp());
}

void ANpcCharacter::ApplyHpBarVisibility()
{
	// 위젯은 컴포넌트 등록 뒤에 생기므로 생길 때까지 매 Tick 맞춘다.
	// 벽·건물 뒤면 HP 바도 숨는다 — 같은 자리에 붙은 이름표의 가림 검사 결과를 쓴다(D-381)
	if (NameplateComponent) NameplateComponent->SetWanted(bHpBarShown);
	const bool bOccluded = NameplateComponent && NameplateComponent->IsOccluded();
	if (UUserWidget* Widget = HpBarComponent->GetUserWidgetObject())
	{
		const ESlateVisibility Want = (bHpBarShown && !bOccluded) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
		if (Widget->GetVisibility() != Want) Widget->SetVisibility(Want);
	}
	if (NameplateComponent)
	{
		if (!bNameplateLineApplied && !NameplateLine.IsEmpty())
		{
			if (UNameplateWidget* Plate = NameplateComponent->GetPlate())
			{
				Plate->SetupLine(NameplateLine, JMUIStyle::Color(this, JMUIStyle::Token::NameMonster, FLinearColor(0.81f, 0.30f, 0.16f)));
				bNameplateLineApplied = true;
			}
		}
	}
}

void ANpcCharacter::SetHpBarShown(bool bShow)
{
	if (bShow && ObjectInfo.stat().hp() <= 0) bShow = false;   // 죽은 몬스터는 다시 보이지 않는다
	if (bHpBarShown == bShow) return;
	bHpBarShown = bShow;
	if (bShow) RefreshHpBar();
	ApplyHpBarVisibility();
}

void ANpcCharacter::OnHitByAlly()
{
	LastAllyHitTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	// 이 피해로 HP가 가득 찰 수는 없지만, 막 죽었으면 SetHpBarShown이 거른다
	SetHpBarShown(true);
}

void ANpcCharacter::SetTargetIsAlly(bool bAlly)
{
	// 대상이 우리 편에서 다른 사람·없음(복귀)으로 바뀌는 순간 숨긴다. 원래 남을 노리던 몬스터를 내가 때린 경우는 시간으로 숨긴다
	if (bTargetIsAlly && !bAlly) SetHpBarShown(false);
	bTargetIsAlly = bAlly;
}

void ANpcCharacter::SetServerHp(int32 Hp)
{
	Super::SetServerHp(Hp);
	RefreshHpBar();
	// 복귀하며 HP를 다 채웠으면(ReturnMode 1) 숨긴다
	if (Hp >= ObjectInfo.stat().max_hp()) SetHpBarShown(false);
}

void ANpcCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bHpBarShown && !bTargetIsAlly && GetWorld() && GetWorld()->GetTimeSeconds() - LastAllyHitTime > HpBarShowSec)
		SetHpBarShown(false);
	ApplyHpBarVisibility();
}

void ANpcCharacter::SetPlayerData(const Protocol::ObjectInfo& ObjInfo)
{
	Super::SetPlayerData(ObjInfo);

	if (!bAppearanceApplied)
	{
		bAppearanceApplied = true;
		ApplyMonsterAppearance(ObjInfo.template_id());
		FirstSeenLocation = FVector(ObjInfo.position().x(), ObjInfo.position().y(), ObjInfo.position().z());
		// 스폰 위치는 서버 z(지면)라 크기를 입힌 뒤 화면 지면에 맞춰 캡슐 중심 높이로 올린다
		SetActorLocation(FVector(FirstSeenLocation.X, FirstSeenLocation.Y, FindDisplayFeetZ(FirstSeenLocation) + GetServerZOffset()));
	}

    if (UHpBarWidget* HpWidget = Cast<UHpBarWidget>(HpBarComponent->GetUserWidgetObject()))
    {
        HpWidget->UpdateHp(ObjectInfo.stat().hp(), ObjectInfo.stat().max_hp());
    }
}

void ANpcCharacter::ApplyMonsterAppearance(int32 TemplateId)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FMonsterTableRow* Row = DataManager ? DataManager->FindMonster(TemplateId) : nullptr;
	if (Row == nullptr)
	{
		// 행이 없으면 BP_Npc의 기본 메시·크기 그대로 보인다(서버 MonsterTable과 DT_MonsterTable이 어긋난 경우).
		UE_LOG(LogJMGame, Warning, TEXT("NpcCharacter: MonsterTable has no row %d - default appearance"), TemplateId);
		return;
	}
	// 외형 로드가 실패해 아래에서 일찍 끝나도 조준 기준은 서버와 같은 값을 쓴다(GP6, D-347)
	BodyRadiusCm = static_cast<float>(Row->BodyRadiusCm);
	// 이름표 글도 외형 로드와 관계없이 정한다(UI12, D-379)
	NameplateLine = FString::Printf(TEXT("Lv.%d %s"), Row->Level, *Row->DisplayName);

	// 스킨: 메시를 바꾼다. 방 입장 전에 UJMDataManager::PreloadGameAssets가 미리 로드해 둔다.
	// AnimClass가 비면 BP_Npc와 같은 스켈레톤의 스킨이라 BP_Npc의 AnimBP·몽타주를 그대로 쓴다(Rampage 계열).
	// AnimClass가 있으면 뼈대가 다른 몬스터(GP1, D-344): 공용 템플릿 AnimBP + 이 종류의 이동 블렌드스페이스·피격·사망 몽타주.
	USkeletalMesh* SkinMesh = Row->Mesh.LoadSynchronous();
	UClass* AnimClass = Row->AnimClass.IsNull() ? nullptr : Row->AnimClass.LoadSynchronous();
	if (!Row->AnimClass.IsNull() && (AnimClass == nullptr || SkinMesh == nullptr))
	{
		// 메시와 애님 클래스는 같은 뼈대 짝이라 하나만 바꾸면 섞인다 — 둘 다 못 바꾸면 기본 외형을 유지한다(Astra 검토 2026-12-15)
		UE_LOG(LogJMGame, Error, TEXT("NpcCharacter: MonsterTable %d load failed (Mesh %s, AnimClass %s) - default appearance"),
			TemplateId, *Row->Mesh.ToString(), *Row->AnimClass.ToString());
		return;
	}

	if (AnimClass)
	{
		// 블렌드스페이스를 먼저 넣어야 새 애님 인스턴스가 초기화 때 읽는다(UMonsterAnimInstance::NativeInitializeAnimation).
		LocomotionBlendSpace = Row->Locomotion.LoadSynchronous();
		// 애님 클래스만 먼저 바꿔 두고 메시 교체가 인스턴스를 한 번만(새 메시로) 만들게 한다 — SetAnimInstanceClass를 먼저 부르면
		// 옛 메시(Rampage 뼈대)로 한 번 초기화된다(Astra 검토 2026-12-15).
		if (GetMesh()->GetSkeletalMeshAsset() != SkinMesh)
		{
			GetMesh()->AnimClass = AnimClass;
			GetMesh()->SetSkeletalMeshAsset(SkinMesh);
		}
		else if (GetMesh()->GetAnimClass() != AnimClass)
		{
			GetMesh()->SetAnimInstanceClass(AnimClass);
		}
		// BP_Npc의 기본 몽타주(Rampage 뼈대)는 이 뼈대에서 재생되지 않으므로, 행에 없으면 nullptr로 둔다(재생 안 함)
		SetReactionMontages(Row->HitMontage.LoadSynchronous(), Row->DeathMontage.LoadSynchronous());
		CurrentAttackMontage = nullptr;   // 공격은 SkillTable.Montage(몬스터 스킬마다 지정)

		// VARCO 메시(원점 = 발바닥): BP_Npc의 캡슐(Rampage 키)·메시 높이 대신 메시 키에 맞춘다.
		// 캡슐 반경 = 서버 판정 반경, 반높이 = 메시 키의 절반(반경보다 작으면 반경), 메시는 캡슐 바닥에 발을 두고, HP바는 머리 위.
		// 서버 z는 지면이라 GetServerZOffset(= 캡슐 반높이 × 배율)만큼 올려 세운다.
		const FBoxSphereBounds Bounds = SkinMesh->GetBounds();
		const float MeshHeight = Bounds.Origin.Z + Bounds.BoxExtent.Z;
		UCapsuleComponent* Capsule = GetCapsuleComponent();
		// 반경은 배율을 곱하기 전 값으로 넣는다(액터 배율이 곱해져 BodyRadiusCm가 됨)
		const float Scale = Row->Scale > 0.f ? Row->Scale : 1.f;
		const float Radius = Row->BodyRadiusCm > 0 ? Row->BodyRadiusCm / Scale : Capsule->GetUnscaledCapsuleRadius();
		const float HalfHeight = FMath::Max(MeshHeight * 0.5f, Radius);
		Capsule->SetCapsuleSize(Radius, HalfHeight);
		GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeight));
		HpBarComponent->SetRelativeLocation(FVector(0.f, 0.f, MeshHeight + 25.f));
	}
	else if (SkinMesh && GetMesh()->GetSkeletalMeshAsset() != SkinMesh)
	{
		GetMesh()->SetSkeletalMeshAsset(SkinMesh);
	}

	// 손에 든 무기: 메시의 WeaponSocket에 쥔 위치·배율이 들어 있어 그대로 붙인다(배율은 액터 배율을 따라감)
	if (UStaticMesh* Weapon = Row->WeaponMesh.LoadSynchronous())
	{
		static const FName WeaponSocketName(TEXT("WeaponSocket"));
		if (!GetMesh()->DoesSocketExist(WeaponSocketName))
		{
			UE_LOG(LogJMGame, Warning, TEXT("NpcCharacter: %d mesh has no WeaponSocket - weapon not attached"), TemplateId);
		}
		else
		{
			WeaponComponent = NewObject<UStaticMeshComponent>(this, TEXT("Weapon"));
			WeaponComponent->SetStaticMesh(Weapon);
			WeaponComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WeaponComponent->SetGenerateOverlapEvents(false);
			WeaponComponent->SetupAttachment(GetMesh(), WeaponSocketName);
			WeaponComponent->RegisterComponent();
		}
	}

	// 크기: 액터 전체에 곱한다(캡슐·메시·HP 막대 위치가 함께 변한다). 서버 판정은 같은 행의 BodyRadiusCm를 쓴다.
	if (Row->Scale > 0.f && !FMath::IsNearlyEqual(Row->Scale, 1.f))
		SetActorScale3D(FVector(Row->Scale));
}

float ANpcCharacter::GetServerZOffset() const
{
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	return Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f;
}

float ANpcCharacter::FindDisplayFeetZ(const FVector& At)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const bool bMoved = FVector::DistSquared2D(At, GroundTraceAt) > FMath::Square(GroundRetraceDistCm);
	if (bMoved || (!bGroundFound && Now - GroundTraceTime >= GroundRetrySec))
	{
		GroundTraceAt = At;
		GroundTraceTime = Now;
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		FHitResult Hit;
		// 걸을 수 없는 면(바위 옆면 등)과 벽 속에서 시작한 결과는 쓰지 않는다
		bGroundFound = JMGround::Trace(this, At, Hit) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z >= (Move ? Move->GetWalkableFloorZ() : 0.7f);
		if (bGroundFound)
		{
			GroundPoint = Hit.ImpactPoint;
			GroundNormal = Hit.ImpactNormal;
		}
	}
	if (!bGroundFound) return At.Z;

	// 이동 컴포넌트가 캡슐을 세우는 높이와 같아야 서로 당겨 떨지 않는다: 바닥에서 MIN·MAX_FLOOR_DIST의 가운데만큼 띄우고,
	// 비탈에서는 둥근 캡슐 바닥이 먼저 닿는 만큼(반경 × (1/cos − 1)) 더 올린다.
	const float FloorGap = (UCharacterMovementComponent::MIN_FLOOR_DIST + UCharacterMovementComponent::MAX_FLOOR_DIST) * 0.5f;
	const float SlopeLift = GetCapsuleComponent()->GetScaledCapsuleRadius() * (1.f / GroundNormal.Z - 1.f);
	const float PlaneZ = GroundPoint.Z - (GroundNormal.X * (At.X - GroundPoint.X) + GroundNormal.Y * (At.Y - GroundPoint.Y)) / GroundNormal.Z;
	return PlaneZ + FloorGap + SlopeLift;
}

void ANpcCharacter::OnDamaged(int damage, int remainHp)
{
	Super::OnDamaged(damage, remainHp);

    if (UHpBarWidget* HpWidget = Cast<UHpBarWidget>(HpBarComponent->GetUserWidgetObject()))
    {
        HpWidget->UpdateHp(ObjectInfo.stat().hp(), ObjectInfo.stat().max_hp());
    }
}

void ANpcCharacter::OnDead()
{
	Super::OnDead();

	// 시체는 HP바를 숨기고 다른 캐릭터(Pawn)를 막지 않게 한다. 실제 제거는 서버의 SC_REMOVE_OBJECT로 이뤄진다.
	// 캡슐 충돌을 통째로 끄면 바닥 감지가 사라져 땅속으로 꺼지므로, Pawn 채널만 무시하고 월드 충돌은 유지한다.
	SetHpBarShown(false);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
}
