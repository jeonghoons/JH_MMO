#include "Player/TestPlayer.h"
#include "JMLog.h"
#include "Character/EquipmentAppearance.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Animation/AnimMontage.h"
#include "Character/EquipmentComponent.h"
#include "Managers/JMDataManager.h"
#include "Data/SkillTableRow.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Engine/StaticMesh.h"
#include "Game/FxSpawn.h"
#include "Particles/ParticleSystemComponent.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Character/NpcCharacter.h"
#include "UnrealClient.h"
#include "Data/MonsterTableRow.h"
#include "Game/JMGameInstance.h"
#include "Protocol/JMProtocol.h"
#include "Managers/JMFxManager.h"
#include "Game/TelegraphDecal.h"
#include "UI/JMUIManager.h"
#include "UI/WidgetNames.h"
#include "DrawDebugHelpers.h"

ATestPlayer::ATestPlayer()
{
	// 카메라 구성은 AJMMyPlayer와 같다. 수치는 PossessedBy에서 MovementTable 1001로 덮어쓴다.
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 450.0f;
	CameraBoom->TargetOffset = FVector(0.f, 0.f, 150.f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	GetCharacterMovement()->bOrientRotationToMovement = true;

	// UJMAnimInstance가 내 캐릭터로 보고 실제 속도·가속도로 이동 애니메이션을 고른다. 원격 보간(ApplyNetworkMovement)도 꺼진다.
	bIsMyPlayer = true;
	TestItems.Init(0, EQUIP_SLOT_COUNT);
}

void ATestPlayer::BeginPlay()
{
	Super::BeginPlay();

	// 서버 ObjectInfo 대신 테스트 값을 넣고 실제 게임과 같은 외형 경로(RefreshEquipment → UEquipmentComponent)를 탄다.
	ObjectInfo.set_object_type(Protocol::OBJECT_TYPE_PLAYER);
	ObjectInfo.set_player_type(static_cast<Protocol::PlayerType>(TestPlayerType));
	ObjectInfo.clear_equip_items();
	for (int32 i = 0; i < EQUIP_SLOT_COUNT; ++i)
		ObjectInfo.add_equip_items(TestItems.IsValidIndex(i) ? TestItems[i] : 0);
	// 최고 속도는 BP의 MaxWalkSpeed(테스트 전용). 조준 배율(SkillTable.AimMoveSpeedMul)이 이 값에 곱해지도록 스탯에 넣는다.
	ObjectInfo.mutable_stat()->set_move_speed(GetCharacterMovement()->MaxWalkSpeed);
	RefreshEquipment();

	// 자동 확인 스크립트: 항목마다 타이머를 건다
	// BP 값이 비어 있으면 Saved/TestAuto.txt를 읽는다(에셋을 건드리지 않고 도구가 장면을 바꿔 가며 찍을 수 있게)
	FString Script = AutoScript;
	if (Script.IsEmpty())
		FFileHelper::LoadFileToString(Script, *(FPaths::ProjectSavedDir() / TEXT("TestAuto.txt")));
	Script.ReplaceInline(TEXT("\r"), TEXT(""));
	Script.ReplaceInline(TEXT("\n"), TEXT(";"));
	TArray<FString> Entries;
	Script.ParseIntoArray(Entries, TEXT(";"), true);
	for (const FString& Entry : Entries)
	{
		FString TimeText, Command;
		if (!Entry.Split(TEXT(":"), &TimeText, &Command)) continue;
		const float Delay = FMath::Max(FCString::Atof(*TimeText), 0.01f);
		Command.TrimStartAndEndInline();
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Command]() { RunAutoCommand(Command); }), Delay, false);
	}
}

void ATestPlayer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!AutoMoveInput.IsZero() && GetController())
	{
		const FRotator YawRotation(0, GetController()->GetControlRotation().Yaw, 0);
		AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), AutoMoveInput.X);
		AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), AutoMoveInput.Y);
	}
}

void ATestPlayer::RunAutoCommand(const FString& Command)
{
	TArray<FString> Args;
	Command.ParseIntoArrayWS(Args);
	if (Args.Num() == 0) return;
	const FString& Verb = Args[0];
	auto Num = [&Args](int32 Index, float Default) { return Args.IsValidIndex(Index) ? FCString::Atof(*Args[Index]) : Default; };

	UE_LOG(LogJMPlayer, Log, TEXT("TestPlayer auto: %s"), *Command);
	if (Verb == TEXT("attack")) OnAttackInput();
	else if (Verb == TEXT("skill1")) OnSkillSlotInput(1);
	else if (Verb == TEXT("skill2")) OnSkillSlotInput(2);
	else if (Verb == TEXT("equip")) TestEquip(static_cast<int32>(Num(1, 0)), static_cast<int32>(Num(2, 0)));
	else if (Verb == TEXT("fx") && Args.IsValidIndex(1)) TestFx(Args[1]);
	else if (Verb == TEXT("face")) bFaceCameraOnAttack = Num(1, 1) != 0.f;
	else if (Verb == TEXT("move")) AutoMoveInput = FVector2D(Num(1, 0), Num(2, 0));
	else if (Verb == TEXT("pause")) UGameplayStatics::SetGamePaused(this, true);
	// monster <종류> <동작> [값] = TestMonster, slomo <배율> = 시간 배율, shot <이름> = Saved/Screenshots에 화면 저장(UI 없이)
	else if (Verb == TEXT("monster") && Args.IsValidIndex(2)) TestMonster(static_cast<int32>(Num(1, 0)), Args[2], Num(3, 0));
	else if (Verb == TEXT("slomo")) UGameplayStatics::SetGlobalTimeDilation(this, FMath::Max(Num(1, 1), 0.01f));
	else if (Verb == TEXT("shot") && Args.IsValidIndex(1)) FScreenshotRequest::RequestScreenshot(Args[1], false, false);
	else if (Verb == TEXT("cam"))
	{
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
			PC->SetControlRotation(FRotator(Num(2, -10), GetActorRotation().Yaw + Num(1, 0), 0.f));
		CameraBoom->TargetArmLength = Num(3, 450);
		CameraBoom->SocketOffset = FVector::ZeroVector;
		if (Args.IsValidIndex(4)) CameraBoom->TargetOffset = FVector(0.f, 0.f, Num(4, 0));
	}
}

