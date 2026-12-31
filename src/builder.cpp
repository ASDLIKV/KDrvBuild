#include "builder.h"
#include "loader.h"

bool BuildSys(const SrcFile& f, const Options& opt, std::string& err)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(opt.outDir, ec);

    // A .sys loaded by the kernel in a PREVIOUS round still holds a handle on
    // build\<stem>.sys. The build stage runs BEFORE the load stage, so linking
    // straight over that path fails (LNK1104 / sharing violation) on round 2+.
    // Release it first - this is the "empty body" / "garbage body" fallback
    // case too: both select the same silent .cpp and thus the same .sys path.
    if (FileExists(f.sysPath)) {
        UnloadSys(f);
        Log("BUILD", "released any prior service holding %s", f.sysPath.c_str());
    }

    std::string obj = (fs::path(opt.outDir) / (f.stem + ".obj")).string();
    // Link to a TEMP file, never half-overwrite the signed/loaded .sys.
    // Note: no ".sys" suffix, so setup.bat Step 2's build\*.sys count ignores it.
    std::string tmp = (fs::path(opt.outDir) / (f.stem + ".linktmp")).string();
    fs::remove(tmp, ec);

    std::string c = Quote(opt.cl) + " /nologo /TP /c /GS- /GR- /O2 /D_CRT_SECURE_NO_WARNINGS";
    c += KDRV_KERNEL_DEFINES;
    c += IncludeFlags(opt);
    c += " /Fo:" + Quote(obj) + " " + Quote(f.path);

    std::string out;
    int rc = RunCmd(c, &out);
    if (rc != 0) {
        err = "COMPILE FAILED:\n" + out;
        return false;
    }

    std::string l = Quote(opt.link) + " /nologo /DRIVER /SUBSYSTEM:NATIVE /MACHINE:X64";
    l += " /ENTRY:DriverEntry /NODEFAULTLIB";
    if (!opt.wdkLib.empty()) l += " /LIBPATH:" + Quote(opt.wdkLib);
    l += " ntoskrnl.lib /OUT:" + Quote(tmp) + " " + Quote(obj);

    out.clear();
    rc = RunCmd(l, &out);
    if (rc != 0) {
        fs::remove(tmp, ec);
        err = "LINK FAILED:\n" + out;
        return false;
    }
    if (!FileExists(tmp)) {
        err = "link reported success but temp output not found: " + tmp;
        return false;
    }

    // Atomic-ish swap: old .sys gone only AFTER the new one is fully linked.
    ec.clear();
    fs::remove(f.sysPath, ec);
    ec.clear();
    if (fs::exists(f.sysPath, ec)) {
        fs::remove(tmp, ec);
        err = "cannot replace " + f.sysPath +
              " - still locked (stop the service, then save again)";
        return false;
    }
    fs::rename(tmp, f.sysPath, ec);
    if (ec) {
        fs::remove(tmp, ec);
        err = "rename to " + f.sysPath + " failed: " + ec.message();
        return false;
    }
    if (!FileExists(f.sysPath)) {
        err = "link reported success but .sys not found";
        return false;
    }
    return true;
}

bool SignSys(const SrcFile& f, const Options& opt, std::string& err)
{
    if (opt.signTool.empty()) {
        err = "signtool.exe not configured (SIGNTOOL in wdk.cfg)";
        return false;
    }

    std::string cmd = Quote(opt.signTool) +
        " sign /v /fd SHA256 /s My /n " + Quote(opt.certName) +
        " " + Quote(std::filesystem::absolute(f.sysPath).string());

    std::string out;
    int rc = RunCmd(cmd, &out);
    if (rc != 0) {
        err = "SIGN FAILED:\n" + out;
        return false;
    }

    std::string v = Quote(opt.signTool) + " verify /pa " +
        Quote(std::filesystem::absolute(f.sysPath).string());
    std::string vout;
    rc = RunCmd(v, &vout);
    if (rc != 0) {
        err = "SIGN VERIFY FAILED:\n" + vout;
        return false;
    }
    return true;
}
