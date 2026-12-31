#ifndef KDRV_USERLAND_H
#define KDRV_USERLAND_H

#include "common.h"

// USER-mode branch: no signing, no certificate store, no service, no kernel.
// Compile the expanded .ksrc C++ into build\<stem>.exe, then run it.
bool BuildUser(const SrcFile& f, const Options& opt, std::string& err);
bool RunUser(const SrcFile& f, const Options& opt, std::string& err);

#endif
