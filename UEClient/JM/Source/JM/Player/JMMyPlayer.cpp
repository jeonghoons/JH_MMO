#include "Player/JMMyPlayer.h"
#include "JMLog.h"
#include "Network/NetMoveStats.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "JMPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Network/JMNetworkManager.h"
#include "Protocol/JMProtocol.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Managers/JMDataManager.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Data/SkillTableRow.h"
#include "Character/NpcCharacter.h"
#include "UI/JMUIManager.h"
#include "UI/WidgetNames.h"
#include "UI/CombatHudWidget.h"
#include "Game/DropItemActor.h"
#include "Managers/JMInventoryManager.h"
#include "Managers/JMObjectManager.h"
#include "Game/ProjectileFx.h"
#include "Managers/JMTradeManager.h"
#include "Managers/JMShopManager.h"
#include "Managers/JMPartyManager.h"
#include "Managers/JMAuctionManager.h"
#include "Managers/JMQuestManager.h"
#include "UI/PlayerMenuWidget.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "TimerManager.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/Components/MyMoveSyncComponent.h"
#include "Player/Components/MyCastComponent.h"
#include "Player/Components/MyInteractionComponent.h"

AJMMyPlayer::AJMMyPlayer()
{
	// 3인칭 마우스 회전 카메라(검은사막 방식): 마우스로 카메라가 캐릭터 주위를 돈다.
	// 수치는 PossessedBy에서 MovementTable 값으로 덮어쓴다. 여기 값은 테이블이 없을 때의 대비용이다.
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 450.0f;
	CameraBoom->TargetOffset = FVector(0.f, 0.f, 150.f);   // 캐릭터를 화면 아래쪽에, 크로스헤어를 중앙에 두기 위해 피벗을 위로 올린다
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// 이동 방향을 바라본다. 공격/조준할 때는 카메라 방향을 보게 한다. (A2.2c)
	GetCharacterMovement()->bOrientRotationToMovement = true;

	bIsMyPlayer = true;

	// 바닥 범위 표시(SK2, D-278): 월드 위치·회전으로 둔다(캐릭터 회전을 따라가지 않음). 아래로 투영(pitch -90).
	SkillIndicator = CreateDefaultSubobject<UDecalComponent>(TEXT("SkillIndicator"));
	SkillIndicator->SetupAttachment(RootComponent);
	SkillIndicator->SetUsingAbsoluteLocation(true);
	SkillIndicator->SetUsingAbsoluteRotation(true);
	SkillIndicator->SetUsingAbsoluteScale(true);
	SkillIndicator->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
	SkillIndicator->SetVisibility(false);
	SkillIndicatorMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/FX/Indicator/M_SkillIndicator.M_SkillIndicator")));

	// 역할별 부품(CC9, D-327)
	MoveSync = CreateDefaultSubobject<UMyMoveSyncComponent>(TEXT("MoveSync"));
	CastComp = CreateDefaultSubobject<UMyCastComponent>(TEXT("Cast"));
	Interaction = CreateDefaultSubobject<UMyInteractionComponent>(TEXT("Interaction"));
}

void AJMMyPlayer::BeginPlay()
{
	Super::BeginPlay();

	// 몸은 이동 방향을 보고, 카메라 방향은 조준 중에만 본다(ApplyAimRotationMode). BP_MyPlayer 기본값에
	// 컨트롤러 회전(desired·pitch·roll)이 켜져 있어 공격의 방향 고정 동안 몸이 마우스를 따라 돌고 위아래로 기울었다(FP1).
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
	if (UCharacterMovementComponent* Move = GetCharacterMovement()) Move->bUseControllerDesiredRotation = false;
}

