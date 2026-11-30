#include "pch.h"
#include "Utils/ServerPaths.h"

namespace fs = std::filesystem;

fs::path ServerPaths::ExeDir()
{
	wchar_t buf[MAX_PATH * 4] = {};
	const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
	if (n == 0 || n >= std::size(buf)) return fs::current_path();
	return fs::path(buf).parent_path();
}

fs::path ServerPaths::Root()
{
	static const fs::path root = fs::weakly_canonical(ExeDir() / ".." / "..");
	return root;
}

fs::path ServerPaths::ResolveFrom(const fs::path& base, const std::string& path)
{
	const fs::path p(std::u8string(path.begin(), path.end()));   // 설정 값은 UTF-8
	return fs::weakly_canonical(p.is_absolute() ? p : base / p);
}

fs::path ServerPaths::Resolve(const std::string& path)
{
	return ResolveFrom(Root(), path);
}
