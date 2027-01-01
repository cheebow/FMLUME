// Paths are UTF-8 std::strings everywhere in FMLUMECore (the Kit's SafeFile takes them like that). std::filesystem
// does not: on Windows std::filesystem::path (std::string) and path::string() use the system's code page (932 on a
// Japanese system), which breaks Japanese names. Whatever goes to or comes from std::filesystem passes through here.
//
// On macOS these are std::filesystem::path (text) and path.string(), nothing else.
// On Windows they convert between UTF-8 and UTF-16. Text that cannot be converted gives an empty path / false (never
// a replacement character, never an exception). A long absolute path gets the prefix "\\?\" (paths of more than 260
// characters), which is taken off again on the way back.
#pragma once
#include <filesystem>
#include <string>

namespace fmlume
{
#if defined (_WIN32)
inline constexpr char kPathSeparator = '\\';
inline constexpr const char* kPathSeparators = "/\\"; // both are accepted in what comes in
#else
inline constexpr char kPathSeparator = '/';
inline constexpr const char* kPathSeparators = "/";
#endif

std::filesystem::path pathFromUtf8 (const std::string& text);
bool utf8FromPath (const std::filesystem::path& path, std::string& text);
std::string utf8FromPath (const std::filesystem::path& path); // empty if it cannot be told in UTF-8

// The last element of a path, and the same without its extension.
std::string fileNameOf (const std::string& path);
std::string fileStemOf (const std::string& path);
} // namespace fmlume
