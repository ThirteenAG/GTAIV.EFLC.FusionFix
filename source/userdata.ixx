module;

#include <Shlobj.h>

#include <common.hxx>

export module userdata;

import common;
import settings;
import <filesystem>;

std::filesystem::path customUserProfilePath;

HRESULT WINAPI SHGetFolderPathA_Hook(HWND hwnd, int csidl, HANDLE hToken, DWORD dwFlags, LPSTR pszPath)
{
    switch (csidl)
    {
        case CSIDL_APPDATA:
        case CSIDL_COMMON_APPDATA:
        case CSIDL_COMMON_DOCUMENTS:
        case CSIDL_LOCAL_APPDATA:
        case CSIDL_PERSONAL:
            return strncpy_s(pszPath, MAX_PATH, customUserProfilePath.string().data(), MAX_PATH);
        default:
            break;
    }
    return SHGetFolderPathA(hwnd, csidl, hToken, dwFlags, pszPath);
}

HRESULT WINAPI SHGetFolderPathW_Hook(HWND hwnd, int csidl, HANDLE hToken, DWORD dwFlags, LPWSTR pszPath)
{
    switch (csidl)
    {
    case CSIDL_APPDATA:
    case CSIDL_COMMON_APPDATA:
    case CSIDL_COMMON_DOCUMENTS:
    case CSIDL_LOCAL_APPDATA:
    case CSIDL_PERSONAL:
        return wcsncpy_s(pszPath, MAX_PATH, customUserProfilePath.wstring().data(), MAX_PATH);
    default:
        break;
    }
    return SHGetFolderPathW(hwnd, csidl, hToken, dwFlags, pszPath);
}

// The Complete Edition gets the folder of the saves from socialclub.dll, which finds the documents folder on its own, so it
// gets the custom folder too. The Social Club folder in it holds the sign-in, which has to stay where the launcher keeps it:
// socialclub.dll's own file functions are sent back to the documents for that one.
namespace SocialClubFiles
{
    std::wstring from;
    std::wstring to;

    std::wstring Redirect(LPCWSTR path)
    {
        if (!path)
            return {};

        std::wstring result(path);
        std::wstring normalized(result);
        std::replace(normalized.begin(), normalized.end(), L'/', L'\\');

        if (normalized.size() >= from.size() && _wcsnicmp(normalized.c_str(), from.c_str(), from.size()) == 0 &&
            (normalized.size() == from.size() || normalized[from.size()] == L'\\'))
            return to + normalized.substr(from.size());

        return result;
    }

    // Keeps a null path null
    struct Path
    {
        std::wstring text;
        LPCWSTR original;
        Path(LPCWSTR path) : text(Redirect(path)), original(path) {}
        operator LPCWSTR() const { return original ? text.c_str() : nullptr; }
    };

    HANDLE WINAPI CreateFileW_Hook(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags, HANDLE templateFile)
    {
        return CreateFileW(Path(path), access, share, security, disposition, flags, templateFile);
    }

    BOOL WINAPI CreateDirectoryW_Hook(LPCWSTR path, LPSECURITY_ATTRIBUTES security)
    {
        return CreateDirectoryW(Path(path), security);
    }

    BOOL WINAPI RemoveDirectoryW_Hook(LPCWSTR path)
    {
        return RemoveDirectoryW(Path(path));
    }

    BOOL WINAPI DeleteFileW_Hook(LPCWSTR path)
    {
        return DeleteFileW(Path(path));
    }

    HANDLE WINAPI FindFirstFileW_Hook(LPCWSTR path, LPWIN32_FIND_DATAW data)
    {
        return FindFirstFileW(Path(path), data);
    }

    HANDLE WINAPI FindFirstFileExW_Hook(LPCWSTR path, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags)
    {
        return FindFirstFileExW(Path(path), level, data, op, filter, flags);
    }

    DWORD WINAPI GetFileAttributesW_Hook(LPCWSTR path)
    {
        return GetFileAttributesW(Path(path));
    }

    BOOL WINAPI GetFileAttributesExW_Hook(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID data)
    {
        return GetFileAttributesExW(Path(path), level, data);
    }

    BOOL WINAPI SetFileAttributesW_Hook(LPCWSTR path, DWORD attributes)
    {
        return SetFileAttributesW(Path(path), attributes);
    }

    BOOL WINAPI CopyFileW_Hook(LPCWSTR path, LPCWSTR newPath, BOOL failIfExists)
    {
        return CopyFileW(Path(path), Path(newPath), failIfExists);
    }

    BOOL WINAPI MoveFileW_Hook(LPCWSTR path, LPCWSTR newPath)
    {
        return MoveFileW(Path(path), Path(newPath));
    }

    BOOL WINAPI MoveFileExW_Hook(LPCWSTR path, LPCWSTR newPath, DWORD flags)
    {
        return MoveFileExW(Path(path), Path(newPath), flags);
    }

    BOOL WINAPI MoveFileWithProgressW_Hook(LPCWSTR path, LPCWSTR newPath, LPPROGRESS_ROUTINE progress, LPVOID data, DWORD flags)
    {
        return MoveFileWithProgressW(Path(path), Path(newPath), progress, data, flags);
    }