void AJMMyPlayer::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// 이동/카메라 수치는 코드에 두지 않고 MovementTable(ID 1001 = 플레이어 기본값)에서 읽는다.
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FMovementTableRow* Row = DataManager ? DataManager->FindMovementRow(1001) : nullptr;
	if (Row == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("MyPlayer: MovementTable row 1001 not found; using built-in camera defaults."));
		return;
	}

	CameraBoom->TargetArmLength = Row->CameraArmLengthCm;
	CameraZoomCm = Row->CameraArmLengthCm;
	CameraZoomMinCm = Row->CameraZoomMinCm;
	CameraZoomMaxCm = Row->CameraZoomMaxCm;
	CameraZoomStepCm = Row->CameraZoomStepCm;
	CameraZoomInterpSpeed = Row->CameraZoomInterpSpeed;
	CameraBoom->TargetOffset = FVector(0.f, 0.f, Row->CameraPivotHeightCm);
	CameraBoom->SocketOffset = FVector(0.f, Row->CameraShoulderOffsetCm, 0.f);
	LookSensitivityYaw = Row->LookSensitivityYaw;
	LookSensitivityPitch = Row->LookSensitivityPitch;

	GetCharacterMovement()->RotationRate = FRotator(0.f, Row->RotationRateYawDegSec, 0.f);
	GetCharacterMovement()->MaxAcceleration = Row->AccelCmSec2;
	GetCharacterMovement()->BrakingDecelerationWalking = Row->BrakeDecelCmSec2;

	MoveSync->Configure(*Row);
	CastComp->Configure(*Row);
	Interaction->Configure(*Row);

	// 카메라 피치 제한과 시작 각도 (음수 피치 = 아래로 내려다봄)
	if (APlayerController* PC = Cast<APlayerController>(NewController))
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->ViewPitchMin = Row->CameraMinPitchDeg;
			PC->PlayerCameraManager->ViewPitchMax = Row->CameraMaxPitchDeg;
		}
		PC->SetControlRotation(FRotator(Row->CameraDefaultPitchDeg, GetActorRotation().Yaw, 0.f));

		// 엔진의 ClientRestart가 같은 프레임에 컨트롤 회전을 액터 방향(피치 0)으로 덮어쓰므로 다음 틱에 한 번 더 적용한다.
		const float DefaultPitch = Row->CameraDefaultPitchDeg;
		GetWorldTimerManager().SetTimerForNextTick([this, DefaultPitch]()
		{
			if (APlayerController* P = Cast<APlayerController>(GetController()))
				P->SetControlRotation(FRotator(DefaultPitch, GetActorRotation().Yaw, 0.f));
		});
	}
}


void AJMMyPlayer::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (AJMPlayerController* PC = Cast<AJMPlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Subsystem->ClearAllMappings();
			if (DefaultMappingContext)
			{
				Subsystem->AddMappingContext(DefaultMappingContext, 0);
				UE_LOG(LogJMPlayer, Log, TEXT("PossessedBy: Success InputMapping!"));
			}
		}

	}


	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {

		// Moving
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AJMMyPlayer::Move);
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Completed, this, &AJMMyPlayer::Move);

		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AJMMyPlayer::Look);
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AJMMyPlayer::Look);
		if (AttackAction) EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Started, this, &AJMMyPlayer::OnAttackInput);
		for (int32 Index = 0; Index < QuickSlotActions.Num(); ++Index)
		{
			if (QuickSlotActions[Index]) EnhancedInputComponent->BindAction(QuickSlotActions[Index].Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnQuickSlotInput, Index);
		}
		// 우클릭(IA_CancelAim): 조준 취소 + 커서 모드 상호작용(UI6)
		if (CancelAimAction) EnhancedInputComponent->BindAction(CancelAimAction, ETriggerEvent::Started, this, &AJMMyPlayer::OnRightClickInput);
		if (InventoryAction) EnhancedInputComponent->BindAction(InventoryAction.Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnInventoryInput);
		if (InteractAction) EnhancedInputComponent->BindAction(InteractAction.Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnInteractInput);
		if (PartyAction) EnhancedInputComponent->BindAction(PartyAction.Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnPartyInput);
		if (AuctionAction) EnhancedInputComponent->BindAction(AuctionAction.Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnAuctionInput);
		if (QuestAction) EnhancedInputComponent->BindAction(QuestAction.Get(), ETriggerEvent::Started, this, &AJMMyPlayer::OnQuestInput);
		
	}
}

