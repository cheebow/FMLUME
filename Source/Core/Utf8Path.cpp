#include "Core/Utf8Path.h"
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace fmlume
{
#if defined (_WIN32)
namespace
{
constexpr size_t kLongPath = 240; // below MAX_PATH (260), with room for a short name

bool toWide (const std::string& text, std::wstring& wide)
{
    wide.clear();
    if (text.empty()) return true;
    const int count = ::MultiByteToWideChar (CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int) text.size(), nullptr, 0);
    if (count <= 0) return false;
    wide.resize ((size_t) count);
    return ::MultiByteToWideChar (CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), (int) text.size(), wide.data(), count) == count;
}
} // namespace

std::filesystem::path pathFromUtf8 (const std::string& text)
{
    std::wstring wide;
    if (! toWide (text, wide)) return {};
    std::filesystem::path path (wide);
    if (wide.size() < kLongPath || ! path.is_absolute() || wide.rfind (L"\\\\?\\", 0) == 0) return path;
    const std::wstring plain = path.lexically_normal().make_preferred().native();
    return plain.rfind (L"\\\\", 0) == 0 ? std::filesystem::path (L"\\\\?\\UNC\\" + plain.substr (2)) : std::filesystem::path (L"\\\\?\\" + plain);
}

bool utf8FromPath (const std::filesystem::path& path, std::string& text)
{
    text.clear();
    std::wstring wide = path.native();
    if (wide.rfind (L"\\\\?\\UNC\\", 0) == 0) wide = L"\\\\" + wide.substr (8);
    else if (wide.rfind (L"\\\\?\\", 0) == 0) wide = wide.substr (4);
    if (wide.empty()) return true;
    const int count = ::WideCharToMultiByte (CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), (int) wide.size(), nullptr, 0, nullptr, nullptr);
    if (count <= 0) return false;
    text.resize ((size_t) count);
    if (::WideCharToMultiByte (CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), (int) wide.size(), text.data(), count, nullptr, nullptr) == count) return true;
    text.clear();
    return false;
}
#else
std::filesystem::path pathFromUtf8 (const std::string& text) { return std::filesystem::path (text); }
bool utf8FromPath (const std::filesystem::path& path, std::string& text)
{
    text = path.string();
    return true;
}
#endif

std::string utf8FromPath (const std::filesystem::path& path)
{
    std::string text;
    return utf8FromPath (path, text) ? text : std::string();
}
std::string fileNameOf (const std::string& path) { return utf8FromPath (pathFromUtf8 (path).filename()); }
std::string fileStemOf (const std::string& path) { return utf8FromPath (pathFromUtf8 (path).stem()); }
} // namespace fmlume