void ATestPlayer::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// 이동/카메라 수치는 AJMMyPlayer::PossessedBy와 같은 MovementTable 1001 열을 쓴다. 최고 속도는 서버 스탯이라 BP의 MaxWalkSpeed(테스트 전용) 그대로.
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FMovementTableRow* Row = DataManager ? DataManager->FindMovementRow(1001) : nullptr;
	if (Row == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestPlayer: MovementTable row 1001 not found; using built-in camera defaults."));
		return;
	}

	CameraBoom->TargetArmLength = Row->CameraArmLengthCm;
	CameraBoom->TargetOffset = FVector(0.f, 0.f, Row->CameraPivotHeightCm);
	CameraBoom->SocketOffset = FVector(0.f, Row->CameraShoulderOffsetCm, 0.f);
	LookSensitivityYaw = Row->LookSensitivityYaw;
	LookSensitivityPitch = Row->LookSensitivityPitch;

	GetCharacterMovement()->RotationRate = FRotator(0.f, Row->RotationRateYawDegSec, 0.f);
	GetCharacterMovement()->MaxAcceleration = Row->AccelCmSec2;
	GetCharacterMovement()->BrakingDecelerationWalking = Row->BrakeDecelCmSec2;

	if (APlayerController* PC = Cast<APlayerController>(NewController))
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->ViewPitchMin = Row->CameraMinPitchDeg;
			PC->PlayerCameraManager->ViewPitchMax = Row->CameraMaxPitchDeg;
		}
		const float DefaultPitch = Row->CameraDefaultPitchDeg;
		PC->SetControlRotation(FRotator(DefaultPitch, GetActorRotation().Yaw, 0.f));
		// 엔진의 ClientRestart가 같은 프레임에 컨트롤 회전을 덮어쓰므로 다음 틱에 한 번 더 적용한다(AJMMyPlayer와 같음).
		GetWorldTimerManager().SetTimerForNextTick([this, DefaultPitch]()
		{
			if (APlayerController* P = Cast<APlayerController>(GetController()))
				P->SetControlRotation(FRotator(DefaultPitch, GetActorRotation().Yaw, 0.f));
		});
	}
}

void ATestPlayer::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// 테스트 GameMode는 기본 PlayerController를 쓰므로 AJMPlayerController로 캐스트하지 않는다.
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Subsystem->ClearAllMappings();
			if (DefaultMappingContext) Subsystem->AddMappingContext(DefaultMappingContext, 0);
		}
	}

	if (UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (MoveAction)
		{
			Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ATestPlayer::Move);
			Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &ATestPlayer::Move);
		}
		if (MouseLookAction) Input->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &ATestPlayer::Look);
		if (LookAction) Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &ATestPlayer::Look);
		if (AttackAction) Input->BindAction(AttackAction, ETriggerEvent::Started, this, &ATestPlayer::OnAttackInput);
		if (Skill1Action) Input->BindAction(Skill1Action, ETriggerEvent::Started, this, &ATestPlayer::OnSkillSlotInput, 1);
		if (Skill2Action) Input->BindAction(Skill2Action, ETriggerEvent::Started, this, &ATestPlayer::OnSkillSlotInput, 2);
	}
}

void ATestPlayer::Move(const FInputActionValue& Value)
{
	const FVector2D MovementVector = Value.Get<FVector2D>();
	if (GetController() == nullptr) return;

	// 카메라(컨트롤러) 방향 기준 이동 — AJMMyPlayer::Move와 같다.
	const FRotator YawRotation(0, GetController()->GetControlRotation().Yaw, 0);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), MovementVector.Y);
	AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), MovementVector.X);
}

void ATestPlayer::Look(const FInputActionValue& Value)
{
	const FVector2D LookAxisVector = Value.Get<FVector2D>();
	if (GetController() == nullptr) return;

	AddControllerYawInput(LookAxisVector.X * LookSensitivityYaw);
	AddControllerPitchInput(LookAxisVector.Y * LookSensitivityPitch);
}

void ATestPlayer::OnAttackInput()
{
	// 조준 중이면 조준한 스킬을 확정한다(실제 게임과 같이 시전 방향 고정 뒤 조준 해제)
	if (IsSkillAiming())
	{
		PlaySkillSlot(TestAimingSlot > 0 ? TestAimingSlot : 1);
		SetSkillAiming(0);
		return;
	}
	PlaySkillSlot(0);
}

void ATestPlayer::OnSkillSlotInput(int32 Slot)
{
	// 조준 단계가 있는 스킬(AimMaxMs > 0)은 조준 켜기/끄기(로컬 — 감속·카메라 방향·조준 자세 확인용), 없으면 바로 재생한다.
	if (IsSkillAiming())
	{
		SetSkillAiming(0);
		return;
	}
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillBySlot(GetWeaponType(), Slot) : nullptr;
	const int32 SkillId = DataManager ? DataManager->FindSkillIdBySlot(GetWeaponType(), Slot) : 0;
	if (Skill && Skill->AimMaxMs > 0 && SkillId != 0)
	{
		TestAimingSlot = Slot;
		SetSkillAiming(SkillId);
		return;
	}
	PlaySkillSlot(Slot);
}

void ATestPlayer::PlaySkillSlot(int32 Slot)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillBySlot(GetWeaponType(), Slot) : nullptr;

	if (bFaceCameraOnAttack && GetController())
	{
		FaceYaw(GetController()->GetControlRotation().Yaw);
		if (Skill) LockFacingForSkill(*Skill);
	}

	if (Slot == 0 && AttackMontageOverride)
	{
		if (UAnimInstance* AnimInst = GetMesh()->GetAnimInstance())
			AnimInst->Montage_Play(AttackMontageOverride, GetAttackPlayRate(Skill));
		return;
	}

	if (Skill == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestPlayer: no skill for weapon type %d slot %d"), static_cast<int32>(GetWeaponType()), Slot);
		return;
	}
	OnAttack(Skill);
}

