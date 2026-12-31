#ifndef KDRV_COMMON_H
#define KDRV_COMMON_H

// KDrvBuild - user-mode tool: scan -> check -> compile -> load kernel sources
// Pure ASCII. No BOM. Build with any C++17 compiler.
//
// .ksrc dispatch - "select, not replace", with a safe fallback:
//   head "#SYSTEM" (case-insensitive) + USABLE body
//       -> the body IS the .sys source: expanded verbatim to a generated
//          build\<stem>.ksys.cpp, then one .sys is compiled / signed / loaded.
//   no head tag + USABLE body
//       -> compiled to if\<stem>.exe, run synchronously, exe deleted after.
//   body EMPTY, or body UNUSABLE (wrong code), no matter what the head says
//       -> ONLY kernelTpl (the silent .cpp) is used to build .sys.
//          Wrong code is NEVER run, in user mode or in the kernel.
// The "if" folder isolates the ephemeral .exe from bin\KDrvBuild.exe so the
// two can never be confused. kernelTpl is READ-ONLY and never overwritten.
// The tag itself ignores case; everything AFTER it keeps its exact case.

#include <cstdio>
#include <cctype>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <filesystem>

#ifdef _WIN32
#define KDRV_POPEN _popen
#define KDRV_PCLOSE _pclose
#else
#define KDRV_POPEN popen
#define KDRV_PCLOSE pclose
#include <sys/wait.h>
#endif

#define KDRV_SRC_EXT ".ksrc"
#define KDRV_DEFAULT_WATCH "watch"
#define KDRV_DEFAULT_OUT "build"
#define KDRV_SERVICE_PREFIX "KDrv_"
#define KDRV_SYSTEM_TAG "#system"

enum class SrcMode { User, Kernel };

struct SrcFile {
    std::string path;        // SELECTED C++ source handed to cl.exe (read-only)
    std::string triggerPath; // watch\hello.ksrc, change-detection only
    std::string stem;
    std::string sysPath;     // kernel-mode output
    std::string exePath;     // user-mode output
    std::string origin;      // which .ksrc produced this task
    bool fromKsrc = false;        // path came from .ksrc body -> must be validated
    bool cleanupAfterRun = false; // delete the generated .exe after run
    bool probeDone = false;       // availability judged by ResolveSources
    bool fallbackUsed = false;    // body empty/unusable -> silent .cpp selected
    SrcMode mode = SrcMode::Kernel;
};

struct Options {
    std::string watchDir = KDRV_DEFAULT_WATCH;
    std::string outDir   = KDRV_DEFAULT_OUT;
    std::string cfg      = "wdk.cfg";
    std::string ext      = KDRV_SRC_EXT;
    std::string drvDir   = "drivers";
    std::string drvExt   = ".cpp";
    // READ-ONLY silent skeleton: used when .ksrc body is empty OR unusable.
    // Never overwritten: the tool only SELECTS it as the .sys source.
    std::string kernelTpl = "drivers\\hello.cpp";
    // Ephemeral USER .exe output. Isolated to prevent locating the wrong exe.
    std::string userExeDir = "if";
    std::string cl       = "cl.exe";
    std::string link     = "link.exe";
    std::string wdkInc;
    std::string wdkShared;
    std::string wdkLib;
    std::string signTool;
    std::string certName = "KDrvTest";
    bool doSign    = true;
    bool watchMode = false;
    bool noLoad    = false;
    bool guiMode   = false;
    int  intervalMs = 1000;
};

inline void Log(const char* tag, const char* fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printf("[%s] %s\n", tag, buf);
    fflush(stdout);
}

inline bool FileExists(const std::string& p)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec);
}

inline bool ReadFileText(const std::string& p, std::string& out)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

inline bool WriteFileText(const std::string& p, const std::string& s)
{
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return false;
    size_t n = s.empty() ? 0 : fwrite(s.data(), 1, s.size(), f);
    fclose(f);
    return n == s.size();
}

inline std::string GetStem(const std::string& path)
{
    return std::filesystem::path(path).stem().string();
}

inline std::string Quote(const std::string& s)
{
    return "\"" + s + "\"";
}

inline std::string ToLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return (char)tolower(c); });
    return s;
}

// WDK headers (wdm.h line ~221) require an architecture macro.
// MSVC x64 does NOT define _AMD64_ by itself, so kernel-mode cl.exe must get it.
// /GR- and /GS- are already passed by probe/compile.
#define KDRV_KERNEL_DEFINES " /D_AMD64_=1 /D_WIN64=1"

inline std::string IncludeFlags(const Options& o)
{
    std::string r;
    if (!o.wdkInc.empty())    r += " /I" + Quote(o.wdkInc);
    if (!o.wdkShared.empty()) r += " /I" + Quote(o.wdkShared);
    return r;
}

