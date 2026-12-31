#ifndef KDRV_LOADER_H
#define KDRV_LOADER_H

#include "common.h"

std::string ServiceName(const std::string& stem);
bool LoadSys(const SrcFile& f, std::string& err);
bool UnloadSys(const SrcFile& f);

#endif
