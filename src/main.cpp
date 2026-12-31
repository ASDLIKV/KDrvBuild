#include "common.h"
#include "checker.h"
#include "builder.h"
#include "loader.h"
#include "gui.h"
#include "launch.h"
#include "cert_state.h"
#include "userland.h"

#include <chrono>
#include <thread>
#include <map>

static void Usage()
{
    printf("KDrvBuild - scan, check, compile and load kernel C++ sources\n");
    printf("Usage: KDrvBuild.exe [watchDir] [options]\n");
    printf("  watchDir        directory to scan (default: watch)\n");
    printf("  --out DIR       output dir for .sys (default: build)\n");
    printf("  --cfg FILE      config file (default: wdk.cfg)\n");
    printf("  --ext .ksrc     source suffix to recognize\n");
    printf("  --watch         poll for changes and rebuild automatically\n");
    printf("  --gui           GUI mode: progress bars + message boxes\n");
    printf("  --drv-dir DIR   real driver source dir (default: drivers)\n");
    printf("  --drv-ext .cpp  real driver source suffix (default: .cpp)\n");
    printf("  --no-load       build only, do not register/start service\n");
    printf("  --interval MS   poll interval (default 1000)\n");
    printf("  --user-exe-dir DIR  ephemeral USER .exe dir (default: if)\n");
    printf("Dispatch per .ksrc (select, not replace):\n");
    printf("  #SYSTEM + usable body -> body IS the .sys source\n");
    printf("  no tag + usable body  -> if\\<stem>.exe, run, then DELETE .exe\n");
    printf("  empty OR unusable body -> ONLY kernelTpl .cpp builds .sys\n");
}

static bool ParseArgs(int argc, char** argv, Options& o)
{
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--env-ready") continue;  // internal relaunch marker
        else if (a == "--watch") o.watchMode = true;
        else if (a == "--gui") o.guiMode = true;
        else if (a == "--no-load") o.noLoad = true;
        else if (a == "--out" && i + 1 < argc) o.outDir = argv[++i];
        else if (a == "--cfg" && i + 1 < argc) o.cfg = argv[++i];
        else if (a == "--ext" && i + 1 < argc) o.ext = argv[++i];
        else if (a == "--drv-dir" && i + 1 < argc) o.drvDir = argv[++i];
        else if (a == "--drv-ext" && i + 1 < argc) o.drvExt = argv[++i];
        else if (a == "--user-exe-dir" && i + 1 < argc) o.userExeDir = argv[++i];
        else if (a == "--interval" && i + 1 < argc) o.intervalMs = atoi(argv[++i]);
        else if (a == "-h" || a == "--help") { Usage(); return false; }
        else if (a.size() && a[0] == '-') { Log("WARN", "unknown option: %s", a.c_str()); }
        else o.watchDir = a;
    }
    if (o.intervalMs < 100) o.intervalMs = 100;
    return true;
}

static void ApplyConfig(Options& o)
{
    std::string v;
    if ((v = LoadCfgValue(o.cfg, "CL")).size()) o.cl = v;
    if ((v = LoadCfgValue(o.cfg, "LINK")).size()) o.link = v;
    if ((v = LoadCfgValue(o.cfg, "WDK_INC")).size()) o.wdkInc = v;
    if ((v = LoadCfgValue(o.cfg, "WDK_SHARED")).size()) o.wdkShared = v;
    if ((v = LoadCfgValue(o.cfg, "WDK_LIB")).size()) o.wdkLib = v;
    if ((v = LoadCfgValue(o.cfg, "EXT")).size()) o.ext = v;
    if ((v = LoadCfgValue(o.cfg, "OUT")).size()) o.outDir = v;
    if ((v = LoadCfgValue(o.cfg, "DRV_DIR")).size()) o.drvDir = v;
    if ((v = LoadCfgValue(o.cfg, "DRV_EXT")).size()) o.drvExt = v;
    if ((v = LoadCfgValue(o.cfg, "KERNEL_TPL")).size()) o.kernelTpl = v;
    if ((v = LoadCfgValue(o.cfg, "USER_EXE_DIR")).size()) o.userExeDir = v;
    if ((v = LoadCfgValue(o.cfg, "SIGNTOOL")).size()) o.signTool = v;
    if ((v = LoadCfgValue(o.cfg, "CERTNAME")).size()) o.certName = v;
    if ((v = LoadCfgValue(o.cfg, "SIGN")).size()) {
        std::string t = ToLower(v);
        o.doSign = (t != "off" && t != "0" && t != "no" && t != "false");
    }
}