void ATestPlayer::TestEquip(int32 Part, int32 ItemId)
{
	const int32 Index = Part - 1;
	if (Index < 0 || Index >= EQUIP_SLOT_COUNT) return;

	while (ObjectInfo.equip_items_size() < EQUIP_SLOT_COUNT) ObjectInfo.add_equip_items(0);
	ObjectInfo.set_equip_items(Index, ItemId);
	if (Equipment) Equipment->SetSlotItem(Index, ItemId);

	// 서버와 같은 규칙(MC4.2f): 무기가 한손검이 아니게 되면 보조손(방패)을 비운다
	const int32 OffhandIndex = static_cast<int32>(Protocol::EQUIP_PART_OFFHAND) - 1;
	if (Part == static_cast<int32>(Protocol::EQUIP_PART_WEAPON) && GetWeaponType() != EWeaponType::Sword && ObjectInfo.equip_items(OffhandIndex) != 0)
	{
		ObjectInfo.set_equip_items(OffhandIndex, 0);
		if (Equipment) Equipment->SetSlotItem(OffhandIndex, 0);
	}
}

void ATestPlayer::TestDeath(const FString& Action, float Value)
{
	if (Action.Equals(TEXT("attack"), ESearchCase::IgnoreCase))
	{
		if (IsDeadActor()) return;
		GetWorldTimerManager().ClearTimer(TestDeathTimer);
		PlaySkillSlot(0);
		// 실제 게임의 공격 경로(OnAttack → 넣기 타이머)를 탔을 때만 사망을 예약한다(AttackMontageOverride·스킬 조회 실패는 그 경로를 건너뜀)
		if (!IsAttackMontagePlaying())
		{
			UE_LOG(LogJMPlayer, Warning, TEXT("TestDeath attack: OnAttack path not taken (montage override or no skill) — death not scheduled"));
			return;
		}
		GetWorldTimerManager().SetTimer(TestDeathTimer, this, &ATestPlayer::OnDead, FMath::Max(Value, 0.01f), false);
	}
	else if (Action.Equals(TEXT("dead"), ESearchCase::IgnoreCase))
	{
		GetWorldTimerManager().ClearTimer(TestDeathTimer);
		if (!IsDeadActor()) OnDead();
	}
	else if (Action.Equals(TEXT("revive"), ESearchCase::IgnoreCase))
	{
		if (!IsDeadActor()) return;
		const FVector Loc = GetActorLocation();
		Protocol::PositionInfo Pos;
		Pos.set_x(Loc.X); Pos.set_y(Loc.Y); Pos.set_z(Loc.Z);
		Pos.set_yaw(GetActorRotation().Yaw);
		// 시험 폰은 스탯을 받지 않아 max_hp가 0일 수 있다 — 무기·자세 확인용이라 HP는 1 이상이면 된다
		OnRevive(Pos, FMath::Max(ObjectInfo.stat().max_hp(), 1));
	}
	else
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestDeath: unknown action '%s' (attack <sec> / dead / revive)"), *Action);
		return;
	}
	UE_LOG(LogJMPlayer, Log, TEXT("TestDeath: %s %.2f"), *Action, Value);
}

void ATestPlayer::TestFx(const FString& Name)
{
	if (Name.Equals(TEXT("stop"), ESearchCase::IgnoreCase))
	{
		for (const TWeakObjectPtr<UFXSystemComponent>& Comp : TestFxComponents)
			if (Comp.IsValid()) Comp->DestroyComponent();
		TestFxComponents.Reset();
		return;
	}

	static const TCHAR* Categories[] = { TEXT("Life"), TEXT("Buff"), TEXT("Cast"), TEXT("Hit"), TEXT("AoE"), TEXT("Trail"), TEXT("Proj") };
	UFXSystemAsset* Template = nullptr;
	bool bHitFx = false;
	for (const TCHAR* Category : Categories)
	{
		const FString PackagePath = FString::Printf(TEXT("/Game/FX/%s/%s"), Category, *Name);
		if (!FPackageName::DoesPackageExist(PackagePath)) continue;
		Template = LoadObject<UFXSystemAsset>(nullptr, *FString::Printf(TEXT("%s.%s"), *PackagePath, *Name));
		bHitFx = FCString::Strcmp(Category, TEXT("Hit")) == 0;
		if (Template) break;
	}
	if (Template == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestFx: '%s' not found under /Game/FX/<Category>/"), *Name);
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 4.f, FColor::Red, FString::Printf(TEXT("TestFx: %s not found"), *Name));
		return;
	}

	// Attach to the body mesh so bone/socket emitters read the mannequin bones (attach-parent fallback).
	// 피격 이펙트는 게임(UJMFxManager::SpawnHitFx)처럼 몸 가운데에서 재생한다
	UJMFxManager::StopCharactersReceivingDecals(GetWorld());
	UFXSystemComponent* Comp = bHitFx ? JMFx::SpawnAtLocation(GetWorld(), Template, GetActorLocation(), GetActorRotation())
		: JMFx::SpawnAttached(Template, GetMesh(), EAttachLocation::SnapToTarget, true);
	if (Comp) TestFxComponents.Add(Comp);
	UE_LOG(LogJMPlayer, Log, TEXT("TestFx: %s %s"), *Name, Comp ? TEXT("spawned") : TEXT("spawn failed"));
}

