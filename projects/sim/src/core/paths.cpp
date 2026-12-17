#include "core/paths.h"

#include <filesystem>
#include <system_error>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <cstdint>
#endif

namespace fs = std::filesystem;

static fs::path ExeDir() {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n == MAX_PATH)
        return {};
    return fs::path(std::wstring(buf, n)).parent_path();
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) != 0)
        return {};
    std::error_code ec;
    return fs::canonical(buf, ec).parent_path();
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

std::string ResolveDataDir(const char* sub, const std::string& fallback) {
    const fs::path exe = ExeDir();
    if (!exe.empty()) {
        std::error_code ec;
        const fs::path dir = exe / "data" / sub;
        if (fs::is_directory(dir, ec))
            return dir.generic_u8string() + "/";
    }
    return fallback;
}
