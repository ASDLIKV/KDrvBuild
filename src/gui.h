#ifndef KDRV_GUI_H
#define KDRV_GUI_H

#include "common.h"

#ifdef _WIN32

// Chinese UI text is written as \u escapes so every source file stays
// pure ASCII / no BOM, but the window shows readable Unicode.
extern const wchar_t* GUI_PH_SCAN;   // zheng zai sao miao ke yong xing
extern const wchar_t* GUI_PH_RUN;    // zheng zai yun xing
extern const wchar_t* GUI_PH_IDLE;   // deng dai .ksrc geng gai
extern const wchar_t* GUI_MSG_DONE;  // yun xing wan bi

bool GuiShow();
bool GuiAlive();
void GuiPhase(const wchar_t* title);
void GuiNote(const char* ascii);
void GuiStep(int pct, int delayMs = 120);
void GuiPump(int ms);
void GuiAlert(const wchar_t* msg, bool error = false);
void GuiAlertA(const char* msg, bool error = false);
void GuiFatalA(const char* msg);
void GuiFinish();

#endif

#endif