void ATestPlayer::TestSkill(int32 Slot, const FString& FxPath, const FString& MeshPath)
{
	UGameInstance* GameInst = GetGameInstance();
	UJMDataManager* DataManager = GameInst ? GameInst->GetSubsystem<UJMDataManager>() : nullptr;
	UJMFxManager* FxManager = GameInst ? GameInst->GetSubsystem<UJMFxManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillBySlot(GetWeaponType(), Slot) : nullptr;
	if (FxManager == nullptr || Skill == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestSkill: no skill for weapon type %d slot %d"), static_cast<int32>(GetWeaponType()), Slot);
		return;
	}

	FSkillTableRow Row = *Skill;
	if (!FxPath.IsEmpty())
	{
		Row.Fx = TSoftObjectPtr<UFXSystemAsset>(FSoftObjectPath(FxPath == TEXT("-") ? FString() : FxPath));
		Row.FxBaseRadius = 0.f;   // 배율 1
		Row.ProjMesh.Reset();
	}
	if (!MeshPath.IsEmpty()) Row.ProjMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(MeshPath == TEXT("-") ? FString() : MeshPath));

	PlaySkillSlot(Slot);
	const float AimYaw = GetController() ? GetController()->GetControlRotation().Yaw : GetActorRotation().Yaw;
	const FVector AimPoint = GetActorLocation() + FRotator(0.f, AimYaw, 0.f).Vector() * Row.CastRange;
	FxManager->SpawnSkillFx(this, Row, 0, AimYaw, AimPoint.X, AimPoint.Y);
	UE_LOG(LogJMPlayer, Log, TEXT("TestSkill: slot %d fx=%s mesh=%s"), Slot, *Row.Fx.ToString(), *Row.ProjMesh.ToString());
}

void ATestPlayer::TestMonster(int32 TemplateId, const FString& Action, float Value)
{
	UWorld* World = GetWorld();
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	if (World == nullptr || DataManager == nullptr) return;
	TestMonsters.RemoveAll([](const TWeakObjectPtr<ANpcCharacter>& M) { return !M.IsValid(); });

	if (Action.Equals(TEXT("spawn"), ESearchCase::IgnoreCase))
	{
		const UJMGameInstance* GameInst = Cast<UJMGameInstance>(GetGameInstance());
		const FMonsterTableRow* Row = DataManager->FindMonster(TemplateId);
		if (GameInst == nullptr || GameInst->NpcCharacterClass == nullptr || Row == nullptr)
		{
			UE_LOG(LogJMPlayer, Warning, TEXT("TestMonster: no NpcCharacterClass or MonsterTable row %d"), TemplateId);
			return;
		}
		// 내 앞 3m부터 앞으로 2.5m씩 한 줄로 세우고 나를 보게 한다(옆에서 보면 크기가 한눈에 비교됨). 서버처럼 z는 지면 높이로 준다.
		const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
		const FVector Base = GetActorLocation() + Fwd * (300.f + 250.f * TestMonsters.Num());
		FHitResult Hit;
		const bool bGround = World->LineTraceSingleByChannel(Hit, Base + FVector(0, 0, 500), Base - FVector(0, 0, 2000), ECC_Visibility);
		const FVector Ground = bGround ? Hit.ImpactPoint : Base - FVector(0, 0, GetDefaultHalfHeight());
		const float Yaw = (-Fwd).Rotation().Yaw;

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		ANpcCharacter* Npc = World->SpawnActor<ANpcCharacter>(GameInst->NpcCharacterClass, Ground, FRotator(0, Yaw, 0), Params);
		if (Npc == nullptr) return;
		Protocol::ObjectInfo Info;
		Info.set_id(900000 + ++TestMonsterSerial);
		Info.set_object_type(Protocol::OBJECT_TYPE_MONSTER);
		Info.set_template_id(TemplateId);
		Info.mutable_position()->set_x(Ground.X);
		Info.mutable_position()->set_y(Ground.Y);
		Info.mutable_position()->set_z(Ground.Z);
		Info.mutable_position()->set_yaw(Yaw);
		Info.mutable_stat()->set_hp(Row->MaxHp);
		Info.mutable_stat()->set_max_hp(Row->MaxHp);
		Info.mutable_stat()->set_move_speed(Row->MoveSpeed);
		Info.mutable_stat()->set_attack_speed(Row->AttackSpeed);
		Npc->SetPlayerData(Info);
		TestMonsters.Add(Npc);
		FPatternPreview& Preview = PatternPreviews.Add(Info.id());
		Preview.Start = Info.position();
		Preview.Phase = DataManager->GetMonsterPhaseRows(TemplateId).Num() > 0 ? 1 : 0;   // 서버도 단계 표가 있는 몬스터는 1단계로 시작
		// spawn의 값 = 크기 비교용 배율(0이면 MonsterTable.Scale 그대로)
		if (Value > 0.f)
		{
			const float OldOffset = Npc->GetServerZOffset();
			Npc->SetActorScale3D(FVector(Value));
			Npc->AddActorWorldOffset(FVector(0.f, 0.f, Npc->GetServerZOffset() - OldOffset));
		}
		UE_LOG(LogJMPlayer, Log, TEXT("TestMonster: spawned %d at (%.0f, %.0f, %.0f)"), TemplateId, Ground.X, Ground.Y, Ground.Z);
		return;
	}

	for (const TWeakObjectPtr<ANpcCharacter>& Weak : TestMonsters)
	{
		ANpcCharacter* Npc = Weak.Get();
		if (Npc == nullptr) continue;
		const int32 Id = static_cast<int32>(Npc->GetObjectInfo().template_id());
		if (TemplateId != 0 && Id != TemplateId) continue;

		if (Action.Equals(TEXT("attack"), ESearchCase::IgnoreCase))
		{
			const FMonsterTableRow* Row = DataManager->FindMonster(Id);
			PlayPreviewAttack(Npc, Row ? DataManager->FindSkillById(Row->SkillId) : nullptr);
		}
		else if (Action.Equals(TEXT("hit"), ESearchCase::IgnoreCase))
		{
			// 이미 죽은 몬스터에는 피격을 넣지 않는다(HP 0을 1로 되살리지 않게)
			const int32 CurHp = static_cast<int32>(Npc->GetObjectInfo().stat().hp());
			if (CurHp > 0)
				Npc->OnDamaged(10, FMath::Max(1, CurHp - 10));
		}
		else if (Action.Equals(TEXT("dead"), ESearchCase::IgnoreCase))
		{
			Npc->OnDamaged(static_cast<int32>(Npc->GetObjectInfo().stat().hp()), 0);
			Npc->OnDead();
		}
		else if (Action.Equals(TEXT("move"), ESearchCase::IgnoreCase) || Action.Equals(TEXT("stop"), ESearchCase::IgnoreCase))
		{
			// 몬스터는 서버가 보낸 속도로 외삽해 움직인다 — 같은 방식으로 지금 자리에서 바라보는 쪽으로 Value cm/s
			const float Speed = Action.Equals(TEXT("stop"), ESearchCase::IgnoreCase) ? 0.f : Value;
			const FVector Loc = Npc->GetActorLocation();
			const FVector Dir = Npc->GetActorForwardVector().GetSafeNormal2D();
			Protocol::PositionInfo Pos;
			Pos.set_x(Loc.X);
			Pos.set_y(Loc.Y);
			Pos.set_z(Loc.Z - Npc->GetServerZOffset());
			Pos.set_yaw(Npc->GetActorRotation().Yaw);
			Pos.set_v_x(Dir.X * Speed);
			Pos.set_v_y(Dir.Y * Speed);
			Npc->SetDestInfo(Pos);
		}
		else if (Action.Equals(TEXT("scale"), ESearchCase::IgnoreCase) && Value > 0.f)
		{
			// 크기 비교용: 액터 배율만 바꾸고 발을 지면에 다시 맞춘다(서버 판정 반경과 무관, 실제 값은 MonsterTable.Scale)
			const float OldOffset = Npc->GetServerZOffset();
			Npc->SetActorScale3D(FVector(Value));
			Npc->AddActorWorldOffset(FVector(0.f, 0.f, Npc->GetServerZOffset() - OldOffset));
		}
		else if (Action.Equals(TEXT("pattern"), ESearchCase::IgnoreCase) || Action.Equals(TEXT("phase"), ESearchCase::IgnoreCase) ||
			Action.Equals(TEXT("reset"), ESearchCase::IgnoreCase))
		{
			// 보스 패턴 미리보기(ED4): 새 명령은 앞 명령이 걸어 둔 반복·차례 타이머를 무효로 한다
			FPatternPreview* Preview = PatternPreviews.Find(Npc->GetObjectInfo().id());
			if (Preview == nullptr) continue;
			const int32 Epoch = ++Preview->Epoch;
			const int32 Arg = FMath::RoundToInt(Value);
			if (Action.Equals(TEXT("reset"), ESearchCase::IgnoreCase))
				ResetPreviewPosition(Npc);
			else if (Action.Equals(TEXT("phase"), ESearchCase::IgnoreCase))
				PreviewPhase(Npc, Arg);
			else if (Arg == 0)
				PreviewRowsInOrder(Npc, 0, Epoch);
			else
				PlayPatternRow(Npc, Arg, -1, Epoch);
		}
		else if (Action.Equals(TEXT("clear"), ESearchCase::IgnoreCase))
		{
			if (UJMFxManager* Fx = GetGameInstance()->GetSubsystem<UJMFxManager>()) Fx->CancelTelegraphs(Npc->GetObjectInfo().id());
			PatternPreviews.Remove(Npc->GetObjectInfo().id());
			Npc->Destroy();
		}
	}
	// clear는 지운 것만 목록에서 뺀다(종류를 지정하면 다른 종류는 남아 계속 명령을 받음)
	if (Action.Equals(TEXT("clear"), ESearchCase::IgnoreCase))
		TestMonsters.RemoveAll([](const TWeakObjectPtr<ANpcCharacter>& M) { return !M.IsValid() || M->IsActorBeingDestroyed(); });
}

