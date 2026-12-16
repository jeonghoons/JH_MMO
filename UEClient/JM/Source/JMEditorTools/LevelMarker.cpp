#include "LevelMarker.h"
#include "LevelMarkerPreview.h"

ALevelMarker::ALevelMarker()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void ALevelMarker::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	LevelMarkerPreview::Rebuild(this);
}

void ALevelMarker::BeginPlay()
{
	Super::BeginPlay();
	// PIE로 복제된 마커에 미리보기가 따라왔으면 지운다(게임 화면에는 보이지 않게)
	LevelMarkerPreview::Clear(this);
}
