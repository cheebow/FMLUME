#include "TestOs.h"
#include "Core/Utf8Path.h"
#include <cerrno>
#include <cstdio>
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <process.h>
#include <shellapi.h>
#pragma comment (lib, "advapi32.lib")
#pragma comment (lib, "shell32.lib")
#pragma comment (lib, "user32.lib")

namespace fmtest::os
{
namespace fs = std::filesystem;
using fmlume::pathFromUtf8;

namespace
{
std::intptr_t asNumber (HANDLE h) noexcept { return h == INVALID_HANDLE_VALUE ? -1 : reinterpret_cast<std::intptr_t> (h); }
HANDLE asHandle (std::intptr_t n) noexcept { return reinterpret_cast<HANDLE> (n); }

// A handle whose first byte is locked (the range the Kit's FolderLock uses), or INVALID_HANDLE_VALUE
HANDLE lockedHandle (const std::string& folder)
{
    const HANDLE h = ::CreateFileW (pathFromUtf8 (folder + "\\.lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return h;
    OVERLAPPED range {};
    if (::LockFileEx (h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range) != 0) return h;
    ::CloseHandle (h);
    return INVALID_HANDLE_VALUE;
}
} // namespace

int nativeError (int posixError) noexcept
{
    switch (posixError)
    {
        case ENOTSUP:    return ERROR_NOT_SUPPORTED;
        case EOPNOTSUPP: return ERROR_INVALID_FUNCTION;
        case ENOLCK:     return ERROR_NO_SYSTEM_RESOURCES;
        case EIO:        return ERROR_IO_DEVICE;
        default:         return 0;
    }
}

OldVersionHolder::OldVersionHolder (const std::string& folder)
{
    handle = asNumber (lockedHandle (folder));
    held = handle != -1;
}
OldVersionHolder::~OldVersionHolder()
{
    if (handle != -1) ::CloseHandle (asHandle (handle)); // which releases the lock
}
bool oldVersionCouldLockNow (const std::string& folder)
{
    const HANDLE h = lockedHandle (folder);
    if (h == INVALID_HANDLE_VALUE) return false;
    ::CloseHandle (h);
    return true;
}

// Denies this account the creation and the deletion of files, for the folder and what is in it.
ClosedFolder::ClosedFolder (const std::string& folder) : path (folder)
{
    std::wstring name = pathFromUtf8 (path).native();
    PACL current = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (::GetNamedSecurityInfoW (name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &current, nullptr, &descriptor) != ERROR_SUCCESS) return;
    wchar_t everyone[] = L"CURRENT_USER";
    EXPLICIT_ACCESSW deny {};
    deny.grfAccessPermissions = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_DELETE_CHILD | DELETE;
    deny.grfAccessMode = DENY_ACCESS;
    deny.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    deny.Trustee.TrusteeForm = TRUSTEE_IS_NAME;
    deny.Trustee.TrusteeType = TRUSTEE_IS_USER;
    deny.Trustee.ptstrName = everyone;
    PACL closed = nullptr;
    if (::SetEntriesInAclW (1, &deny, current, &closed) == ERROR_SUCCESS)
    {
        ::SetNamedSecurityInfoW (name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, closed, nullptr);
        ::LocalFree (closed);
    }
    before = descriptor;
}
ClosedFolder::~ClosedFolder()
{
    if (before == nullptr) return;
    std::wstring name = pathFromUtf8 (path).native();
    BOOL present = FALSE, defaulted = FALSE;
    PACL acl = nullptr;
    if (::GetSecurityDescriptorDacl (before, &present, &acl, &defaulted) && present)
        ::SetNamedSecurityInfoW (name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
    ::LocalFree (before);
}

OpenedElsewhere::OpenedElsewhere (const std::string& file, bool shareDelete)
{
    handle = asNumber (::CreateFileW (pathFromUtf8 (file).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | (shareDelete ? FILE_SHARE_DELETE : 0u),
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
}
OpenedElsewhere::~OpenedElsewhere()
{
    if (handle != -1) ::CloseHandle (asHandle (handle));
}

bool makeSymlink (const fs::path& target, const fs::path& link)
{
    std::error_code ec;
    fs::create_symlink (target, link, ec);
    if (! ec) return true;
    std::printf ("    (symbolic links cannot be created by this account, error %d: the part that needs one was NOT tested)\n", ec.value());
    return false;
}

std::intptr_t startThisProgram (const std::vector<std::string>& arguments)
{
    std::wstring program (32768, L'\0');
    const DWORD length = ::GetModuleFileNameW (nullptr, program.data(), (DWORD) program.size());
    if (length == 0 || length >= program.size()) return -1;
    program.resize (length);
    // (the arguments have no quotation marks and do not end with a backslash)
    std::wstring line = L"\"" + program + L"\"";
    for (auto& a : arguments) line += L" \"" + fs::path (pathFromUtf8 (a)).native() + L"\"";
    STARTUPINFOW start {};
    start.cb = sizeof (start);
    PROCESS_INFORMATION child {};
    if (! ::CreateProcessW (program.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &child)) return -1;
    ::CloseHandle (child.hThread);
    return asNumber (child.hProcess);
}
int waitForChild (std::intptr_t child)
{
    if (child == -1) return -1;
    DWORD code = 0;
    const bool ended = ::WaitForSingleObject (asHandle (child), 60000) == WAIT_OBJECT_0 && ::GetExitCodeProcess (asHandle (child), &code) != 0;
    if (! ended) ::TerminateProcess (asHandle (child), 99);
    ::CloseHandle (asHandle (child));
    return ended ? (int) code : -1;
}
std::vector<std::string> commandLineArguments (int, char**)
{
    std::vector<std::string> arguments;
    int count = 0;
    if (LPWSTR* wide = ::CommandLineToArgvW (::GetCommandLineW(), &count))
    {
        for (int i = 1; i < count; ++i) arguments.push_back (fmlume::utf8FromPath (fs::path (wide[i])));
        ::LocalFree (wide);
    }
    return arguments;
}

void useHome (const fs::path& folder) { ::SetEnvironmentVariableW (L"APPDATA", folder.c_str()); }
long processId() { return (long) ::GetCurrentProcessId(); }

void runMessageLoopFor (int milliseconds)
{
    const auto end = ::GetTickCount64() + (ULONGLONG) (milliseconds > 0 ? milliseconds : 0);
    do
    {
        MSG message;
        while (::PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
        {
            ::TranslateMessage (&message);
            ::DispatchMessageW (&message);
        }
        ::Sleep (1);
    } while (::GetTickCount64() < end);
}
} // namespace fmtest::os