// ---------------------------------------------------------------------------------------------
// 보스 패턴 미리보기(ED4): 서버 없이 MonsterSkillTable·MonsterPhaseTable 패턴을 실제 게임과 같은 연출로 튼다.
// 경고 칸(지점·돌진 끝)은 서버 규칙을 옮겨 여기서 만들고, 재생은 UJMObjectManager::HandleMonsterAttack과 같은 함수를 같은 순서로 부른다.
// ---------------------------------------------------------------------------------------------
namespace
{
	// 화면 왼쪽 위 줄(AddOnScreenDebugMessage 키) — ED2 개발 표시(0x4A4D4400~)와 겹치지 않게
	constexpr int32 PatternScreenKeyBase = 0x4A4D4500;

	// 서버 Character::BeginCast의 행동 잠금(초): 경고 패턴 = 경고 + 돌진 이동 + 몽타주의 타격 뒤 회복, 그 밖 = AnimMs ÷ 재생 배율
	float PatternLockSec(const AJMCharacterBase* Caster, const FSkillTableRow& Skill)
	{
		if (Skill.TelegraphMs > 0)
			return (Skill.TelegraphMs + (Skill.HitShape == ESkillHitShape::Dash ? Skill.DurationMs : 0) + FMath::Max(0, Skill.AnimMs - Skill.HitDelayMs)) / 1000.f;
		return Skill.AnimMs / 1000.f / Caster->GetAttackPlayRate(&Skill);
	}
}

bool ATestPlayer::IsPreviewCurrent(const ANpcCharacter* Npc, int32 Epoch) const
{
	if (!IsValid(Npc) || Npc->IsDeadActor()) return false;
	const FPatternPreview* Preview = PatternPreviews.Find(Npc->GetObjectInfo().id());
	return Preview && Preview->Epoch == Epoch;
}

