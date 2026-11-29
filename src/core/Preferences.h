#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

// Global user preferences: the last used settings become the defaults of new instances
// (the original kept "Colour gain" in "Spiral Preferences.dat" the same way).
//   Windows: %APPDATA%\ModernSpiral\preferences.txt
//   macOS:   ~/Library/Application Support/ModernSpiral/preferences.txt
//   Linux:   $XDG_CONFIG_HOME/ModernSpiral/preferences.txt (or ~/.config)
namespace ms::prefs
{
inline std::filesystem::path file()
{
    namespace fs = std::filesystem;
    fs::path base;
#if defined(_WIN32)
    if (const wchar_t* a = _wgetenv (L"APPDATA")) base = fs::path (a);
#elif defined(__APPLE__)
    if (const char* h = std::getenv ("HOME")) base = fs::path (h) / "Library" / "Application Support";
#else
    if (const char* x = std::getenv ("XDG_CONFIG_HOME"); x && *x) base = fs::path (x);
    else if (const char* h = std::getenv ("HOME")) base = fs::path (h) / ".config";
#endif
    if (base.empty()) return {};
    return base / "ModernSpiral" / "preferences.txt";
}

inline std::string read()
{
    const auto f = file();
    if (f.empty()) return {};
    std::ifstream in (f, std::ios::binary);
    if (! in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

inline bool write (const std::string& data)
{
    const auto f = file();
    if (f.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories (f.parent_path(), ec);
    const auto tmp = f.string() + ".tmp";
    {
        std::ofstream out (tmp, std::ios::binary | std::ios::trunc);
        if (! out) return false;
        out << data;
        if (! out) return false;
    }
    std::filesystem::rename (tmp, f, ec);
    return ! ec;
}
} // namespace ms::prefs
