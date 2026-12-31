# KDrvBuild - Windows 内核驱动学习工具

本仓库提供一个基于 Windows 内核驱动的学习与开发验证工具。通过整合 Visual Studio 2026 与 WDK 10.0.28000.x 官方环境，实现 `.ksrc` 驱动的编译、测试签名与加载。`.ksrc` 首行 `#SYSTEM` 决定三选一：有标记且正文有代码则正文直接作 `.sys` 源码；无标记则编译成 `.exe` 跑完即删；正文啥也没写时才用 `drivers\` 里那个静默骨架 `.cpp`。

**核心原则**：本仓库**不捆绑**任何微软官方安装包，所有环境需用户自行从官方下载；本工具**不绕过**微软签名策略，全程使用官方测试签名模式；签名证书为**运行时随机生成的一次性自签证书**，仓库不含任何私钥或固定密码。

---

## ⚠️ 免责声明（必读）

1. **用途限制**：本仓库仅用于 **Windows 内核驱动技术学习、编译流程验证与合法开发研究**。所有功能均基于微软官方提供的开发接口与测试签名机制。
2. **合规加载**：本工具生成的驱动**仅在**系统开启"测试签名模式（Test Signing）"后加载，严格遵守微软驱动签名策略，**绝不**提供任何绕过、破解或禁用系统安全机制的能力。
3. **禁止滥用**：**严禁**将本工具、衍生代码或编译产物用于反作弊对抗、Rootkit 开发、进程/内存非法篡改、系统隐藏、恶意注入或其他任何违反法律法规的用途。
4. **风险自担**：内核驱动开发存在导致系统蓝屏（BSOD）、数据丢失的固有风险。使用者需自行承担操作风险，作者不对任何因使用本工具导致的系统损坏或法律纠纷负责。
5. **版权归属**：本工具代码归作者所有；依赖的 Visual Studio、Windows SDK、WDK 及其组件版权归微软所有，本仓库不包含其二进制文件。
6. 最终解释权归作者所有

---

## 环境要求（需自行安装）

本仓库**不包含**以下微软组件，请用户自行下载安装（均为官方免费/社区版）：

1. **Visual Studio 2026 Community**

   - 下载页：https://visualstudio.microsoft.com/zh-hans/downloads/
   - 安装要求：勾选 **"使用 C++ 的桌面开发"** 工作负载。

2. **Windows SDK 10.0.28000.x**

   - 下载页：https://developer.microsoft.com/windows/downloads/sdk-archive/
   - 版本要求：需与 WDK 版本号对齐（如 10.0.28000.x 系列）。

3. **Windows Driver Kit (WDK) 10.0.28000.x**

   - 下载页：https://learn.microsoft.com/zh-cn/windows-hardware/drivers/download-the-wdk
   - 安装要求：VS 2026 安装完成后，在 VS Installer 的"单个组件"中勾选 **Windows Driver Kit (WDK)**，或通过官方 WDK 引导程序安装。

> 版本对齐说明：VS 2026 + SDK/WDK 10.0.28000.x 为当前适配组合，确保 `signtool.exe` 等路径正常。

---

## 使用前配置（系统级）

测试签名模式由 `setup.bat` 的 Step 5 自动开启并重启，无需手动操作。其等价手动命令（仅供排查）为管理员运行：

```cmd
bcdedit /set testsigning on
```

执行后**必须重启计算机**。重启后桌面右下角会显示"测试模式"水印，表明系统允许加载自签名测试驱动。

---

## 用法（开箱流程）

1. **克隆仓库**：

   ```cmd
   git clone https://github.com/ASDLIKV/KDrvBuild.git
   cd KDrvBuild
   ```

2. **确认环境**：确保已安装上述 VS2026 + SDK + WDK。

3. **首次初始化（双击即可）**：
   以管理员身份双击 `setup.bat`。脚本按序完成：
   打包 .exe → 打包 .sys → **生成一次性随机证书并签名 .sys** → 装入证书 → 开启测试签名模式 → 自动重启。
   重启后右下角出现"测试模式"水印。

   > 仓库不预置 exe、sys、证书私钥与密码。证书 CN 与 PFX 密码每轮现场随机生成；密码只在脚本进程内传递、不落任何文件，`cert_state.txt` 只记 CN / 指纹 / 材料名（不入库），运行时密钥材料只落 U 盘。

4. **运行工具**：
   双击 `bin\KDrvBuild.exe`（或命令行同名调用）。启动时按 `cert_state.txt` 自检三处证书存储，缺则补装，**不另造新证**。

5. **编写/修改源码**：
   在 `watch\` 目录下修改 `.ksrc` 文件（如 `hello.ksrc`）。工具先检测变动，再按「首行 `#SYSTEM` + 正文是否可用」分派：可用正文作 `.sys` 源码 / 无标记编成 `if\*.exe` 跑完即删 / 空或错误正文只由静默骨架出 `.sys`。随后自动检查、编译、签名并加载 / 运行；**本轮内所有重签复用同一把随机证书**，密码不换、信任锚不动。完整顺序见下一节。