void ATestPlayer::ResetPreviewPosition(ANpcCharacter* Npc)
{
	const FPatternPreview* Preview = Npc ? PatternPreviews.Find(Npc->GetObjectInfo().id()) : nullptr;
	if (Preview == nullptr) return;
	if (UJMFxManager* Fx = GetGameInstance()->GetSubsystem<UJMFxManager>()) Fx->CancelTelegraphs(Npc->GetObjectInfo().id());
	Npc->StopAnimMontage();
	// TeleportToServerPosition은 받은 높이에 액터를 그대로 두므로 캡슐 높이를 더해 옮기고, 목표 위치는 서버처럼 지면 높이로 되돌린다
	Protocol::PositionInfo Start = Preview->Start;
	Start.set_z(Start.z() + Npc->GetServerZOffset());
	Npc->TeleportToServerPosition(Start);
	Npc->SetDestInfo(Preview->Start);
}

void ATestPlayer::PlayPatternRow(ANpcCharacter* Npc, int32 RowId, int32 RepeatLeft, int32 Epoch)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	if (DataManager == nullptr || !IsPreviewCurrent(Npc, Epoch)) return;
	const int32 TemplateId = static_cast<int32>(Npc->GetObjectInfo().template_id());
	const FMonsterSkillTableRow* Row = nullptr;
	for (const TPair<int32, const FMonsterSkillTableRow*>& Pair : DataManager->GetMonsterSkillRows(TemplateId))
		if (Pair.Key == RowId) { Row = Pair.Value; break; }
	if (Row == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestMonster pattern: row %d is not a MonsterSkillTable row of monster %d"), RowId, TemplateId);
		return;
	}

	// RepeatLeft < 0 = 이 행을 새로 시작(서버 CastPatternRow: 반복 수 = Repeat - 1)
	const int32 Count = FMath::Max(Row->Repeat, 1);
	if (RepeatLeft < 0) RepeatLeft = Count - 1;
	const FPatternPreview& Preview = PatternPreviews.FindChecked(Npc->GetObjectInfo().id());
	const FString Label = FString::Printf(TEXT("%d phase %d  row %d (phase %d, aim %s)  skill %d  shot %d/%d gap %dms  range %d~%dcm"),
		TemplateId, Preview.Phase, RowId, Row->Phase, *StaticEnum<EMonsterSkillAim>()->GetNameStringByValue(static_cast<int64>(Row->Aim)),
		Row->SkillId, Count - RepeatLeft, Count, Row->RepeatGapMs, Row->MinRangeCm, Row->MaxRangeCm);
	const FVector Feet = Npc->GetActorLocation() - FVector(0.f, 0.f, Npc->GetServerZOffset() - 15.f);
	const float LockSec = PlayPatternSkill(Npc, Row->SkillId, Row->Aim, Row->TargetCount, Epoch, Label);
	if (LockSec <= 0.f) return;

	// 이 행의 선택 사거리(대상이 이 거리 사이일 때만 서버가 고른다): 안쪽 주황, 바깥 노랑 — 시전 자리 발밑에 행동 잠금 동안
	if (UWorld* World = GetWorld())
	{
		if (Row->MinRangeCm > 0)
			DrawDebugCircle(World, Feet, Row->MinRangeCm, 64, FColor(255, 150, 0), false, LockSec, SDPG_Foreground, 3.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
		if (Row->MaxRangeCm > 0)
			DrawDebugCircle(World, Feet, Row->MaxRangeCm, 96, FColor(255, 230, 0), false, LockSec, SDPG_Foreground, 3.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
	}

	// 반복(돌진 2연속 등): 서버처럼 앞 시전의 행동 잠금이 끝나고 RepeatGapMs 뒤에 나를 다시 겨눠 쓴다
	if (RepeatLeft > 0)
	{
		TWeakObjectPtr<ANpcCharacter> Weak(Npc);
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Weak, RowId, RepeatLeft, Epoch]()
		{
			PlayPatternRow(Weak.Get(), RowId, RepeatLeft - 1, Epoch);
		}), LockSec + Row->RepeatGapMs / 1000.f, false);
	}
}

void ATestPlayer::PlayPreviewAttack(ANpcCharacter* Npc, const FSkillTableRow* Skill)
{
	Npc->OnAttack(Skill);
	// 시험 폰은 오브젝트 목록에 없어 유도 투사체도 대상 없이 몸이 향한 쪽으로 곧게 날아간다
	UJMFxManager* Fx = GetGameInstance()->GetSubsystem<UJMFxManager>();
	if (Skill && Fx) Fx->SpawnSkillFx(Npc, *Skill, 0, Npc->GetActorRotation().Yaw, 0.f, 0.f);
}

