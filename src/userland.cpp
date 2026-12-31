#include "userland.h"

bool BuildUser(const SrcFile& f, const Options& opt, std::string& err)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(opt.outDir, ec);
    fs::create_directories(opt.userExeDir, ec);  // "if" folder

    std::string c = Quote(opt.cl) +
        " /nologo /TP /EHsc /std:c++17 /O2 /D_CRT_SECURE_NO_WARNINGS";
    c += " /Fe:" + Quote(f.exePath) + " " + Quote(f.path);

    std::string out;
    int rc = RunCmd(c, &out);
    if (rc != 0) {
        err = "USER COMPILE FAILED:\n" + out;
        return false;
    }
    if (!FileExists(f.exePath)) {
        err = "cl reported success but " + f.exePath + " not found";
        return false;
    }
    return true;
}

bool RunUser(const SrcFile& f, const Options& opt, std::string& err)
{
    (void)opt;
    std::string exe = std::filesystem::absolute(f.exePath).string();
    std::string out;
    int rc = RunCmd(Quote(exe), &out);
    // Echo the program's own output so the GUI console shows what it did.
    if (!out.empty()) Log("USER", "%s", Trim(out).c_str());
    if (rc != 0) {
        err = "USER RUN FAILED (exit " + std::to_string(rc) + ")";
        return false;
    }
    return true;
}
