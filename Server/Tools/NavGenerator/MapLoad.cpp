#include "RecastNavMesh.h"
#include <filesystem>
#include <windows.h>

// Server root = two levels above the exe folder (Server/Binaries/<config>/NavGenerator.exe) - CC4d, D-320. No-arg default paths use it, not the working folder.
static std::string ServerRoot()
{
	wchar_t buf[MAX_PATH * 4] = {};
	const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
	const std::filesystem::path exeDir = (n == 0 || n >= std::size(buf)) ? std::filesystem::current_path() : std::filesystem::path(buf).parent_path();
	const std::u8string u8 = std::filesystem::weakly_canonical(exeDir / ".." / "..").generic_u8string();
	return std::string(u8.begin(), u8.end());
}

int RunQueryMode(const std::string& navPath, const std::string& queryPath);

int main(int argc, char** argv)
{
	// NavGenerator.exe --query <nav> <queries.txt> : build nothing, run server-equivalent queries (NavQuery.cpp)
	if (argc == 4 && std::string(argv[1]) == "--query")
		return RunQueryMode(argv[2], argv[3]);

	std::string binPath;
	std::string navPath;

	if (argc >= 3) {
		// NavGenerator.exe <GeoBinPath> <NavOutputPath>
		binPath = argv[1];
		navPath = argv[2];
	}
	else {
		std::string mapName = (argc == 2) ? argv[1] : "Continent01";
		// <Server root>/Data/Map/<map>/ holds Geo.bin (UE export), _Logic.json and the .nav output together (CC4d, D-320)
		const std::string mapDir = ServerRoot() + "/Data/Map/" + mapName + "/";
		binPath = mapDir + mapName + "_Geo.bin";
		navPath = mapDir + mapName + "_Geo.nav";
	}

	RecastNavMesh navMesh;
	if (!navMesh.Build(binPath)) {
		std::cerr << "\n=== NavMesh 생성 실패: " << binPath << " (옛 .nav는 그대로 남음) ===" << std::endl;
		return 1;
	}
	std::cout << "\n=== NavMesh 생성 성공 ===" << std::endl;

	if (!navMesh.SaveNavMeshBinary(navPath)) {
		std::cerr << "=== .nav 저장 실패: " << navPath << " ===" << std::endl;
		return 1;
	}
	std::cout << "=== .nav 저장 완료: " << navPath << " ===" << std::endl;
	return 0;
}