float ATestPlayer::PlayPatternSkill(ANpcCharacter* Npc, int32 SkillId, EMonsterSkillAim Aim, int32 TargetCount, int32 Epoch, const FString& Label)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	const FSkillTableRow* Skill = DataManager ? DataManager->FindSkillById(SkillId) : nullptr;
	if (Skill == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestMonster pattern: no SkillTable row %d"), SkillId);
		return 0.f;
	}
	const int32 Id = Npc->GetObjectInfo().id();

	// 서버 Monster::CastAtTarget: 대상(나) 쪽으로 돌아 시전한다
	const FVector2D From(Npc->GetActorLocation().X, Npc->GetActorLocation().Y);
	const FVector2D Delta = FVector2D(GetActorLocation().X, GetActorLocation().Y) - From;
	const float AimYaw = Delta.IsNearlyZero() ? Npc->GetActorRotation().Yaw : FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	Npc->FaceYaw(AimYaw);
	const float LockSec = PatternLockSec(Npc, *Skill);
	if (GEngine)
		GEngine->AddOnScreenDebugMessage(PatternScreenKeyBase + Id % 64, LockSec + 1.f, FColor(255, 200, 120),
			FString::Printf(TEXT("[BossPreview] %s  telegraph %dms  lock %.2fs"), *Label, Skill->TelegraphMs, LockSec));

	if (Skill->TelegraphMs <= 0)
	{
		PlayPreviewAttack(Npc, Skill);
		UE_LOG(LogJMPlayer, Log, TEXT("BossPreview: %s  no telegraph  lock %.2fs"), *Label, LockSec);
		return LockSec;
	}

	FMonsterTelegraphInfo Telegraph;
	if (!BuildPreviewTelegraph(Npc, *Skill, Aim, TargetCount, AimYaw, Telegraph)) return 0.f;

	// ↓ UJMObjectManager::HandleMonsterAttack(경고 패턴 분기)과 같은 함수·순서다 — 그쪽을 고치면 여기도 맞춘다
	if (UJMFxManager* Fx = GetGameInstance()->GetSubsystem<UJMFxManager>()) Fx->ShowTelegraph(Id, Npc, Telegraph, Skill);
	const TWeakObjectPtr<ANpcCharacter> Weak(Npc);
	const float TelegraphSec = Telegraph.TelegraphMs / 1000.f;
	if (Telegraph.bRect && Telegraph.DashMs > 0)
	{
		Npc->BeginDash(Telegraph.DashEnd, TelegraphSec, Telegraph.DashMs / 1000.f);
		// 서버는 판정 순간 끝점으로 옮기고 위치를 한 번 보낸다 — 그 패킷 대신 그 순간 목표 위치를 끝점으로 둔다(돌진이 끝나면 거기 선다)
		Protocol::PositionInfo End = Npc->GetObjectInfo().position();
		End.set_x(Telegraph.DashEnd.X);
		End.set_y(Telegraph.DashEnd.Y);
		End.set_yaw(AimYaw);
		End.set_v_x(0.f);
		End.set_v_y(0.f);
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Weak, End, Epoch]()
		{
			if (IsPreviewCurrent(Weak.Get(), Epoch)) Weak->SetDestInfo(End);
		}), FMath::Max(TelegraphSec, 0.01f), false);
	}
	// 몽타주의 타격 순간(HitDelayMs)이 경고 끝에 오게 늦춰 건다
	const float MontageDelay = FMath::Max(0, Telegraph.TelegraphMs - Skill->HitDelayMs) / 1000.f;
	if (MontageDelay <= 0.f)
		Npc->OnAttack(Skill);
	else
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Weak, Skill, Epoch]()
		{
			if (IsPreviewCurrent(Weak.Get(), Epoch)) Weak->OnAttack(Skill);
		}), MontageDelay, false);
	}

	// 표 값과 대조할 수 있게 만든 경고 칸을 남긴다
	FString Shape;
	if (Telegraph.bRect)
		Shape = FString::Printf(TEXT("dash range %.0f -> %.0fcm width %.0f dash %dms"), Skill->Range, FVector2D::Distance(From, Telegraph.DashEnd), Telegraph.Width, Telegraph.DashMs);
	else
	{
		Shape = FString::Printf(TEXT("circle radius %.0f points %d:"), Telegraph.Radius, Telegraph.Points.Num());
		for (const FVector2D& P : Telegraph.Points)
			Shape += FString::Printf(TEXT(" (%.0f %.0f, %.0fcm from me)"), P.X, P.Y, FVector2D::Distance(P, FVector2D(GetActorLocation().X, GetActorLocation().Y)));
	}
	UE_LOG(LogJMPlayer, Log, TEXT("BossPreview: %s  telegraph %dms  montage +%.2fs (HitDelayMs %d)  lock %.2fs  %s"),
		*Label, Telegraph.TelegraphMs, MontageDelay, Skill->HitDelayMs, LockSec, *Shape);
	return LockSec;
}

