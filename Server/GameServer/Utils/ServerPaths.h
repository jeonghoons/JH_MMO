#pragma once
#include <filesystem>
#include <string>

// 서버가 파일을 찾는 기준(CC4d, D-320). 작업 폴더(cwd)와 상관없이 exe 위치로 정한다.
//   exe = Server/Binaries/<구성>/GameServer.exe → 루트 = exe 폴더의 두 단계 위(Server/)
//   설정 파일 기본값 = <루트>/Data/Config/ServerConfig.ini (--config로 바꿀 수 있음)
//   [Paths]의 상대 경로(DataRoot·DataTable·SavedDir)는 이 루트 기준이다 — 설정 파일을 다른 곳에 복사해도 같은 곳을 가리킨다.
namespace ServerPaths
{
	std::filesystem::path ExeDir();
	std::filesystem::path Root();
	// 절대 경로면 그대로, 상대 경로면 Root() 기준. 정규화한 절대 경로를 돌려준다.
	std::filesystem::path Resolve(const std::string& path);
	// 상대 경로면 base 기준. 정규화한 절대 경로.
	std::filesystem::path ResolveFrom(const std::filesystem::path& base, const std::string& path);
}
