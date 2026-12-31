#ifndef KDRV_CHECKER_H
#define KDRV_CHECKER_H

#include "common.h"

struct CheckResult {
    bool ok = true;
    std::vector<std::string> fatal;
    std::vector<std::string> warn;
};

// Static legality check for a C++ kernel source file.
CheckResult CheckSource(const std::string& path);

// Static legality check for a USER-mode C++ source (no DriverEntry requirement).
CheckResult CheckUserSource(const std::string& path);

// Real compile probe: cl.exe /c into a temp obj. True only if it really compiles.
bool ProbeCompile(const SrcFile& f, const Options& opt, std::string& err);

// User-mode compile probe: no WDK headers, no kernel defines.
bool ProbeCompileUser(const SrcFile& f, const Options& opt, std::string& err);

#endif
