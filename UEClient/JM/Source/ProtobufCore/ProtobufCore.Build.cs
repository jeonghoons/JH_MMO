// protobuf(+ Abseil·utf8_range) 외부 모듈(CC4f, D-321).
// 헤더(Include/)와 release lib(Lib/ + libs.txt)는 git에 두지 않고 Server/Scripts/Setup/setup_deps.ps1이
// 서버와 같은 vcpkg 빌드(Server/vcpkg.json 버전)에서 복사한다 — 서버·UE의 protobuf 버전이 항상 같다.

using System.IO;
using UnrealBuildTool;

public class ProtobufCore : ModuleRules
{
	public ProtobufCore(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		string IncludeDir = Path.Combine(ModuleDirectory, "Include");
		string LibDir = Path.Combine(ModuleDirectory, "Lib");
		string LibList = Path.Combine(LibDir, "libs.txt");
		if (!File.Exists(LibList) || !Directory.Exists(Path.Combine(IncludeDir, "google", "protobuf")))
		{
			throw new BuildException("ProtobufCore: protobuf 헤더·lib이 없습니다. 저장소 최상위에서 먼저 실행하세요: " +
				"powershell -NoProfile -ExecutionPolicy Bypass -File Server\\Scripts\\Setup\\setup_deps.ps1");
		}

		// 시스템(외부) 포함 경로 — 이 헤더들의 경고는 UE 경고 설정을 받지 않는다
		PublicSystemIncludePaths.Add(IncludeDir);
		foreach (string Line in File.ReadAllLines(LibList))
		{
			string Name = Line.Trim();
			if (Name.Length > 0)
			{
				PublicAdditionalLibraries.Add(Path.Combine(LibDir, Name));
			}
		}

		// UE는 RTTI 없이(/GR-) 컴파일한다 — protobuf 36.x port_def.inc가 이 값을 보고 PROTOBUF_RTTI 0으로 둔다
		PublicDefinitions.Add("GOOGLE_PROTOBUF_NO_RTTI=1");
	}
}
