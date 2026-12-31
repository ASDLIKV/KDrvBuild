# 证书轮换机制（一次性随机钥匙）

## 采用的粒度

**每次 `setup.bat` 换一把 → GUI 这一轮内复用 → `cleanup.bat` 焚掉。**

不采用「每次启动 / 每次 `.ksrc` 保存都换证」：DSE 认的是"签名链在 Root / TrustedPublisher 里"，换证必须同步换信任锚。每轮换一次就往 `LocalMachine\Root` 写一次、还要精确删旧根，既吵又容易在"重编盖掉签名"那个老坑上翻车。

## 一轮生命周期

```
setup.bat
  Step 3  造随机证 → 签 .sys
  Step 4  装 Root / TrustedPublisher / CurrentUser\My
  Step 5  testsigning on + debug on
  Step 6  重启
      ↓
bin\KDrvBuild.exe（GUI 轮）
  读 cert_state.txt → 查三存储 → 缺则按 state 补装（不另造证）
  改 .ksrc → 重编译 → 用同一把证重签 → 停旧服务 → 加载
      ↓
cleanup.bat
  按 THUMB 精确删三处证书 + 删 U 盘临时材料
  testsigning off + debug off → 重启
```

## 随机值口径

| 项 | 规则 |
|---|---|
| CN | `KDrvTest-<8位hex>`，每轮不同 |
| PFX 密码 | 32+ 字符随机串，PowerShell 进程内变量经 `/p` 传给 signtool，**不落盘明文** |
| 私钥 | `New-SelfSignedCertificate -Type CodeSigningCert -KeyExportPolicy Exportable`，保证可导出 |

固定密码从脚本里彻底移除。`cleanup.bat` 只删证书，不再需要密码。

## 落点

```
U 盘根\KDrvTest-<hex>.pfx     临时私钥+证书（setup 造，cleanup 焚）
U 盘根\KDrvTest-<hex>.cer     临时公钥（setup 造，cleanup 焚）
U 盘根\cert_state.txt         本轮状态（setup 写，cleanup 删）
电脑：Cert:\CurrentUser\My
      Cert:\LocalMachine\Root
      Cert:\LocalMachine\TrustedPublisher
```

`cert_state.txt` 字段：`CN=` / `THUMB=` / `PFX=` / `CER=`。**电脑硬盘上不落任何密钥文件**。

## setup.bat 改动点（Step 3 / 4）

1. Step 3 前置：若 `cert_state.txt` 已存在，先按 `THUMB` 精确清理上一轮三处证书与旧材料（兼容"没跑 cleanup 就又跑 setup"）。
2. 现场生成随机 CN + 随机密码 + 可导出 PFX/CER，写 `cert_state.txt`。
3. `signtool sign /f <PFX> /p <随机串> /fd SHA256 ...` 逐个签 `build\*.sys`；**不再回退 `/s My`**，避免"No certificates were found"。
4. 造证或签名失败 → **停在 Step 3，不装证书、不重启**，旧状态保持可回滚。
5. Step 4 先清同名残留，再从 PFX/CER 装三处；装完 `verify /pa` 复核链。
6. Step 5 / Step 6 顺序不动。

## KDrvBuild.exe 启动自检改动（已落地）

新增 `src/cert_state.h`（header-only），`main.cpp` 在 `ResolveSignTool` 之后不再全局调用；改为在 `ProcessAll` / `GuiDoOne` 内，**仅当 `SIGN=on` 且本轮扫描结果里存在内核态 `.ksrc`** 时才调用 `CertEnsureFromState(o)`。纯用户态的一轮**完全不碰任何证书存储**，setup.bat Step 2（`SIGN=off`）同样不碰。

- 用 `LoadCfgValue` 读 `cert_state.txt` 的 `CN` / `THUMB` / `PFX` / `CER`
- 用 `certutil -user -store My <CN>` 等三条命令的**退出码**判断三存储（避开中文输出解析）
- 三处齐全 → `[CERT] already present - <CN>`，并把 `o.certName` 设为本轮 CN（builder.cpp 仍用 `/s My /n <CN>` 签名）
- 任一缺失 → 按 state 补装，打印 `[CERT] restored from state`
- **state 不存在/不完整 → 只打 `[WARN]` 提示重跑 setup.bat，并关闭签名，绝不现场造新证**
- Step 2 用 `SIGN=off`，因此**完全不碰证书**，不会提前把上一轮旧证装回电脑

这样保证"造证"唯一归属 setup.bat Step 3，GUI 轮内信任锚恒定。用户态分支由 `src/userland.cpp` 处理，只编译并运行 `if\<stem>.exe`（跑完删除），不签名、不注册服务、不进内核，因此与证书轮换互不影响。正文空 / 错误时回退到只读静默骨架出 `.sys`，仍属内核分支、仍受本轮证书约束。

## cleanup.bat 改动点

- 删掉原 Step 1 的「导出旧私钥」分支（旧证本就随机且可导出、且要焚毁，导出无意义；顺带消灭"无法导出不可导出的私钥"那个弹窗）。
- 按 `cert_state.txt` 的 `THUMB` 精确删 `Root` / `TrustedPublisher` / `CurrentUser\My` 三处，不做模糊匹配。
- 删 U 盘上的 `KDrvTest-*.pfx` / `*.cer` / `cert_state.txt`。
- 失败保护：证书删除失败 → 中止，**不执行 `bcdedit /set testsigning off`、不重启**，避免留半截状态。
- Step 0 停删 `KDrv_*` 服务、Step 3 关模式、Step 4 重启，顺序不变（复用 `copy nul` 建空配置、只信 `bcdedit /set` 退出码等既有加固）。

## .gitignore 对应规则

```
KDrvTest-*.pfx
KDrvTest-*.cer
cert_state.txt
*.pfx
*.cer
```

## 合规不变

证书随不随机，与合规无关：依旧**仅测试签名模式加载**、依旧**不捆绑微软组件**、依旧**用户自行装 VS2026 + WDK**、仓库依旧**零密钥**。README 免责声明五条不需要改。
