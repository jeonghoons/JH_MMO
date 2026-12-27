#include "Game/FxSpawn.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

UFXSystemComponent* JMFx::SpawnAtLocation(UWorld* World, UFXSystemAsset* Fx, const FVector& Location, const FRotator& Rotation, float Scale)
{
	if (World == nullptr || Fx == nullptr) return nullptr;
	if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(Fx))
		return UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Niagara, Location, Rotation, FVector(Scale));
	if (UParticleSystem* Cascade = Cast<UParticleSystem>(Fx))
		return UGameplayStatics::SpawnEmitterAtLocation(World, Cascade, Location, Rotation, FVector(Scale));
	return nullptr;
}

UFXSystemComponent* JMFx::SpawnAttached(UFXSystemAsset* Fx, USceneComponent* Parent, EAttachLocation::Type LocationType, bool bAutoDestroy)
{
	if (Fx == nullptr || Parent == nullptr) return nullptr;
	if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(Fx))
		return UNiagaraFunctionLibrary::SpawnSystemAttached(Niagara, Parent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, LocationType, bAutoDestroy);
	if (UParticleSystem* Cascade = Cast<UParticleSystem>(Fx))
		return UGameplayStatics::SpawnEmitterAttached(Cascade, Parent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, LocationType, bAutoDestroy);
	return nullptr;
}