bool ATestPlayer::BuildPreviewTelegraph(const ANpcCharacter* Npc, const FSkillTableRow& Skill, EMonsterSkillAim Aim, int32 TargetCount, float AimYaw, FMonsterTelegraphInfo& Out) const
{
	Out = FMonsterTelegraphInfo();
	Out.TelegraphMs = Skill.TelegraphMs;
	const FVector2D From(Npc->GetActorLocation().X, Npc->GetActorLocation().Y);
	const FVector2D Me(GetActorLocation().X, GetActorLocation().Y);

	if (Skill.HitShape == ESkillHitShape::Dash)
	{
		// 서버 RoomCombat::BuildTelegraph: Range 고정, 벽·지형에 막히면 몸 반경만큼 앞에서 멈춘다.
		// 서버는 내비메시 광선(NavmeshManager::FindDashEnd)으로 보고, 여기서는 지형·건물(WorldStatic)에 라인 트레이스로 흉내 낸다
		const FVector2D Dir(FMath::Cos(FMath::DegreesToRadians(AimYaw)), FMath::Sin(FMath::DegreesToRadians(AimYaw)));
		const UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
		const FMonsterTableRow* MonsterRow = DataManager ? DataManager->FindMonster(static_cast<int32>(Npc->GetObjectInfo().template_id())) : nullptr;
		const float Body = MonsterRow ? static_cast<float>(MonsterRow->BodyRadiusCm) : 0.f;
		float Len = Skill.Range;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(BossPreviewDash), false, Npc);
		Params.AddIgnoredActor(this);
		const FVector Start = Npc->GetActorLocation();
		if (GetWorld() && GetWorld()->LineTraceSingleByObjectType(Hit, Start, Start + FVector(Dir, 0.f) * Skill.Range, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
			Len = FMath::Max(0.f, Hit.Distance - Body);
		Out.bRect = true;
		Out.Width = Skill.Width;
		Out.DashMs = Skill.DurationMs;
		Out.DashEnd = From + Dir * Len;
		return true;
	}
	if (Skill.HitShape != ESkillHitShape::Circle)
	{
		// 서버 로더가 경고 스킬(TelegraphMs > 0)은 Circle·Dash뿐임을 보장한다
		UE_LOG(LogJMPlayer, Warning, TEXT("TestMonster pattern: telegraph skill must be Circle or Dash"));
		return false;
	}

	// 서버 Monster::BuildPatternPoints
	Out.Radius = Skill.Radius;
	switch (Aim)
	{
	case EMonsterSkillAim::Target:
		Out.Points.Add(Me);
		break;
	case EMonsterSkillAim::Self:
		Out.Points.Add(From);
		break;
	case EMonsterSkillAim::Spread:
	{
		// 서버는 대상 다음에 시야 안 다른 플레이어를 가까운 순으로 더하고 모자라면 대상 둘레에 고르게 둔다(반지름 × 1.6, 시작 각도 무작위).
		// TestLevel에는 나뿐이라 둘레 규칙만 쓴다
		Out.Points.Add(Me);
		const int32 Missing = TargetCount - 1;
		const float Ring = Skill.Radius * 1.6f;
		const float StartAngle = FMath::DegreesToRadians(static_cast<float>(FMath::RandRange(0, 359)));
		for (int32 i = 0; i < Missing; ++i)
		{
			const float A = StartAngle + 2.f * PI * i / Missing;
			Out.Points.Add(Me + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Ring);
		}
		break;
	}
	}
	return true;
}

void ATestPlayer::PreviewPhase(ANpcCharacter* Npc, int32 Phase)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	FPatternPreview* Preview = PatternPreviews.Find(Npc->GetObjectInfo().id());
	if (DataManager == nullptr || Preview == nullptr) return;
	const int32 TemplateId = static_cast<int32>(Npc->GetObjectInfo().template_id());
	const FMonsterPhaseTableRow* PhaseRow = nullptr;
	int32 PhaseRowId = 0;
	for (const TPair<int32, const FMonsterPhaseTableRow*>& Pair : DataManager->GetMonsterPhaseRows(TemplateId))
		if (Pair.Value->Phase == Phase) { PhaseRowId = Pair.Key; PhaseRow = Pair.Value; break; }
	if (PhaseRow == nullptr)
	{
		UE_LOG(LogJMPlayer, Warning, TEXT("TestMonster phase: monster %d has no MonsterPhaseTable phase %d"), TemplateId, Phase);
		return;
	}
	Preview->Phase = Phase;
	UE_LOG(LogJMPlayer, Log, TEXT("BossPreview: %d phase %d (row %d, %s %d, enter skill %d)"),
		TemplateId, Phase, PhaseRowId, *PhaseRow->Trigger, PhaseRow->TriggerValue, PhaseRow->EnterSkillId);

	// 단계 알림: 실제 게임과 같은 HUD 알림(UJMObjectManager::HandleBossPhase), TestLevel처럼 HUD가 없으면 화면 디버그 글
	if (!PhaseRow->NoticeText.IsEmpty())
	{
		UJMUIManager* UIManager = GetGameInstance()->GetSubsystem<UJMUIManager>();
		if (UIManager && UIManager->GetWidget(WidgetNames::HUD))
			UIManager->ShowNotice(FText::FromString(PhaseRow->NoticeText));
		else if (GEngine)
			GEngine->AddOnScreenDebugMessage(PatternScreenKeyBase + 64 + Npc->GetObjectInfo().id() % 64, 3.f, FColor(255, 90, 90),
				FString::Printf(TEXT("[BossPhase] %s"), *PhaseRow->NoticeText));
	}
	if (PhaseRow->EnterSkillId == 0) return;

	// 진입 스킬: 서버 Monster::TryPatternSkill 1) — 그 단계(또는 단계 0)에 같은 스킬 행이 있으면 그 행(조준·반복), 없으면 내 자리 중심
	for (const TPair<int32, const FMonsterSkillTableRow*>& Pair : DataManager->GetMonsterSkillRows(TemplateId))
	{
		if (Pair.Value->SkillId == PhaseRow->EnterSkillId && (Pair.Value->Phase == 0 || Pair.Value->Phase == Phase))
		{
			PlayPatternRow(Npc, Pair.Key, -1, Preview->Epoch);
			return;
		}
	}
	PlayPatternSkill(Npc, PhaseRow->EnterSkillId, EMonsterSkillAim::Self, 1, Preview->Epoch,
		FString::Printf(TEXT("%d phase %d  enter skill %d (aim Self)"), TemplateId, Phase, PhaseRow->EnterSkillId));
}

void ATestPlayer::PreviewRowsInOrder(ANpcCharacter* Npc, int32 Index, int32 Epoch)
{
	UJMDataManager* DataManager = GetGameInstance() ? GetGameInstance()->GetSubsystem<UJMDataManager>() : nullptr;
	if (DataManager == nullptr || !IsPreviewCurrent(Npc, Epoch)) return;
	const FPatternPreview& Preview = PatternPreviews.FindChecked(Npc->GetObjectInfo().id());
	const int32 TemplateId = static_cast<int32>(Npc->GetObjectInfo().template_id());
	TArray<TPair<int32, const FMonsterSkillTableRow*>> Rows = DataManager->GetMonsterSkillRows(TemplateId);
	Rows.RemoveAll([&Preview](const TPair<int32, const FMonsterSkillTableRow*>& Pair) { return Pair.Value->Phase != 0 && Pair.Value->Phase != Preview.Phase; });
	if (!Rows.IsValidIndex(Index))
	{
		UE_LOG(LogJMPlayer, Log, TEXT("BossPreview: %d phase %d — %s"), TemplateId, Preview.Phase, Index == 0 ? TEXT("no pattern rows") : TEXT("all rows played"));
		return;
	}

	// 행마다 처음 자리에서 시작한다(앞 행의 돌진으로 옮겨 간 자리에서 겨누지 않게 — 캡처를 같은 구도로)
	if (Index > 0) ResetPreviewPosition(Npc);
	const int32 RowId = Rows[Index].Key;
	const FMonsterSkillTableRow* Row = Rows[Index].Value;
	PlayPatternRow(Npc, RowId, -1, Epoch);

	const FSkillTableRow* Skill = DataManager->FindSkillById(Row->SkillId);
	const int32 Count = FMath::Max(Row->Repeat, 1);
	const float TotalSec = Skill ? Count * PatternLockSec(Npc, *Skill) + (Count - 1) * Row->RepeatGapMs / 1000.f : 0.f;
	TWeakObjectPtr<ANpcCharacter> Weak(Npc);
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Weak, Index, Epoch]()
	{
		PreviewRowsInOrder(Weak.Get(), Index + 1, Epoch);
	}), TotalSec + 1.5f, false);
}