static void ResolveSignTool(Options& o)
{
    if (!o.doSign) {
        Log("SIGN", "disabled by config (SIGN=off)");
        return;
    }
    if (o.signTool.empty()) {
        if (DetectSignTool(o.signTool)) Log("SIGN", "detected: %s", o.signTool.c_str());
        else Log("WARN", "x64 signtool.exe not found - .sys will stay unsigned, sc start fails 577");
    } else {
        Log("SIGN", "using cfg path: %s", o.signTool.c_str());
    }
    if (!o.signTool.empty() && o.signTool.find("\\x64\\") == std::string::npos) {
        Log("WARN", "SIGNTOOL path has no \\x64\\ - check architecture");
    }
}

static void Preflight()
{
    std::string out;
    int rc = RunCmd("where cl.exe", &out);
    if (rc != 0 || Trim(out).find("cl.exe") == std::string::npos) {
        Log("WARN", "cl.exe NOT on PATH - use Developer Command Prompt or run.bat");
    } else {
        Log("ENV", "cl.exe found on PATH");
    }
    out.clear();
    rc = RunCmd("where link.exe", &out);
    if (rc != 0 || Trim(out).find("link.exe") == std::string::npos)
        Log("WARN", "link.exe NOT on PATH");
    else
        Log("ENV", "link.exe found on PATH");
}

static void ResolveWdk(Options& o)
{
    if (!o.wdkInc.empty() && !o.wdkLib.empty()) {
        Log("WDK", "using cfg paths");
    } else {
        std::string inc, lib;
        if (DetectWdk(inc, lib)) {
            if (o.wdkInc.empty()) o.wdkInc = inc;
            if (o.wdkLib.empty()) o.wdkLib = lib;
            Log("WDK", "detected: %s", o.wdkInc.c_str());
        } else {
            Log("WDK", "not auto-detected, relying on current environment INCLUDE/LIB");
        }
    }
    // ntddk.h -> wdm.h -> ntdef.h lives in \shared, not in \km.
    if (o.wdkShared.empty() && !o.wdkInc.empty()) {
        namespace fs = std::filesystem;
        fs::path sh = fs::path(o.wdkInc).parent_path() / "shared";
        std::error_code ec;
        if (fs::exists(sh / "ntdef.h", ec)) o.wdkShared = sh.string();
    }
    if (!o.wdkShared.empty()) Log("WDK", "shared: %s", o.wdkShared.c_str());
    else Log("WARN", "no WDK shared include dir - ntdef.h may be missing");
}

// Never swallow cl/link output again: GUI dialogs stay short, console gets
// the FULL text. (A bare "build failed: hello" is useless for debugging.)
static void DumpErr(const std::string& tag, const std::string& err)
{
    if (!err.empty()) Log("DUMP", "[%s] %s", tag.c_str(), err.c_str());
}
[[maybe_unused]] static std::string BriefErr(const std::string& err)
{
    if (err.empty()) return "no compiler output";
    size_t b = err.find('\n');
    std::string first = (b == std::string::npos) ? err : err.substr(0, b);
    first = Trim(first);
    if (first.empty() && b != std::string::npos) first = Trim(err.substr(b + 1));
    if (first.size() > 160) first = first.substr(0, 160) + "...";
    return first;
}

