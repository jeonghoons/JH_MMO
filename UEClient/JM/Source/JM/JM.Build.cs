// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class JM : ModuleRules
{
	public JM(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PrivateIncludePaths.AddRange(new string[]
        {
            "JM"
            //"JM/Network/",
            //"JM/Game/",
        });

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", 
            "Engine", "InputCore", "EnhancedInput", "Sockets", "Networking", "UMG", "Slate", "SlateCore", "DeveloperSettings" });

        PrivateDependencyModuleNames.AddRange(new string[] { "ProtobufCore", "Niagara" });

        // 생성 코드(protobuf)는 UE가 자동으로 컴파일하지 않는 ThirdParty/JMProtocol/에 두고, Protocol/JMProtocol_*.cpp가 감싸서 컴파일한다(CC4f, D-324)
        PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "..", "..", "ThirdParty", "JMProtocol"));

        

        // Uncomment if you are using Slate UI
        // PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

        // Uncomment if you are using online features
        // PrivateDependencyModuleNames.Add("OnlineSubsystem");

        // To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
    }
}