void AJMMyPlayer::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 카메라 줌은 쓰러진 상태에서도 된다
	CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, CameraZoomCm, DeltaTime, CameraZoomInterpSpeed);

	// F 안내·커서 모양(0.1초마다)·직선 자동 걷기(UMyInteractionComponent). 순서: 상호작용 → 조준 → 이동 송신
	Interaction->TickInteraction(DeltaTime);

	// 스킬 조준(크로스헤어 방향 범위 표시·최대 유지 시간)과 시전 후 범위 채움
	CastComp->TickAim();

	// 사망 중에는 이동을 보내지 않는다(서버도 버린다, D-149). 부활 때 SC_REVIVE의 위치·순번에서 다시 시작한다.
	// 레벨 전환 대기 중에도 보내지 않는다(서버는 로딩 대기 중의 이동을 버린다, DG3c-2).
	if (bIsDead || MoveSync->IsTravelLocked())
	{
		MoveSync->ResetWhileBlocked();
		return;
	}

	// 개발용 자동 공격: 시전할 수 있게 되는 첫 프레임에 누른 것처럼 시전한다(근소한 거부 측정, D-213).
	CastComp->TickDevAutoAttack();

	MoveSync->TickSend(DeltaTime);
}

void AJMMyPlayer::Move(const FInputActionValue& Value)
{
	FVector2D MovementVector = Value.Get<FVector2D>();

	if (bIsDead) return;   // 사망 중 이동 입력 차단(D-149)

	// 방향키를 누르면 자동 걷기를 멈추고 직접 움직인다(UI6). 떼는 입력(0)은 자동 걷기를 건드리지 않는다.
	if (Interaction->IsAutoWalking())
	{
		if (MovementVector.IsNearlyZero()) return;
		Interaction->StopAutoWalk();
	}

	// 공격 중(휘두르기가 끝날 때까지)에는 이동 입력을 받지 않는다(D-199). 키를 계속 누르고 있으면 잠금이 풀리는 틱부터 다시 움직인다.
	if (CastComp->IsMoveLocked())
	{
		MoveSync->SetDesiredInput(FVector2D::Zero());
		return;
	}

	if (GetController() != nullptr)
	{
		// 카메라(컨트롤러) 방향 기준 이동: W = 카메라가 바라보는 쪽, D = 카메라 오른쪽.
		// 둘러보기(Left Alt, UI6) 중에는 누른 순간의 카메라 방향을 기준으로 한다(카메라만 돌고 캐릭터는 하던 방향으로).
		const FRotator Rotation = GetController()->GetControlRotation();
		const FRotator YawRotation(0, bFreeLook ? FreeLookMoveYaw : Rotation.Yaw, 0);

		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		AddMovementInput(ForwardDirection, MovementVector.Y);
		AddMovementInput(RightDirection, MovementVector.X);

		MoveSync->SetDesiredInput(MovementVector);
	}
}

void AJMMyPlayer::Look(const FInputActionValue& Value)
{
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// 커서가 보이는 동안(커서 모드·창 열림, UI6)에는 마우스로 카메라를 돌리지 않는다.
	if (const UJMUIManager* UIManager = GetUIManager(); UIManager && UIManager->IsCursorShown()) return;

	if (GetController() != nullptr)
	{
		AddControllerYawInput(LookAxisVector.X * LookSensitivityYaw);
		AddControllerPitchInput(LookAxisVector.Y * LookSensitivityPitch);
	}
}

void AJMMyPlayer::ZoomCamera(int32 Steps)
{
	if (const UJMUIManager* UIManager = GetUIManager(); UIManager && UIManager->IsCursorShown()) return;
	CameraZoomCm = FMath::Clamp(CameraZoomCm + Steps * CameraZoomStepCm, CameraZoomMinCm, CameraZoomMaxCm);
}

