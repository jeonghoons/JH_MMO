#include "JMEditorTools.h"
#include "LevelMarkerPreview.h"
#include "Debug/DebugDrawService.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogJMEditor);

class FJMEditorToolsModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// 레벨 마커 이름표·포털 연결선(ED1): 에디터 뷰포트에만 켜지는 "Editor" 표시 플래그 채널
		if (!IsRunningCommandlet())
		{
			MarkerDrawHandle = UDebugDrawService::Register(TEXT("Editor"), FDebugDrawDelegate::CreateStatic(&LevelMarkerPreview::DrawCanvas));
		}
	}

	virtual void ShutdownModule() override
	{
		if (MarkerDrawHandle.IsValid())
		{
			UDebugDrawService::Unregister(MarkerDrawHandle);
		}
	}

private:
	FDelegateHandle MarkerDrawHandle;
};

IMPLEMENT_MODULE(FJMEditorToolsModule, JMEditorTools);
