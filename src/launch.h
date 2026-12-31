#ifndef KDRV_LAUNCH_H
#define KDRV_LAUNCH_H

// Double-click support for Windows:
//   - resolve the project root regardless of the current working directory
//   - elevate to Administrator if needed
//   - load the MSVC x64 environment (vcvarsall.bat) if cl.exe is not on PATH
//   - relaunch self inside that prepared cmd.exe, then exit
// Requires common.h (RunCmd) to be included first.

#include <string>
#include <cstdint>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

inline std::string ExePath()
{
    char buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameA(0, buf, (DWORD)sizeof(buf));
    if (n == 0 || n >= sizeof(buf)) return "";
    return std::string(buf, n);
}

// Walk up from the exe's own directory looking for the project root
// (the folder that owns watch\ and drivers\). Works from bin\ or from root.
inline std::string ProjectRoot()
{
    namespace fs = std::filesystem;
    std::string exe = ExePath();
    if (exe.empty()) return "";
    fs::path d = fs::path(exe).parent_path();
    for (int i = 0; i < 3 && !d.empty(); ++i) {
        std::error_code ec;
        if (fs::exists(d / "watch", ec) && fs::exists(d / "drivers", ec))
            return d.string();
        fs::path p = d.parent_path();
        if (p == d) break;
        d = p;
    }
    return fs::path(exe).parent_path().parent_path().string();
}

inline void GotoProjectRoot()
{
    std::string r = ProjectRoot();
    if (!r.empty()) SetCurrentDirectoryA(r.c_str());
}

inline bool IsElevated()
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = 0;
    BOOL member = 0;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &admins)) return false;
    if (!CheckTokenMembership(0, admins, &member)) member = 0;
    FreeSid(admins);
    return member != 0;
}

inline bool HasClOnPath()
{
    char buf[MAX_PATH];
    return SearchPathA(0, "cl.exe", 0, (DWORD)sizeof(buf), buf, 0) > 0;
}

// RunCmd() prefixes its output with "[CMD] ...\n" for diagnostics. Path
// discovery must read the RAW stdout instead, otherwise the parsed
// installationPath becomes "[CMD] ...\nD:\VS" and vcvarsall is never found.
inline bool CaptureRaw(const std::string& cmd, std::string& out)
{
    std::string full = "\"" + cmd + " 2>&1\"";
    FILE* p = _popen(full.c_str(), "r");
    if (!p) return false;
    char buf[2048];
    out.clear();
    while (fgets(buf, sizeof(buf), p)) out += buf;
    int rc = _pclose(p);
    return rc == 0;
}

inline bool FindVcvars(std::string& out)
{
    namespace fs = std::filesystem;
    out.clear();
    std::error_code ec;
    std::vector<std::string> wheres;
    char env[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("ProgramFiles(x86)", env, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
        wheres.push_back(std::string(env, n) + "\\Microsoft Visual Studio\\Installer\\vswhere.exe");
    n = GetEnvironmentVariableA("ProgramFiles", env, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
        wheres.push_back(std::string(env, n) + "\\Microsoft Visual Studio\\Installer\\vswhere.exe");
    wheres.push_back("C:\\Program Files (x86)\\Microsoft Visual Studio\\Installer\\vswhere.exe");
    wheres.push_back("C:\\Program Files\\Microsoft Visual Studio\\Installer\\vswhere.exe");
    for (const auto& vswhere : wheres) {
        if (!fs::exists(vswhere, ec)) continue;
        std::string s;
        if (!CaptureRaw("\"" + vswhere + "\" -latest -property installationPath", s)) continue;
        size_t pos = 0;
        while (pos < s.size()) {
            size_t e = s.find('\n', pos);
            if (e == std::string::npos) e = s.size();
            std::string p = Trim(s.substr(pos, e - pos));
            pos = e + 1;
            if (p.size() < 3 || p.find(":\\") == std::string::npos) continue;
            std::string c = p + "\\VC\\Auxiliary\\Build\\vcvarsall.bat";
            if (fs::exists(c, ec)) { out = c; return true; }
        }
    }
    const char* cands[] = {
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Professional\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\Enterprise\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\Community\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\Professional\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\Enterprise\\VC\\Auxiliary\\Build\\vcvarsall.bat",
        "C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\BuildTools\\VC\\Auxiliary\\Build\\vcvarsall.bat"
    };
    for (const char* c : cands) {
        if (fs::exists(c, ec)) { out = c; return true; }
    }
    return false;
}

// cmd /c ""vcvarsall" x64 && "exe" --env-ready"
// The outer quote pair is consumed by cmd, inner quoted paths survive intact.
inline bool RelaunchPrepared(const std::string& vcvars, bool elevate)
{
    std::string exe = ExePath();
    if (exe.empty() || vcvars.empty()) return false;
    std::string params = "/c \"\"" + vcvars + "\" x64 && \"" + exe + "\" --env-ready\"";
    if (elevate) {
        HINSTANCE r = ShellExecuteA(0, "runas", "cmd.exe", params.c_str(), 0, SW_SHOWNORMAL);
        return (intptr_t)r > 32;
    }
    std::string cl = "\"cmd.exe\" " + params;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    BOOL ok = CreateProcessA(0, &cl[0], 0, 0, 0, 0, 0, 0, &si, &pi);
    if (!ok) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// Returns true when THIS process should exit (a prepared child was launched,
// or startup had to be aborted with a message box).
inline bool Bootstrap(bool envReady)
{
    GotoProjectRoot();
    if (envReady) {
        if (!HasClOnPath())
            Log("WARN", "cl.exe still not on PATH after vcvarsall - compile probe will fail");
        return false;  // already the prepared child
    }

    bool elevate = !IsElevated();
    if (!elevate && HasClOnPath()) return false;  // environment is fine

    std::string vcvars;
    if (!FindVcvars(vcvars)) {
        MessageBoxA(0,
            "MSVC x64 build tools not found.\n"
            "Install Visual Studio C++ build tools (vcvarsall.bat), then double-click again.",
            "KDrvBuild", MB_OK | MB_ICONERROR);
        return true;
    }
    if (!RelaunchPrepared(vcvars, elevate)) {
        MessageBoxA(0,
            "Cannot relaunch with the MSVC environment / Administrator rights.\n"
            "If a UAC prompt appeared, please accept it.",
            "KDrvBuild", MB_OK | MB_ICONERROR);
        return true;
    }
    return true;
}

#else

inline bool Bootstrap(bool) { return false; }

#endif

#endif