void AJMMyPlayer::ApplyServerCorrection(const Protocol::PositionInfo& ServerPos, uint32 Seq)
{
	const FVector Target(ServerPos.x(), ServerPos.y(), ServerPos.z());
	UE_LOG(LogJMPlayer, Log, TEXT("Move corrected by server: seq=%u, %.0f cm back to (%.0f, %.0f, %.0f)"),
		Seq, FVector::Dist(GetActorLocation(), Target), Target.X, Target.Y, Target.Z);

	SetActorLocation(Target, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		MoveComp->StopMovementImmediately();

	// 보정 위치에서 다시 시작한다는 것을 새 순번과 함께 알린다.
	MoveSync->ResumeWithSeq(Seq);
}

void AJMMyPlayer::OnAttackInput()
{
	if (bIsDead) return;   // 사망 중 공격 입력 차단(D-149, 서버도 거부한다)

	// 커서가 보일 때(커서 모드·창 열림, UI6 D-274) 월드 좌클릭은 공격하지 않는다(창 위 클릭은 UI가 먼저 받아 여기 오지 않음).
	// 스킬 조준 중의 좌클릭 확정은 그대로 받는다(창을 연 채 숫자키로 조준한 경우).
	if (!CastComp->IsAiming())
	{
		if (UJMUIManager* UIManager = GetUIManager(); UIManager && UIManager->IsCursorShown())
		{
			float MouseX = 0.f, MouseY = 0.f;
			const APlayerController* PC = Cast<APlayerController>(GetController());
			if (PC) PC->GetMousePosition(MouseX, MouseY);
			Interaction->HandleCursorClick(false, FVector2D(MouseX, MouseY));
			return;
		}
	}

	Interaction->StopAutoWalk();
	CastComp->CastSkillSlot(CastComp->IsAiming() ? CastComp->GetAimingSlot() : 0);
}

void AJMMyPlayer::OnQuickSlotInput(int32 Index)
{
	if (!QuickSlots.IsValidIndex(Index)) return;
	const FQuickSlot& QuickSlot = QuickSlots[Index];

	switch (QuickSlot.Kind)
	{
	case EQuickSlotKind::Skill:
		// 커서 모드(UI6, D-274)에서 숫자키 = 커서 모드를 끄고 바로 조준한다(열린 창은 그대로). 자동 걷기도 멈춘다.
		if (UJMUIManager* UIManager = GetUIManager()) UIManager->SetCursorMode(false);
		Interaction->StopAutoWalk();
		// 스킬 칸: 조준 진입. 조준 중에 같은 스킬 칸을 다시 누르면 취소한다.
		if (CastComp->IsAiming() && CastComp->GetAimingSlot() == QuickSlot.Value)
		{
			CastComp->EndLocalAim(true);
			return;
		}
		CastComp->BeginLocalAim(QuickSlot.Value);
		break;
	case EQuickSlotKind::Item:
		// 아이템 칸(A3.6): 그 종류를 하나 쓰겠다고 요청한다(서버가 수량이 적은 스택부터 고른다).
		// 검증(보유·HP·재사용 시간·사망)은 서버가 하고 결과는 SC_USE_ITEM·SC_INVENTORY_UPDATE, 거부는 시스템 메시지로 온다.
		if (UJMNetworkManager* NetManager = UJMNetworkManager::Get(this))
		{
			NetManager->SendUseItem(0, QuickSlot.Value);
		}
		break;
	default:
		break;
	}
}

void AJMMyPlayer::RebuildQuickSlots()
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const UJMInventoryManager* Inventory = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMInventoryManager>() : nullptr;
	const EWeaponType WeaponType = GetWeaponType();

	QuickSlots.Reset(QuickSlotActions.Num());
	for (int32 Index = 0; Index < QuickSlotActions.Num(); ++Index)
	{
		const int32 SkillSlot = Index + 1;   // 칸 N = SkillTable 슬롯 N(0은 좌클릭 기본 공격)
		const bool bHasSkill = DataManager && DataManager->FindSkillBySlot(WeaponType, SkillSlot) != nullptr;
		// 스킬이 우선이고, 없으면 서버에 저장된 배치의 아이템 종류(D-154).
		const int32 ItemId = Inventory ? Inventory->GetQuickSlotItem(Index) : 0;
		if (bHasSkill) QuickSlots.Add(FQuickSlot::MakeSkill(SkillSlot));
		else if (ItemId != 0) QuickSlots.Add(FQuickSlot::MakeItem(ItemId));
		else QuickSlots.Add(FQuickSlot());
	}
}

void AJMMyPlayer::OnCancelAimInput()
{
	CastComp->EndLocalAim(true);
}

