#ifndef KDRV_BUILDER_H
#define KDRV_BUILDER_H

#include "common.h"

// Compile one .ksrc into a real PE .sys via cl.exe + link.exe.
bool BuildSys(const SrcFile& f, const Options& opt, std::string& err);

// Sign the freshly linked .sys with the test certificate.
// MUST run after every BuildSys: a rebuilt .sys has no Authenticode block.
bool SignSys(const SrcFile& f, const Options& opt, std::string& err);

#endif