// Judge whether each .ksrc body is ACTUALLY usable (static check + real
// compile probe, in the mode its head implies). Empty or wrong code must NOT
// be run anywhere: instead ONLY the silent .cpp is selected to build .sys,
// regardless of whether #SYSTEM was present. "Select, not replace".
static void ResolveSources(std::vector<SrcFile>& list, Options& o)
{
    for (auto& f : list) {
        if (f.probeDone) continue;
        if (!f.fromKsrc) { f.probeDone = true; continue; }  // template task
        std::string err;
        bool usable;
        if (f.mode == SrcMode::Kernel) {
            CheckResult cr = CheckSource(f.path);
            usable = cr.ok && ProbeCompile(f, o, err);
        } else {
            CheckResult cr = CheckUserSource(f.path);
            usable = cr.ok && ProbeCompileUser(f, o, err);
        }
        f.probeDone = true;
        if (usable) {
            Log("VALID", "%s body usable -> %s", f.stem.c_str(),
                f.mode == SrcMode::Kernel ? ".sys source" : "USER .exe");
            continue;
        }
        Log("FALLBACK", "%s -> unusable body, NO code run; select %s -> .sys",
            f.stem.c_str(), o.kernelTpl.c_str());
        f.mode = SrcMode::Kernel;
        f.path = o.kernelTpl;
        f.fromKsrc = false;
        f.cleanupAfterRun = false;
        f.fallbackUsed = true;
    }
}

// One file's full chain. Returns true when it completed successfully.
static bool ProcessOne(const SrcFile& f, Options& o)
{
    Log("----", "%s [%s]", f.stem.c_str(),
        f.mode == SrcMode::Kernel ? "KERNEL" : "USER");

    // ---- USER MODE: check -> probe -> build .exe -> run it ----
    if (f.mode == SrcMode::User) {
        CheckResult cr = CheckUserSource(f.path);
        for (const auto& w : cr.warn) Log("WARN", "%s", w.c_str());
        if (!cr.ok) {
            for (const auto& e : cr.fatal) Log("FATAL", "%s", e.c_str());
            return false;
        }
        Log("CHECK", "user static check passed");
        std::string err;
        if (!ProbeCompileUser(f, o, err)) {
            Log("FATAL", "user compile probe failed");
            Log("DUMP", "%s", err.c_str());
            return false;
        }
        if (!BuildUser(f, o, err)) {
            Log("FATAL", "%s", err.c_str());
            return false;
        }
        Log("BUILD", "%s", f.exePath.c_str());
        bool runOk = true;
        if (!o.noLoad) {
            if (!RunUser(f, o, err)) { Log("FATAL", "%s", err.c_str()); runOk = false; }
            else Log("RUN", "%s finished", f.stem.c_str());
        }
        if (f.cleanupAfterRun) CleanupUserArtifacts(f);
        return runOk;
    }

    // ---- KERNEL MODE: unchanged chain ----
    CheckResult cr = CheckSource(f.path);
    for (const auto& w : cr.warn) Log("WARN", "%s", w.c_str());
    if (!cr.ok) {
        for (const auto& e : cr.fatal) Log("FATAL", "%s", e.c_str());
        Log("SKIP", "illegal source, not compiled: %s", f.path.c_str());
        return false;
    }
    Log("CHECK", "static check passed");

    std::string err;
    if (!ProbeCompile(f, o, err)) {
        Log("FATAL", "compile probe failed (not compilable)");
        Log("DUMP", "%s", err.c_str());
        return false;
    }
    Log("CHECK", "compile probe passed");

    if (!BuildSys(f, o, err)) {
        DumpErr("BUILD", err);
        Log("FATAL", "%s", err.c_str());
        return false;
    }
    Log("BUILD", "%s", f.sysPath.c_str());

    // A freshly linked .sys has NO Authenticode block. Sign it on every
    // rebuild, otherwise --watch overwrites the signed file and sc start
    // fails with error 577.
    bool signOk = true;
    if (o.doSign && !o.signTool.empty()) {
        if (!SignSys(f, o, err)) {
            Log("FATAL", "%s", err.c_str());
            signOk = false;
        } else {
            Log("SIGN", "signed %s", f.sysPath.c_str());
        }
    } else if (o.doSign) {
        Log("WARN", "signtool unavailable, .sys left unsigned");
        signOk = false;
    }

    if (!o.noLoad) {
        if (!signOk) Log("SKIP", "not loading unsigned driver (would fail 577)");
        else if (!LoadSys(f, err)) Log("FATAL", "%s", err.c_str());
        else Log("LOAD", "service %s started", ServiceName(f.stem).c_str());
    }
    return true;
}

