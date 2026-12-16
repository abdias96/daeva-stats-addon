#include "common/os/process_launch.hpp"

#ifdef _WIN32
#include "common/os/paths.hpp"
#include "common/os/unique_handle.hpp"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#endif

namespace aion2::os {

#ifdef _WIN32
namespace {

/// `arg` quoted the way CommandLineToArgvW splits it back.
std::wstring quote_argument(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring quoted = L"\"";
    size_t backslashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        // Backslashes are literal unless a quote follows them.
        quoted.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        quoted.push_back(c);
    }
    quoted.append(backslashes * 2, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

} // namespace

bool launch_detached(const std::filesystem::path& exe, const std::vector<std::string>& args) {
    std::wstring command_line = quote_argument(exe.native());
    for (const std::string& arg : args) {
        command_line += L' ';
        command_line += quote_argument(to_wide(arg));
    }
    const std::wstring working_dir = exe.parent_path().native();

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        working_dir.empty() ? nullptr : working_dir.c_str(), &startup, &info)) {
        return false;
    }
    const UniqueHandle process(info.hProcess);
    const UniqueHandle thread(info.hThread);
    return true;
}

bool is_elevated() { return IsUserAnAdmin() != FALSE; }

bool launch_elevated(const std::filesystem::path& exe, const std::vector<std::string>& args) {
    std::wstring parameters;
    for (const std::string& arg : args) {
        if (!parameters.empty()) parameters += L' ';
        parameters += quote_argument(to_wide(arg));
    }
    const std::wstring working_dir = exe.parent_path().native();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = parameters.c_str();
    info.lpDirectory = working_dir.empty() ? nullptr : working_dir.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

#else

bool launch_detached(const std::filesystem::path&, const std::vector<std::string>&) {
    return false;
}

bool is_elevated() { return true; }

bool launch_elevated(const std::filesystem::path&, const std::vector<std::string>&) {
    return false;
}

#endif

} // namespace aion2::os
