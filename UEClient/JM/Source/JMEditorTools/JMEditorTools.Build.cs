using UnrealBuildTool;

public class JMEditorTools : ModuleRules
{
	public JMEditorTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd",
			"Json", "JsonUtilities", "DeveloperSettings", "JM"
		});

		// AnimAssetBuilder(MC4.2): AnimGraph 노드·레이어 인터페이스·몽타주 생성, 포즈 샘플링
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AnimGraph", "AnimGraphRuntime", "BlueprintGraph", "Kismet", "KismetCompiler",
			"AssetTools", "EditorScriptingUtilities", "AnimationBlueprintLibrary"
		});

		// LandscapeBuildLibrary(L2a): 높이 배열로 Landscape 생성
		PrivateDependencyModuleNames.Add("Landscape");

		// FxEditLibrary: 몽타주에 나이아가라 검 궤적 노티파이를 단다
		PrivateDependencyModuleNames.Add("Niagara");

		// LevelMarkerPreview(ED1): 이름표 글꼴(FSlateFontInfo)
		PrivateDependencyModuleNames.Add("SlateCore");
	}
}