void AJMMyPlayer::OnRightClickInput()
{
	// 스킬 조준 중의 우클릭 = 조준 취소(D-022) — 커서 상호작용보다 먼저
	if (CastComp->IsAiming())
	{
		OnCancelAimInput();
		return;
	}
	UJMUIManager* UIManager = GetUIManager();
	if (UIManager == nullptr || !UIManager->IsCursorShown()) return;   // 카메라 모드의 우클릭은 아무 일도 하지 않는다
	float MouseX = 0.f, MouseY = 0.f;
	if (const APlayerController* PC = Cast<APlayerController>(GetController())) PC->GetMousePosition(MouseX, MouseY);
	Interaction->HandleCursorClick(true, FVector2D(MouseX, MouseY));
}

void AJMMyPlayer::OnInteractInput()
{
	Interaction->Interact();
}

void AJMMyPlayer::OnPartyInput()
{
	if (UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr)
	{
		UIManager->ToggleWidget(WidgetNames::Party);
	}
}

void AJMMyPlayer::OnQuestInput()
{
	// L 키(Q1, D-265): 받은 퀘스트 목록(보기만). 열려 있으면(대화 모드 포함) 닫는다.
	UJMQuestManager* Quest = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMQuestManager>() : nullptr;
	if (Quest == nullptr) return;
	if (Quest->IsOpen()) { Quest->Close(); return; }
	Quest->OpenLog();
}

void AJMMyPlayer::OnAuctionInput()
{
	UJMAuctionManager* Auction = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMAuctionManager>() : nullptr;
	if (Auction == nullptr) return;
	if (Auction->IsOpen()) { Auction->Close(); return; }
	// 사망 중에는 열지 않는다(서버도 거부). 던전 안인지는 서버가 답한다(거부되면 안내가 뜨고 창이 닫힌다).
	if (bIsDead) return;
	Auction->Open(0);
}

void AJMMyPlayer::OnInventoryInput()
{
	// 창을 여닫기만 한다. 내용은 UJMInventoryManager가 가진 값(서버가 보낸 사본)이라 서버에 묻지 않는다.
	if (UJMUIManager* UIManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMUIManager>() : nullptr)
	{
		UIManager->ToggleWidget(WidgetNames::Inventory);
	}
}

// ---- 시전·조준(UMyCastComponent)으로 넘기는 외부 호출 ----

bool AJMMyPlayer::ConfirmCast(uint32 Seq, int32 SkillId, float AimX, float AimY) { return CastComp->ConfirmCast(Seq, SkillId, AimX, AimY); }
void AJMMyPlayer::RollbackCast(uint32 Seq, int32 Result, int32 RemainMs) { CastComp->RollbackCast(Seq, Result, RemainMs); }
void AJMMyPlayer::OnServerAimOff(uint32 Seq) { CastComp->OnServerAimOff(Seq); }
void AJMMyPlayer::CancelLocalAim() { CastComp->EndLocalAim(true); }
void AJMMyPlayer::NoteSkillCooldown(int32 SkillId, int32 CooldownMs) { CastComp->NoteSkillCooldown(SkillId, CooldownMs); }
int32 AJMMyPlayer::GetSkillCooldownRemainMs(int32 SkillId) const { return CastComp->GetSkillCooldownRemainMs(SkillId); }
void AJMMyPlayer::DevAutoAttack(int32 Count, int32 Slot) { CastComp->DevAutoAttack(Count, Slot); }
FString AJMMyPlayer::DevAttackStats(bool bReset) { return CastComp->DevAttackStats(bReset); }
FString AJMMyPlayer::DevAimProbe(int32 Slot) const { return CastComp->DevAimProbe(Slot); }
void AJMMyPlayer::DevApproachMonster(int32 ObjectId, float DistCm, int32 CastSlot) { Interaction->DevApproachMonster(ObjectId, DistCm, CastSlot); }

void AJMMyPlayer::OnDead()
{
	Interaction->StopAutoWalk();
	Interaction->ClosePlayerMenu();
	CastComp->EndLocalAim(true);   // 서버는 사망 때 이미 해제했다(끄기는 무시됨)
	Super::OnDead();
}