// Explicit contract: # of kernel .ksrc == # of .sys produced, 1:1 by stem.
static int CountKernelSys(const std::vector<SrcFile>& list)
{
    int n = 0;
    for (const auto& f : list)
        if (f.mode == SrcMode::Kernel && FileExists(f.sysPath)) ++n;
    return n;
}

static int CountMode(const std::vector<SrcFile>& list, SrcMode m)
{
    int n = 0;
    for (const auto& f : list) if (f.mode == m) ++n;
    return n;
}

// returns number of successful files
static int ProcessAll(Options& o)
{
    std::vector<SrcFile> list;
    if (!ScanSources(o, list)) {
        Log("ERROR", "watch dir not found: %s", o.watchDir.c_str());
        return 0;
    }
    Log("SCAN", "%d file(s) with suffix %s in %s",
        (int)list.size(), o.ext.c_str(), o.watchDir.c_str());
    if (list.empty()) return 0;
    ResolveSources(list, o);

    // Certificates are relevant ONLY to the kernel branch. A pure user-mode
    // round must not touch any certificate store at all.
    int kernelN = CountMode(list, SrcMode::Kernel);
    int userN = CountMode(list, SrcMode::User);
    Log("PLAN", "%d kernel -> %d .sys, %d user in sorted order", kernelN, kernelN, userN);
    if (o.doSign && kernelN) CertEnsureFromState(o);

    int ok = 0;
    // 1) KERNEL first, stem order. Each kernel .ksrc produces exactly one .sys.
    for (const auto& f : list)
        if (f.mode == SrcMode::Kernel && ProcessOne(f, o)) ++ok;
    int sysN = CountKernelSys(list);
    if (sysN != kernelN) Log("ERROR", "kernel sources=%d but .sys produced=%d", kernelN, sysN);
    else Log("BUILD", "%d kernel source(s) -> %d .sys (1:1)", kernelN, sysN);

    // 2) USER next, same sorted order, one synchronous run at a time.
    int ui = 0;
    for (const auto& f : list) {
        if (f.mode != SrcMode::User) continue;
        ++ui;
        Log("ORDER", "user %d/%d: %s (blocking, one at a time)", ui, userN, f.stem.c_str());
        if (ProcessOne(f, o)) ++ok;
    }
    Log("DONE", "%d/%d succeeded", ok, (int)list.size());
    return ok;
}

static std::map<std::string, long long> Snapshot(const Options& o)
{
    std::map<std::string, long long> m;
    std::vector<SrcFile> list;
    if (!ScanSources(o, list)) return m;
    for (const auto& f : list) {
        std::error_code ec;
        // change detection watches the .ksrc trigger, NOT the real source
        auto t = std::filesystem::last_write_time(f.triggerPath, ec);
        if (!ec) m[f.triggerPath] = (long long)t.time_since_epoch().count();
    }
    return m;
}

