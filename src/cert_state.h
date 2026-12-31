#pragma once
#include "common.h"

// One-shot random certificate state, written by setup.bat Step 3.
// The GUI round only RESTORES this cert. It NEVER creates a new one:
// creating a cert would change the trust anchor that DSE checks, and the
// freshly linked .sys would fail 577 on the next rebuild.
//
// cert_state.txt is KEY=VALUE, same shape as wdk.cfg, so LoadCfgValue works.
// It holds CN / THUMB / PFX / CER only - NEVER the PFX password.

struct CertState {
    std::string cn, thumb, pfx, cer;
    bool ok = false;
};

inline CertState ReadCertState()
{
    CertState s;
    std::string txt;
    if (!ReadFileText("cert_state.txt", txt)) return s;
    s.cn    = LoadCfgValue("cert_state.txt", "CN");
    s.thumb = LoadCfgValue("cert_state.txt", "THUMB");
    s.pfx   = LoadCfgValue("cert_state.txt", "PFX");
    s.cer   = LoadCfgValue("cert_state.txt", "CER");
    s.ok = !s.cn.empty() && !s.thumb.empty() && !s.pfx.empty() && !s.cer.empty();
    return s;
}

// certutil exits non-zero when the store has no matching cert. Using the
// exit code avoids parsing localized Chinese output with findstr.
inline bool StoreHasCert(const std::string& args)
{
    return RunCmd("certutil " + args) == 0;
}

// Returns false only when signing cannot proceed safely.
inline bool CertEnsureFromState(Options& o)
{
    CertState s = ReadCertState();
    if (!s.ok) {
        Log("WARN", "cert_state.txt missing or incomplete - rerun setup.bat");
        Log("WARN", "no new certificate is created here; signing disabled");
        o.doSign = false;
        return false;
    }
    o.certName = s.cn;  // builder.cpp signs with /s My /n <CN>

    bool hasMy = StoreHasCert("-user -store My " + s.cn);
    bool hasRoot = StoreHasCert("-store Root " + s.cn);
    bool hasTP = StoreHasCert("-store TrustedPublisher " + s.cn);
    if (hasMy && hasRoot && hasTP) {
        Log("CERT", "already present - %s", s.cn.c_str());
        return true;
    }

    std::error_code ec;
    if (!std::filesystem::exists(s.pfx, ec) || !std::filesystem::exists(s.cer, ec)) {
        Log("WARN", "cert material missing on U disk - rerun setup.bat");
        o.doSign = false;
        return false;
    }
    std::string out;
    if (!hasRoot) RunCmd("certutil -addstore -f Root " + Quote(s.cer), &out);
    if (!hasTP)   RunCmd("certutil -addstore -f TrustedPublisher " + Quote(s.cer), &out);
    if (!hasMy)   RunCmd("certutil -user -addstore -f My " + Quote(s.pfx), &out);
    Log("CERT", "restored from state - %s", s.cn.c_str());
    return true;
}