void AJMMyPlayer::OnMyTeleport(const Protocol::PositionInfo& Pos, uint32 Seq)
{
	Interaction->StopAutoWalk();
	TeleportToServerPosition(Pos);
	// 서버가 이동 때 보정 순번을 올렸다. 그 순번으로 도착 위치에서 다시 시작한다고 알린다(OnMyRevive와 같은 절차).
	MoveSync->ResumeWithSeq(Seq);
}

void AJMMyPlayer::ResetForRoomChange()
{
	// 응답을 기다리던 시전·조준·이동 잠금·범위 표시·개발용 자동 공격(UMyCastComponent::ResetForRoomChange)
	CastComp->ResetForRoomChange();

	// 자동 걷기·플레이어 메뉴·상호작용 대상과 안내 문구(UMyInteractionComponent::ResetForRoomChange)
	Interaction->ResetForRoomChange();
}

void AJMMyPlayer::GetTravelState(uint32& OutAttackSeq, uint32& OutAimSeq, TMap<int32, double>& OutSkillCooldownEnd, float& OutCameraZoomCm) const
{
	OutCameraZoomCm = CameraZoomCm;
	CastComp->GetTravelState(OutAttackSeq, OutAimSeq, OutSkillCooldownEnd);
}

void AJMMyPlayer::ApplyTravelState(uint32 InCorrectionSeq, uint32 InAttackSeq, uint32 InAimSeq, const TMap<int32, double>& InSkillCooldownEnd, float InCameraZoomCm)
{
	// 맞춰 둔 카메라 거리로 바로 시작한다(새 레벨에서 기본 거리부터 움직이지 않게)
	if (InCameraZoomCm > 0.f)
	{
		CameraZoomCm = InCameraZoomCm;
		CameraBoom->TargetArmLength = InCameraZoomCm;
	}
	// 서버는 Room 이동 때 보정 순번을 올리기만 하고 0으로 되돌리지 않는다. 새 액터가 0으로 시작하면 이동이 전부 버려진다(OnMyTeleport와 같은 절차).
	MoveSync->ResumeWithSeq(InCorrectionSeq);
	// 요청 순번·쿨타임(로컬 판정과 HUD 표시)
	CastComp->ApplyTravelState(InAttackSeq, InAimSeq, InSkillCooldownEnd, QuickSlots.Num());
}

void AJMMyPlayer::LockForLevelTravel()
{
	MoveSync->SetTravelLocked();
	Interaction->StopAutoWalk();
	MoveSync->SetDesiredInput(FVector2D::Zero());
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->StopMovementImmediately();
	if (APlayerController* PC = Cast<APlayerController>(GetController())) DisableInput(PC);
}

void AJMMyPlayer::OnMyRevive(const Protocol::PositionInfo& Pos, int32 Hp, uint32 Seq)
{
	OnRevive(Pos, Hp);
	// 서버가 부활 때 보정 순번을 올렸다. 그 순번으로 부활 위치에서 다시 시작한다고 알린다(ApplyServerCorrection과 같은 절차).
	MoveSync->ResumeWithSeq(Seq);
}

// ---- 상호작용(UMyInteractionComponent)으로 넘기는 외부 호출 ----

FPickResult AJMMyPlayer::PickAtScreen(const FVector2D& ScreenPos) const { return Interaction->PickAtScreen(ScreenPos); }
void AJMMyPlayer::HandleCursorClick(bool bRightButton, const FVector2D& ScreenPos) { Interaction->HandleCursorClick(bRightButton, ScreenPos); }
void AJMMyPlayer::StopAutoWalk(const TCHAR* Reason) { Interaction->StopAutoWalk(Reason); }
bool AJMMyPlayer::IsAutoWalking() const { return Interaction->IsAutoWalking(); }
FString AJMMyPlayer::DevInteractState() const { return Interaction->DevInteractState(); }

UJMUIManager* AJMMyPlayer::GetUIManager() const
{
	UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UJMUIManager>() : nullptr;
}

void AJMMyPlayer::SetFreeLook(bool bEnable)
{
	if (bFreeLook == bEnable) return;
	bFreeLook = bEnable;
	// 누른 순간의 카메라 방향을 이동 기준으로 고정한다. 떼면 다시 카메라 기준(Move).
	if (bEnable && GetController()) FreeLookMoveYaw = GetController()->GetControlRotation().Yaw;
}
