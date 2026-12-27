#include "Game/TelegraphDecal.h"
#include "Game/FxSpawn.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"

ATelegraphDecal::ATelegraphDecal()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ATelegraphDecal::Init(UMaterialInterface* Material, const TArray<FTelegraphShape>& Shapes, float FillSec)
{
	constexpr float BorderCm = 12.f;
	for (const FTelegraphShape& S : Shapes)
	{
		if (Material == nullptr || S.HalfF <= 0.f || S.HalfS <= 0.f) continue;
		UDecalComponent* Decal = NewObject<UDecalComponent>(this);
		Decal->SetupAttachment(RootComponent);
		Decal->SetUsingAbsoluteLocation(true);
		Decal->SetUsingAbsoluteRotation(true);
		Decal->SetUsingAbsoluteScale(true);
		Decal->RegisterComponent();
		Decal->SetDecalMaterial(Material);
		UMaterialInstanceDynamic* Mid = Decal->CreateDynamicMaterialInstance();
		if (Mid == nullptr) { Decal->DestroyComponent(); continue; }

		// 데칼 상자는 덮기만 하고 모양은 머티리얼이 월드 위치로 계산한다(UMyCastComponent::ShowSkillIndicator와 같은 파라미터).
		// 큰 원(반지름 7m)·떨어진 장판은 비탈에서 바닥 높이 차가 커서 깊이를 크기에 비례해 둔다
		const float Extent = FMath::Max(S.HalfF, S.HalfS) + 20.f;
		Decal->DecalSize = FVector(FMath::Max(200.f, Extent * 0.4f), Extent, Extent);
		Decal->SetWorldLocation(S.Center);
		Decal->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
		Mid->SetScalarParameterValue(TEXT("CenterX"), S.Center.X);
		Mid->SetScalarParameterValue(TEXT("CenterY"), S.Center.Y);
		Mid->SetScalarParameterValue(TEXT("Yaw"), S.bRect ? S.Yaw : 0.f);
		Mid->SetScalarParameterValue(TEXT("HalfF"), S.HalfF);
		Mid->SetScalarParameterValue(TEXT("HalfS"), S.HalfS);
		Mid->SetScalarParameterValue(TEXT("Shape"), S.bRect ? 1.f : 0.f);
		Mid->SetScalarParameterValue(TEXT("AngleDeg"), 360.f);
		Mid->SetScalarParameterValue(TEXT("BorderU"), FMath::Min(0.5f, BorderCm / S.HalfF));
		Mid->SetScalarParameterValue(TEXT("BorderV"), FMath::Min(0.5f, BorderCm / S.HalfS));
		Mid->SetScalarParameterValue(TEXT("Fill"), 0.001f);
		Decals.Add(Decal);
		Mids.Add(Mid);
		ImpactPoints.Emplace(FRotator(0.f, S.bRect ? S.Yaw : 0.f, 0.f), S.Center);
	}
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	FillStart = Now;
	FillEnd = Now + FMath::Max(FillSec, 0.05f);
	if (Decals.Num() == 0) Destroy();
}

void ATelegraphDecal::SetImpactFx(UFXSystemAsset* Fx, float Scale, AActor* DashOwner, float DashSec)
{
	ImpactFx = Fx;
	ImpactScale = Scale;
	ImpactDashOwner = DashOwner;
	ImpactDashSec = DashSec;
}

void ATelegraphDecal::PlayImpactFx()
{
	UFXSystemAsset* Fx = ImpactFx;
	ImpactFx = nullptr;
	UWorld* World = GetWorld();
	if (Fx == nullptr || World == nullptr) return;

	if (ImpactDashSec > 0.f)
	{
		AActor* DashOwner = ImpactDashOwner.Get();
		UFXSystemComponent* FxComp = DashOwner ? JMFx::SpawnAttached(Fx, DashOwner->GetRootComponent(), EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true) : nullptr;
		if (FxComp == nullptr) return;
		// 보스 배율이 이펙트 크기와 발밑 높이에 겹쳐 곱해지지 않게 배율은 1, 위치는 월드 좌표로 둔다
		FxComp->SetUsingAbsoluteScale(true);
		FxComp->SetWorldScale3D(FVector::OneVector);
		FxComp->SetWorldLocation(DashOwner->GetActorLocation() - FVector(0.f, 0.f, DashOwner->GetSimpleCollisionHalfHeight()));
		FTimerHandle Handle;
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(FxComp, [FxComp]() { FxComp->Deactivate(); }), ImpactDashSec, false);
		return;
	}
	// 바닥 층이 덮은 뒤에도 빨간 경고가 남으면 갈라진 틈으로 비쳐 핏자국처럼 보인다
	HoldSec = 0.04f;
	for (const FTransform& Point : ImpactPoints)
		JMFx::SpawnAtLocation(World, Fx, Point.GetLocation(), Point.Rotator(), ImpactScale);
}

void ATelegraphDecal::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : FillEnd;
	const float Alpha = static_cast<float>((Now - FillStart) / FMath::Max(FillEnd - FillStart, 0.01));
	for (UMaterialInstanceDynamic* Mid : Mids)
		if (Mid) Mid->SetScalarParameterValue(TEXT("Fill"), FMath::Clamp(Alpha, 0.001f, 1.f));
	if (ImpactFx && Now >= FillEnd) PlayImpactFx();
	if (Now > FillEnd + HoldSec) Destroy();
}