    HRESULT WINAPI SHGetFolderPathA_SocialClub(HWND hwnd, int csidl, HANDLE hToken, DWORD dwFlags, LPSTR pszPath)
    {
        if ((csidl & 0xFF) == CSIDL_PERSONAL)
            return SHGetFolderPathA_Hook(hwnd, CSIDL_PERSONAL, hToken, dwFlags, pszPath);
        return SHGetFolderPathA(hwnd, csidl, hToken, dwFlags, pszPath);
    }

    HRESULT WINAPI SHGetFolderPathW_SocialClub(HWND hwnd, int csidl, HANDLE hToken, DWORD dwFlags, LPWSTR pszPath)
    {
        if ((csidl & 0xFF) == CSIDL_PERSONAL)
            return SHGetFolderPathW_Hook(hwnd, CSIDL_PERSONAL, hToken, dwFlags, pszPath);
        return SHGetFolderPathW(hwnd, csidl, hToken, dwFlags, pszPath);
    }

    int WINAPI SHCreateDirectoryExW_Hook(HWND hwnd, LPCWSTR path, const SECURITY_ATTRIBUTES* security)
    {
        return SHCreateDirectoryExW(hwnd, Path(path), security);
    }

    void Install()
    {
        auto socialClub = GetModuleHandleW(L"socialclub.dll");
        if (!socialClub)
            return;

        IATHook::Replace(socialClub, "KERNEL32.DLL",
            std::forward_as_tuple("CreateFileW", CreateFileW_Hook),
            std::forward_as_tuple("CreateDirectoryW", CreateDirectoryW_Hook),
            std::forward_as_tuple("RemoveDirectoryW", RemoveDirectoryW_Hook),
            std::forward_as_tuple("DeleteFileW", DeleteFileW_Hook),
            std::forward_as_tuple("FindFirstFileW", FindFirstFileW_Hook),
            std::forward_as_tuple("FindFirstFileExW", FindFirstFileExW_Hook),
            std::forward_as_tuple("GetFileAttributesW", GetFileAttributesW_Hook),
            std::forward_as_tuple("GetFileAttributesExW", GetFileAttributesExW_Hook),
            std::forward_as_tuple("SetFileAttributesW", SetFileAttributesW_Hook),
            std::forward_as_tuple("CopyFileW", CopyFileW_Hook),
            std::forward_as_tuple("MoveFileW", MoveFileW_Hook),
            std::forward_as_tuple("MoveFileExW", MoveFileExW_Hook),
            std::forward_as_tuple("MoveFileWithProgressW", MoveFileWithProgressW_Hook)
        );
        IATHook::Replace(socialClub, "SHELL32.DLL",
            std::forward_as_tuple("SHCreateDirectoryExW", SHCreateDirectoryExW_Hook),
            std::forward_as_tuple("SHGetFolderPathA", SHGetFolderPathA_SocialClub),
            std::forward_as_tuple("SHGetFolderPathW", SHGetFolderPathW_SocialClub)
        );
    }
}

SafetyHookInline sh_sub_8C9830{};
const char* sub_8C9830()
{
    if (CText::hasViceCityStrings())
        return "SGTAVC";
    return "SGTA4";
}

class UserData
{
public:
    UserData()
    {
        auto pattern = find_pattern("E8 ? ? ? ? 50 68 ? ? ? ? FF 74 24", "E8 ? ? ? ? 8B 4C 24 ? 50 68");
        sh_sub_8C9830 = safetyhook::create_inline(injector::GetBranchDestination(pattern.get_first(0)).as_int(), sub_8C9830);

        FusionFix::onInitEventAsync() += []()
        {
            SettingsReader reader;
            customUserProfilePath = std::filesystem::path(reader.ReadString("USERPROFILE", "CustomUserProfilePath", ""));

            if (customUserProfilePath.empty())
                return;

            if (!customUserProfilePath.is_absolute())
            {
                auto exe_path = GetExeModulePath();
                customUserProfilePath = exe_path / customUserProfilePath;
            }

            auto CreateDirectoryRecursive = [](auto dirName) -> bool
            {
                std::error_code err;
                if (!std::filesystem::create_directories(dirName, err))
                {
                    if (std::filesystem::exists(dirName))
                        return true;
                    return false;
                }
                return true;
            };

            if (CreateDirectoryRecursive(customUserProfilePath))
            {
                WCHAR documents[MAX_PATH]{};
                if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PERSONAL, NULL, SHGFP_TYPE_CURRENT, documents)))
                {
                    SocialClubFiles::from = (customUserProfilePath / L"Rockstar Games" / L"Social Club").make_preferred().wstring();
                    SocialClubFiles::to = (std::filesystem::path(documents) / L"Rockstar Games" / L"Social Club").wstring();
                    CallbackHandler::RegisterCallback(L"socialclub.dll", SocialClubFiles::Install);
                }

                IATHook::Replace(GetModuleHandleA(NULL), "SHELL32.DLL",
                    std::forward_as_tuple("SHGetFolderPathA", SHGetFolderPathA_Hook),
                    std::forward_as_tuple("SHGetFolderPathW", SHGetFolderPathW_Hook)
                );
            }
        };
    }
} UserData;