6. **验证真的跑了**：
   仓库自带的 `hello.ksrc` 是「`#SYSTEM` + 静默骨架正文」（与 `drivers\hello.cpp` 逐字一致，已验证可编译可链接）。加载后 `sc query KDrv_hello` 显示 `STATE : 4 RUNNING`，即实锤"源码 → 编译 → 签名 → 内核加载"全链打通。想观察真实内核动作，再自行把正文换成 `DbgPrint` 或 `ZwCreateFile` / `ZwWriteFile` 写公共桌面。

7. **停止/卸载**：
   双击 `cleanup.bat` 一键按 thumbprint 精确删除三处证书、焚毁 U 盘上的一次性 PFX/CER 与 `cert_state.txt`、关闭测试签名模式并重启；或手动：

   ```cmd
   bcdedit /set testsigning off
   ```

   （恢复正式模式同样需重启）

> 证书轮换的完整契约见 `CERT_ROTATION.md`。

---

## .ksrc 分派规则（选择性 + 安全兜底）

每次启动 exe：**先检测 `.ksrc` 是否更改**；检测到才对每份 `.ksrc` 做判定。

两个判据：

1. **头部**：第一行大小写不敏感地判断是否为 `#SYSTEM`，且必须换行后接内容。`#system` / `#SYSTEM` / `#System` 都认；之后的内容**逐字保留、大小写敏感**。
2. **正文可用性**：去掉标记行后是否"啥也没写"，以及代码是否真的能用（静态检查 + 真实编译探针，按头部对应的模式判定）。

| 头部          | 正文        | 结果                                              |
| ----------- | --------- | ----------------------------------------------- |
| 有 `#SYSTEM` | 可用        | **正文直接作为 `.sys` 的源码** → 编出 1 个 `.sys` → 签名 → 加载 |
| 无           | 可用        | 编成 `.exe` 同步运行，**跑完删除 .exe**                    |
| 任意          | 空 / 错误不可用 | **不管有没有标记**，只用 `drivers\hello.cpp` 编译 `.sys`    |

**错误代码绝不运行**：静态检查或编译探针没过的正文，既不会在用户态跑，也不会进内核，而是统一回退到只读的静默骨架出 `.sys`，日志打 `[FALLBACK]`。这正是"放在哪边都吃亏、为了防止定位错误"的处理方式。

### 那个 .cpp 是兜底，不是替换目标

`drivers\hello.cpp` 内容逐字如下，**只读，任何 `.ksrc` 都不覆盖它**：

```cpp
#include <ntddk.h>

static VOID SilentUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->DriverUnload = SilentUnload;

    return STATUS_SUCCESS;
}
```

`wdk.cfg` 可用 `KERNEL_TPL=` 改这个路径。有 `#SYSTEM` 且正文可用时，正文展开到独立文件 `build\<同名>.ksys.cpp`，`drivers\hello.cpp` 原封不动。

### 用户态产物放 `if\`，跑完删 .exe

无标记 + 正文可用 → 展开到 `build\<同名>.cpp` → 编出 **`if\<同名>.exe`** → `cmd /c` 同步跑完、stdout 回显到工具控制台 → **删掉这个 .exe**（连同展开的中间源码），日志打 `[CLEAN]`。

⚠️ 删的是**由 `.ksrc` 后来编译出来的那个 .exe**，不是双击打开的 `bin\KDrvBuild.exe` —— 后者永远留在原位。把临时 exe 隔离到 `if\` 文件夹，就是为了防止两个 exe 定位混淆。目录可用 `USER_EXE_DIR=` 改。

> `.ksrc` 本身**永不删除** —— 它既是源码也是触发凭证。用户态分支**不签名、不碰任何证书存储、不注册服务、不进内核**。

### 仓库自带示例

`watch\hello.ksrc` 是「`#SYSTEM` + 静默骨架正文」：首行标记，正文与 `drivers\hello.cpp` 逐字一致（已验证可编译可链接）。保存后正文**直接编出** `hello.sys` 并加载，`sc query KDrv_hello` 显示 `RUNNING` 即真内核态跑通。

- 把正文清空、只留 `#SYSTEM` 一行 → 改走 `drivers\hello.cpp` 骨架出 `.sys`
- 把正文改成语法错误 → 同样走骨架出 `.sys`，错误代码不运行
- 把 `#SYSTEM` 删掉、写一段 `int main` → 改成用户态，`if\hello.exe` 跑完即删

GUI 顺序不变：扫描进度条 → 正文可用性判定 → 检查 → 出二进制 → 运行进度条（内核段在前、用户段在后）→ 「运行完毕」确定框。

### 空正文 / 乱码为什么表现一样（跨轮占用坑）

空正文和乱码都会走 `[FALLBACK]` 选中**同一个** `drivers\hello.cpp`，也都会落到**同一个** `build\<同名>.sys`。所以"选哪份源码"这步其实是生效的；若两者都报错，根因不在选择逻辑，而在后面用选中的 `.cpp` 重出 `.sys` 这一步。