#ifdef _WIN32
// One full GUI round: scanning progress -> checks -> binary -> inject -> done.
static bool GuiDoOne(Options& o, std::string& why)
{
    std::vector<SrcFile> list;
    if (!ScanSources(o, list)) { why = "watch dir not found"; return false; }
    Log("SCAN", "%d mapped source(s)", (int)list.size());
    GuiNote("scanning triggers");
    GuiStep(10, 140);
    if (list.empty()) { why = "no .ksrc in " + o.watchDir; return false; }
    GuiNote("validating .ksrc bodies");
    GuiStep(18, 140);
    ResolveSources(list, o);
    int kernelN = CountMode(list, SrcMode::Kernel);
    int userN = CountMode(list, SrcMode::User);
    Log("PLAN", "%d kernel -> %d .sys, %d user in sorted order", kernelN, kernelN, userN);
    // Only the kernel branch is allowed to touch certificate stores.
    if (o.doSign && kernelN) CertEnsureFromState(o);

    GuiNote("static syntax / legality check");
    GuiStep(25, 140);
    for (const auto& f : list) {
        CheckResult cr = (f.mode == SrcMode::Kernel)
            ? CheckSource(f.path) : CheckUserSource(f.path);
        if (!cr.ok) {
            why = "syntax check failed: " + f.stem;
            for (const auto& e : cr.fatal) DumpErr("CHECK " + f.stem, e);
            return false;
        }
        Log("CHECK", "static check passed: %s", f.stem.c_str());
    }
    GuiStep(40, 140);

    GuiNote("compile probe (syntax / mode headers)");
    for (const auto& f : list) {
        std::string err;
        bool good = (f.mode == SrcMode::Kernel)
            ? ProbeCompile(f, o, err) : ProbeCompileUser(f, o, err);
        if (!good) {
            DumpErr("PROBE " + f.stem, err);
            why = "compile probe failed: " + f.stem + " - " + BriefErr(err);
            return false;
        }
    }
    GuiStep(60, 140);

    GuiNote("building runnable binary");
    for (const auto& f : list) {
        std::string err;
        bool good = (f.mode == SrcMode::Kernel)
            ? BuildSys(f, o, err) : BuildUser(f, o, err);
        if (!good) {
            DumpErr("BUILD " + f.stem, err);
            why = "build failed: " + f.stem + " - " + BriefErr(err);
            return false;
        }
        Log("BUILD", "%s", (f.mode == SrcMode::Kernel ? f.sysPath : f.exePath).c_str());
    }
    int sysN = CountKernelSys(list);
    if (sysN != kernelN) {
        why = "kernel sources=" + std::to_string(kernelN) +
              " but .sys produced=" + std::to_string(sysN);
        return false;
    }
    Log("BUILD", "%d kernel source(s) -> %d .sys (1:1)", kernelN, sysN);
    GuiStep(80, 140);

    GuiNote("signing .sys");
    for (const auto& f : list) {
        if (f.mode != SrcMode::Kernel) continue;
        std::string err;
        if (o.doSign && !o.signTool.empty()) {
            if (!SignSys(f, o, err)) {
                DumpErr("SIGN " + f.stem, err);
                why = "sign failed: " + f.stem + " - " + BriefErr(err);
                return false;
            }
        }
    }
    GuiStep(100, 180);

    GuiPhase(GUI_PH_RUN);
    GuiStep(0, 120);
    GuiStep(30, 140);
    int n = (int)list.size();
    int done = 0;

    // Segment 1: every kernel .ksrc has its own .sys; load them in stem order.
    if (kernelN) GuiNote("injecting into kernel - one service per .sys");
    for (const auto& f : list) {
        if (f.mode != SrcMode::Kernel) continue;
        std::string err;
        if (!o.noLoad) {
            if (!LoadSys(f, err)) {
                DumpErr("LOAD " + f.stem, err);
                why = "load failed: " + f.stem + " - " + BriefErr(err);
                return false;
            }
            Log("LOAD", "service %s started", ServiceName(f.stem).c_str());
        }
        ++done;
        GuiStep(30 + 70 * done / n, 140);
    }

    // Segment 2: everything else runs in sorted order, one blocking exe at a
    // time. A user-mode .ksrc NEVER becomes a .sys and NEVER enters the kernel.
    if (userN) GuiNote("running user binaries in sorted order");
    int ui = 0;
    for (const auto& f : list) {
        if (f.mode != SrcMode::User) continue;
        ++ui;
        Log("ORDER", "user %d/%d: %s (blocking, one at a time)", ui, userN, f.stem.c_str());
        std::string err;
        bool runOk = true;
        if (!o.noLoad) {
            if (!RunUser(f, o, err)) {
                DumpErr("RUN " + f.stem, err);
                why = "run failed: " + f.stem + " - " + BriefErr(err);
                runOk = false;
            }
            else Log("RUN", "%s finished", f.stem.c_str());
        }
        if (f.cleanupAfterRun) CleanupUserArtifacts(f);
        if (!runOk) return false;
        ++done;
        GuiStep(30 + 70 * done / n, 140);
    }
    GuiStep(100, 200);
    GuiAlert(GUI_MSG_DONE);  // "yun xing wan bi" with an OK button
    return true;
}

