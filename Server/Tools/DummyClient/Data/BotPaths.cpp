#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <filesystem>

#include "Data/BotPaths.h"

const std::string& BotPaths::ServerRoot()
{
	static const std::string root = []
	{
		namespace fs = std::filesystem;
		wchar_t buf[MAX_PATH * 4] = {};
		const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
		const fs::path exeDir = (n == 0 || n >= std::size(buf)) ? fs::current_path() : fs::path(buf).parent_path();
		const std::u8string u8 = fs::weakly_canonical(exeDir / ".." / "..").generic_u8string();
		return std::string(u8.begin(), u8.end());
	}();
	return root;
}
