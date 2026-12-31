#include "checker.h"

static size_t CountChar(const std::string& s, char c)
{
    size_t n = 0;
    bool inStr = false, inChr = false, inLine = false, inBlock = false;
    for (size_t i = 0; i < s.size(); ++i) {
        char ch = s[i], nx = (i + 1 < s.size()) ? s[i+1] : 0;
        if (inLine) { if (ch == '\n') inLine = false; continue; }
        if (inBlock) { if (ch == '*' && nx == '/') { inBlock = false; ++i; } continue; }
        if (inStr) { if (ch == '\\') { ++i; continue; } if (ch == '"') inStr = false; continue; }
        if (inChr) { if (ch == '\\') { ++i; continue; } if (ch == '\'') inChr = false; continue; }
        if (ch == '/' && nx == '/') { inLine = true; ++i; continue; }
        if (ch == '/' && nx == '*') { inBlock = true; ++i; continue; }
        if (ch == '"') { inStr = true; continue; }
        if (ch == '\'') { inChr = true; continue; }
        if (ch == c) ++n;
    }
    return n;
}

CheckResult CheckSource(const std::string& path)
{
    CheckResult r;
    std::string s;
    if (!ReadFileText(path, s)) {
        r.ok = false;
        r.fatal.push_back("cannot read file");
        return r;
    }
    if (Trim(s).empty()) {
        r.ok = false;
        r.fatal.push_back("empty file");
    }
    if (s.find("DriverEntry") == std::string::npos) {
        r.ok = false;
        r.fatal.push_back("missing DriverEntry");
    }
    // Kernel C++ sources are built with /TP, so the entry must be extern "C".
    if (s.find("extern \"C\"") == std::string::npos && s.find("extern \"C\" ") == std::string::npos) {
        r.ok = false;
        r.fatal.push_back("C++ entry needs extern \"C\" on DriverEntry (built with /TP)");
    }
    if (CountChar(s, '{') != CountChar(s, '}')) {
        r.ok = false;
        r.fatal.push_back("unbalanced braces");
    }
    if (CountChar(s, '(') != CountChar(s, ')')) {
        r.ok = false;
        r.fatal.push_back("unbalanced parentheses");
    }
    if (s.find("#include <ntddk.h>") == std::string::npos &&
        s.find("#include \"ntddk.h\"") == std::string::npos &&
        s.find("#include <wdm.h>") == std::string::npos) {
        r.warn.push_back("kernel header (ntddk.h / wdm.h) not included");
    }
    if (s.find("windows.h") != std::string::npos)
        r.warn.push_back("windows.h is user-mode, not valid in a driver");
    if (s.find("printf(") != std::string::npos || s.find("std::cout") != std::string::npos)
        r.warn.push_back("user-mode I/O found, use DbgPrint");
    if (s.find("int main") != std::string::npos) {
        r.ok = false;
        r.fatal.push_back("int main found, driver needs DriverEntry");
    }
    if (s.find("DriverObject->DriverUnload") == std::string::npos)
        r.warn.push_back("no DriverUnload set, service cannot be stopped cleanly");
    return r;
}

bool ProbeCompile(const SrcFile& f, const Options& opt, std::string& err)
{
    std::string obj = (std::filesystem::path(opt.outDir) / ("_probe_" + f.stem + ".obj")).string();
    std::string cmd = Quote(opt.cl) + " /nologo /TP /c /GS- /GR- /O2 /D_CRT_SECURE_NO_WARNINGS";
    cmd += KDRV_KERNEL_DEFINES;
    cmd += IncludeFlags(opt);
    cmd += " /Fo:" + Quote(obj) + " " + Quote(f.path);
    std::string out;
    int rc = RunCmd(cmd, &out);
    if (rc != 0) {
        err = out.empty() ? "cl.exe probe failed\n[CMD] " + cmd : out;
        std::error_code ec;
        std::filesystem::remove(obj, ec);
        return false;
    }
    std::error_code ec;
    std::filesystem::remove(obj, ec);
    return true;
}

CheckResult CheckUserSource(const std::string& path)
{
    CheckResult r;
    std::string s;
    if (!ReadFileText(path, s)) {
        r.ok = false;
        r.fatal.push_back("cannot read file");
        return r;
    }
    if (Trim(s).empty()) {
        r.ok = false;
        r.fatal.push_back("empty file");
    }
    if (CountChar(s, '{') != CountChar(s, '}')) {
        r.ok = false;
        r.fatal.push_back("unbalanced braces");
    }
    if (CountChar(s, '(') != CountChar(s, ')')) {
        r.ok = false;
        r.fatal.push_back("unbalanced parentheses");
    }
    if (s.find("int main") == std::string::npos)
        r.warn.push_back("no int main found, the linker may fail");
    if (s.find("DriverEntry") != std::string::npos || s.find("ntddk.h") != std::string::npos)
        r.warn.push_back("kernel-looking code in USER mode - add #SYSTEM as first line for .sys");
    return r;
}

bool ProbeCompileUser(const SrcFile& f, const Options& opt, std::string& err)
{
    std::string obj = (std::filesystem::path(opt.outDir) / ("_probe_user_" + f.stem + ".obj")).string();
    std::string cmd = Quote(opt.cl) +
        " /nologo /TP /EHsc /std:c++17 /c /O2 /D_CRT_SECURE_NO_WARNINGS";
    cmd += " /Fo:" + Quote(obj) + " " + Quote(f.path);
    std::string out;
    int rc = RunCmd(cmd, &out);
    if (rc != 0) {
        err = out.empty() ? "cl.exe user probe failed\n[CMD] " + cmd : out;
        std::error_code ec;
        std::filesystem::remove(obj, ec);
        return false;
    }
    std::error_code ec;
    std::filesystem::remove(obj, ec);
    return true;
}