static bool GuiFlow(Options& o)
{
    if (!GuiShow()) {
        Log("ERROR", "cannot create GUI window - RegisterClassW / CreateWindowExW failed");
        GuiFatalA("cannot create GUI window - RegisterClassW / CreateWindowExW failed");
        return false;
    }
    GuiPhase(GUI_PH_IDLE);
    GuiNote("waiting for .ksrc change");
    GuiStep(0, 80);

    // Empty baseline at startup: any existing trigger counts as changed.
    auto prev = Snapshot(o);
    bool changed = !prev.empty();
    while (GuiAlive()) {
        if (!changed) {
            GuiPump(o.intervalMs);
            auto cur = Snapshot(o);
            if (cur != prev) { prev = cur; changed = true; }
            else continue;
        }
        changed = false;
        GuiPhase(GUI_PH_SCAN);
        GuiStep(0, 120);
        std::string why;
        if (!GuiDoOne(o, why)) {
            Log("FATAL", "%s", why.c_str());
            GuiAlertA(("failed: " + why).c_str(), true);
        }
        GuiPhase(GUI_PH_IDLE);
        GuiNote("waiting for .ksrc change");
        GuiStep(0, 80);
        prev = Snapshot(o);
    }
    GuiFinish();
    return true;
}
#else
static bool GuiFlow(Options&)
{
    Log("ERROR", "--gui is Windows-only");
    return false;
}
#endif

int main(int argc, char** argv)
{
    bool envReady = false;
    bool userArgs = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--env-ready") envReady = true;
        else userArgs = true;
    }
    if (Bootstrap(envReady)) return 0;

    Options o;
    if (!userArgs) o.guiMode = true;  // plain double-click -> GUI mode
    if (!ParseArgs(argc, argv, o)) return 0;

    ApplyConfig(o);
    Preflight();
    ResolveWdk(o);
    ResolveSignTool(o);
    // CertEnsureFromState is called inside ProcessAll / GuiDoOne ONLY when a
    // kernel-mode .ksrc is present. Step 2 (SIGN=off) and pure USER rounds
    // never touch any certificate store.

    std::error_code ec;
    std::filesystem::create_directories(o.outDir, ec);

    Log("CFG", "watch=%s sources=%s\\*%s out=%s ext=%s load=%s sign=%s cert=%s",
        o.watchDir.c_str(), o.drvDir.c_str(), o.drvExt.c_str(),
        o.outDir.c_str(), o.ext.c_str(),
        o.noLoad ? "off" : "on",
        (o.doSign && !o.signTool.empty()) ? "on" : "off",
        o.certName.c_str());

    if (o.guiMode) {
        Log("CFG", "GUI mode enabled");
        GuiFlow(o);
        return 0;
    }

    ProcessAll(o);

    if (!o.watchMode) return 0;

    Log("WATCH", "polling every %d ms, Ctrl+C to stop", o.intervalMs);
    auto prev = Snapshot(o);
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(o.intervalMs));
        auto cur = Snapshot(o);
        if (cur != prev) {
            Log("WATCH", "change detected, rebuilding");
            ProcessAll(o);
            prev = cur;
        }
    }
    return 0;
}