最典型的是跨轮占用：上一轮加载的 `KDrv_<stem>` 服务还持有 `build\<stem>.sys`，而编译阶段排在加载阶段之前，直接 link 覆盖会失败（`LNK1104` / 共享冲突）。现在 `BuildSys` 会：

1. 先 `UnloadSys` 释放旧服务句柄
2. link 到 `build\<stem>.linktmp`（不含 `.sys` 后缀，不干扰 setup Step 2 计数）
3. 新文件完整链成后才删旧 `.sys` 再 rename 替换

这样既不会留下半成品被误定位，也保证空正文、乱码、正常正文走同一条稳定出 `.sys` 的路。链接真失败时弹框首行给 `LINK FAILED`，控制台 `[DUMP]` 有 cl/link 全文。

---

## 混合目录的执行约定

`watch\` 里同时放多个 `.ksrc`、有内核有用户时，规则只有两条：

1. **内核态几个文件，就创建几个 `.sys`。** 严格 1:1，按 stem 命名：`watch\01_a.ksrc` → `build\01_a.sys`，服务名 `KDrv_01_a`。工具在编译后显式校验「内核文件数 == 实际产出的 .sys 数」，不等就报错停下；`setup.bat` Step 2/3/4 也是全编、全签、按总数验签。正文空或错误的用户态 `.ksrc` 会**兜底**成 `.sys`（静默骨架），可用正文才编成 `.exe`。
2. **其余（非内核态）按文件名排序依次执行。** 用户态 `.exe` 按 stem 字母序一个接一个同步运行，前一个跑完**删掉自己的产物**才跑下一个，日志打 `[ORDER] user i/N: <stem>` 与 `[CLEAN]`，不并发、不弹新窗口、不常驻、不残留 exe。

整轮调度是**分阶段批处理**，不是"一个文件走完再下一个"：

| 阶段  | 内容                                    |
| --- | ------------------------------------- |
| 扫描  | 全部 `.ksrc` 按 stem 排序，逐个定模式，打 `[PLAN]` |
| 检查  | 全员静态检查（按模式选 checker）                  |
| 探针  | 全员编译探针                                |
| 编译  | 内核出 N 个 `.sys`，用户态出 M 个 `.exe`；校验 N:N |
| 签名  | **只签内核态的 N 个**，共用本轮随机证书               |
| 运行① | 内核段：按序加载 N 个服务，一 `.sys` 一服务           |
| 运行② | 用户段：按序同步跑 M 个 `.exe`，每个跑完即删产物         |
| 收尾  | 「运行完毕」确定框，整轮只弹一次                      |

进度条按**文件总数**均分，两段连续递增不回退。任意一个 `.ksrc` 变动触发**整轮全量重跑**；GUI 下任一阶段失败即整轮中止并弹错误框，修好再保存重来。把内核段放在前面，也顺带消掉了"某个用户态 exe 死循环卡住后面驱动加载"那个坑。

---

## 文件结构（参考）

- `src\`：KDrvBuild 工具自身源码（含 `userland.cpp/h` 用户态分支）
- `drivers\`：静默骨架 `.cpp`（正文空 / 错误兜底才选中，只读、从不被覆盖）
- `watch\`：存放 `.ksrc`，首行 `#SYSTEM` + 正文可用性决定分派，工具自动监听
- `bin\`：主程序 `KDrvBuild.exe`（setup.bat Step 1 生成，不入库，**永不删除**）
- `build\`：生成的 .sys / .obj / `.ksys.cpp` 与用户态展开源码（不入库）
- `if\`：由 `.ksrc` 编译出的临时用户态 .exe，**跑完即删**（不入库）
- `*.linktmp`：link 阶段的临时 .sys 中间体，成功后替换即消失（不入库）
- `setup.bat`：六步初始化（不捆绑微软安装包）
- `cleanup.bat`：一键清理证书 / 关闭测试模式 / 重启
- `cert_state.txt`：本轮一次性证书的指纹与材料名（运行时生成，不入库）
- `KDrvTest-*.pfx` / `KDrvTest-*.cer`：运行时临时签名材料（不入库）
- `.gitignore`：排除私钥、证书与构建产物
- `CERT_ROTATION.md`：证书轮换机制与脚本契约
- `README.md`：本文档

---

## 总结

- ✅ 微软官方环境（VS2026 + WDK 10.0.28000.x）
- ✅ 官方测试签名模式（无绕过）
- ✅ 用户自行下载，仓库零捆绑
- ✅ 一次性随机证书 + 随机密码，仓库零密钥
- ✅ `#SYSTEM` 选择性分派：可用正文作 .sys 源码 / 无标记编 `if\*.exe` 跑完即删 / 空或错误正文只由静默骨架出 .sys
- ✅ 错误代码绝不运行；`drivers\hello.cpp` 只读，从不替换
- ✅ 失败时不再吞 cl/link 报错：弹框带首行摘要，控制台 `[DUMP]` 打全文
- ✅ 合法内核开发学习链路