inline int RunCmd(const std::string& cmd, std::string* out = nullptr)
{
    // On Windows _popen goes through "cmd.exe /c <string>". If <string> starts
    // with a quote (e.g. "cl.exe" ... "C:\Program Files\...\x.ksrc"), cmd
    // strips the FIRST character and the LAST quote, which corrupts the whole
    // command and yields "The system cannot find the path specified" repeatedly.
    // Wrapping the entire line in one extra pair of quotes makes cmd strip that
    // outer pair instead, leaving the inner quoted tokens intact.
#ifdef _WIN32
    std::string full = "\"" + cmd + " 2>&1\"";
#else
    std::string full = cmd + " 2>&1";
#endif
    FILE* p = KDRV_POPEN(full.c_str(), "r");
    if (!p) return -1;
    char buf[2048];
    std::string acc;
    while (fgets(buf, sizeof(buf), p)) acc += buf;
    int rc = KDRV_PCLOSE(p);
    if (out) *out = "[CMD] " + cmd + "\n" + acc;
#ifdef _WIN32
    return rc;
#else
    if (WIFEXITED(rc)) return WEXITSTATUS(rc);
    return -1;
#endif
}

inline std::string Trim(const std::string& s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

inline std::string LoadCfgValue(const std::string& file, const std::string& key)
{
    std::string txt;
    if (!ReadFileText(file, txt)) return "";
    size_t pos = 0;
    while (pos < txt.size()) {
        size_t e = txt.find('\n', pos);
        if (e == std::string::npos) e = txt.size();
        std::string line = Trim(txt.substr(pos, e - pos));
        pos = e + 1;
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (Trim(line.substr(0, eq)) == key) return Trim(line.substr(eq + 1));
    }
    return "";
}

inline bool DetectWdk(std::string& inc, std::string& lib)
{
    namespace fs = std::filesystem;
    const char* roots[] = {
        "C:\\Program Files (x86)\\Windows Kits\\10",
        "C:\\Program Files\\Windows Kits\\10"
    };
    for (const char* r : roots) {
        fs::path base(r);
        fs::path incRoot = base / "Include";
        std::error_code ec;
        if (!fs::exists(incRoot, ec)) continue;
        std::vector<std::string> vers;
        for (const auto& e : fs::directory_iterator(incRoot, ec)) {
            if (e.is_directory()) vers.push_back(e.path().filename().string());
        }
        std::sort(vers.rbegin(), vers.rend());
        for (const auto& v : vers) {
            fs::path km = incRoot / v / "km";
            fs::path sh = incRoot / v / "shared";
            fs::path lb = base / "Lib" / v / "km" / "x64";
            if (fs::exists(km / "ntddk.h", ec) && fs::exists(sh / "ntdef.h", ec) && fs::exists(lb / "ntoskrnl.lib", ec)) {
                inc = km.string();
                lib = lb.string();
                return true;
            }
        }
    }
    return false;
}

// Only ...\bin\<version>\x64\signtool.exe is usable on x64 Windows.
// WDK ships arm64/x86 copies too; running those raises "machine type mismatch".
inline bool DetectSignTool(std::string& out)
{
    namespace fs = std::filesystem;
    const char* roots[] = {
        "C:\\Program Files (x86)\\Windows Kits\\10\\bin",
        "C:\\Program Files\\Windows Kits\\10\\bin",
        "D:\\Program Files (x86)\\Windows Kits\\10\\bin",
        "D:\\Windows Kits\\10\\bin"
    };
    std::vector<std::string> hits;
    for (const char* r : roots) {
        fs::path base(r);
        std::error_code ec;
        if (!fs::exists(base, ec)) continue;
        for (const auto& e : fs::directory_iterator(base, ec)) {
            if (!e.is_directory()) continue;
            fs::path t = e.path() / "x64" / "signtool.exe";
            if (fs::exists(t, ec)) hits.push_back(t.string());
        }
    }
    if (hits.empty()) return false;
    std::sort(hits.rbegin(), hits.rend());
    out = hits.front();
    return true;
}

// Splits a .ksrc into (mode tag?, remaining code verbatim).
// The FIRST line only is inspected; tag comparison ignores case, code does not.
inline bool ParseKsrcHead(const std::string& txt, std::string& code)
{
    size_t nl = txt.find('\n');
    std::string first = Trim(txt.substr(0, nl));
    // tolerate a UTF-8 BOM in front of the tag
    if (first.size() >= 3 && (unsigned char)first[0] == 0xEF &&
        (unsigned char)first[1] == 0xBB && (unsigned char)first[2] == 0xBF)
        first = Trim(first.substr(3));
    bool sys = (ToLower(first) == KDRV_SYSTEM_TAG);
    // With the tag, drop ONLY the tag line. Without it, the WHOLE file is code
    // (a one-line user-mode source must not lose its first line).
    code = sys ? ((nl == std::string::npos) ? std::string() : txt.substr(nl + 1)) : txt;
    return sys;
}

// Legacy trigger: a "SOURCE=xxx.cpp" line maps to drivers\xxx.cpp.
inline std::string TriggerSourceName(const std::string& txt)
{
    size_t pos = 0;
    while (pos < txt.size()) {
        size_t e = txt.find('\n', pos);
        if (e == std::string::npos) e = txt.size();
        std::string line = Trim(txt.substr(pos, e - pos));
        pos = e + 1;
        if (line.size() >= 7 && line.compare(0, 7, "SOURCE=") == 0) {
            std::string v = Trim(line.substr(7));
            if (!v.empty()) return v;
        }
    }
    return "";
}

// EXCLUSIVE dispatch. Head tag and "is there code inside" are two checks,
// but they resolve to exactly ONE outcome per .ksrc - no double execution.
// Scan produces CANDIDATE tasks. Whether a .ksrc body is actually USABLE is
// judged later (ResolveSources, real static check + compile probe), because
// common.h must not depend on checker.h. Empty/wrong body -> silent .cpp.
inline bool ScanSources(const Options& opt, std::vector<SrcFile>& out)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    out.clear();
    if (!fs::exists(opt.watchDir, ec) || !fs::is_directory(opt.watchDir, ec)) return false;
    std::string ext = ToLower(opt.ext);
    for (const auto& e : fs::directory_iterator(opt.watchDir, ec)) {
        if (!e.is_regular_file()) continue;
        std::string trig = e.path().string();
        if (ToLower(e.path().extension().string()) != ext) continue;

        std::string txt;
        if (!ReadFileText(trig, txt)) continue;

        std::string code;
        bool headSys = ParseKsrcHead(txt, code);
        bool hasCode = !Trim(code).empty();
        std::string stem = GetStem(trig);

        SrcFile sf;
        sf.triggerPath = trig;
        sf.stem = stem;
        sf.origin = e.path().filename().string();
        sf.sysPath = (fs::path(opt.outDir) / (stem + ".sys")).string();
        sf.exePath = (fs::path(opt.userExeDir) / (stem + ".exe")).string();

        if (!hasCode) {
            // "nothing written inside" -> select the silent .cpp for .sys.
            sf.mode = SrcMode::Kernel;
            sf.path = opt.kernelTpl;
            sf.fallbackUsed = true;
            Log("TAG", "%s -> empty body: select %s -> %s", stem.c_str(),
                sf.path.c_str(), sf.sysPath.c_str());
        } else if (headSys) {
            // The .ksrc body IS the .sys source. Strip ONLY the tag line (cl
            // would reject #SYSTEM), keep the rest verbatim / case-sensitive.
            fs::create_directories(opt.outDir, ec);
            std::string real = (fs::path(opt.outDir) / (stem + ".ksys.cpp")).string();
            if (!WriteFileText(real, code)) continue;
            sf.mode = SrcMode::Kernel;
            sf.path = real;
            sf.fromKsrc = true;
            Log("TAG", "%s -> #SYSTEM: body is .sys source -> %s",
                stem.c_str(), sf.sysPath.c_str());
        } else {
            // No head tag -> compile to if\<stem>.exe, run, then delete .exe.
            fs::create_directories(opt.outDir, ec);
            fs::create_directories(opt.userExeDir, ec);
            std::string tmp = (fs::path(opt.outDir) / (stem + ".cpp")).string();
            if (!WriteFileText(tmp, code)) continue;
            sf.mode = SrcMode::User;
            sf.path = tmp;
            sf.fromKsrc = true;
            sf.cleanupAfterRun = true;
            Log("TAG", "%s -> no tag, has code: USER -> %s (deleted after run)",
                stem.c_str(), sf.exePath.c_str());
        }
        out.push_back(sf);
    }
    // Kernel task before user task for the same stem; overall stem order kept.
    std::stable_sort(out.begin(), out.end(), [](const SrcFile& a, const SrcFile& b) {
        if (a.stem != b.stem) return a.stem < b.stem;
        return a.mode == SrcMode::Kernel && b.mode == SrcMode::User;
    });
    return true;
}

// Ephemeral USER artifacts: the .exe compiled from .ksrc (NOT bin\KDrvBuild.exe)
// and its expanded source. The .ksrc trigger itself is NEVER deleted.
inline void CleanupUserArtifacts(const SrcFile& f)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const char* paths[] = { f.exePath.c_str(), f.path.c_str() };
    for (const char* p : paths) {
        if (!p || !*p) continue;
        if (fs::exists(p, ec)) {
            fs::remove(p, ec);
            Log("CLEAN", "removed %s", p);
        }
    }
    const char* suffixes[] = { ".obj", ".ilk", ".pdb", ".exp", ".lib" };
    fs::path exedir = fs::path(f.exePath).parent_path();
    for (const char* s : suffixes) {
        fs::path p = exedir / (f.stem + s);
        if (fs::exists(p, ec)) fs::remove(p, ec);
    }
}

inline bool HasKernelMode(const std::vector<SrcFile>& list)
{
    for (const auto& f : list) if (f.mode == SrcMode::Kernel) return true;
    return false;
}

#endif
