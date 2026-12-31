#include "loader.h"

std::string ServiceName(const std::string& stem)
{
    std::string s = KDRV_SERVICE_PREFIX;
    for (char c : stem) {
        if (isalnum((unsigned char)c) || c == '_') s += c;
        else s += '_';
    }
    if (s.size() > 200) s = s.substr(0, 200);
    return s;
}

bool UnloadSys(const SrcFile& f)
{
    std::string svc = ServiceName(f.stem);
    RunCmd("sc.exe stop " + svc);
    RunCmd("sc.exe delete " + svc);
    return true;
}

bool LoadSys(const SrcFile& f, std::string& err)
{
    std::string svc = ServiceName(f.stem);
    UnloadSys(f);

    std::string sys = std::filesystem::absolute(f.sysPath).string();
    std::string out;
    int rc = RunCmd("sc.exe create " + svc + " type= kernel binPath= " + Quote(sys), &out);
    if (rc != 0) {
        err = "sc create failed: " + out;
        return false;
    }
    out.clear();
    rc = RunCmd("sc.exe start " + svc, &out);
    if (rc != 0) {
        err = "sc start failed: " + out;
        return false;
    }
    return true;
}
