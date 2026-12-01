# Windows 兼容维护

现代发布线支持 Windows 10／11 x64。Windows 7 SP1 x64 采用单独的实验构建，定位为运行脚本的控制机；游戏运行在另一台电脑。该构建尚未在 Win7 实机验收，不能标注正式支持，也不能替换现代系统的环境包。现有现代版本不能通过替换 `dxgi.dll` 获得 Win7 兼容性。

## Win7 脚本控制端测试构建

- 采集卡使用 DirectShow，并需要设备厂商提供的 Win7 x64 驱动；远程画面使用 Win32 采集。
- KMBox Net、SendInput、内置任务与角色逻辑继续共用；Python 工坊使用独立的 Python 3.12.14 兼容发行版、PySide6 6.8.3 绑定和 Qt 6.8.5 Win7 回移植运行库。
- Rust 使用同一份源码与锁文件，以 `x86_64-win7-windows-msvc` 构建标准库；构建目录与现代目标分离。
- Win7 CPU 推理使用 OpenCV 5.0 DNN，复用配套 OCRv6 和声骸 ONNX 模型及同一预处理、后处理和检查点。现代目标仍使用原 OpenVINO 后端。旧 OCRv5 不作为 Win7 测试基准。
- Win7 测试界面不提供 DXGI 桌面复制和网页云游戏。自动更新暂时关闭，避免安装 Win10/11 包；测试包使用独立平台与环境标识。
- Qt 和 Python 采用社区兼容发行，必须连同全部运行库一起测试。不能用“32 位启动器”解决 64 位依赖或旧系统接口问题。

构建入口：`Build-Win7.ps1 -QtRoot <现代 Qt 6.8 SDK>`。SDK 只用于编译，测试包由 `tools_release/prepare_win7.py` 配入已固定来源和哈希的 Win7 运行库，不修改现代依赖。`tools_release/audit_win7_binaries.py` 检查架构、子系统版本和已知新接口静态导入，结果仍不能代替实机验收。

测试者先在独立目录运行 `Win7-Loader-Check.exe`，再启动主程序。测试机至少为 Win7 SP1 x64，并核对 KB2670838、KB3063858（或 KB2533623）和 UCRT 更新；N/KN 版本还需要对应的媒体组件。加载器检查只读系统信息、加载包内基础运行库并生成日志，不连接采集卡，也不发送键鼠输入。

参考实现：[Qt Win7 回移植](https://github.com/crystalidea/qt6windows7)、[Python 兼容发行](https://github.com/adang1345/PythonVista)、[Rust Win7 目标](https://doc.rust-lang.org/rustc/platform-support/win7-windows-msvc.html)。

## 两套构建，共用业务逻辑

主版本继续使用当前运行库。Win7 版单独固定界面、推理和 Python 运行库，在平台接口层处理差异；每日任务、战斗状态、队伍识别和 KMBox 协议继续共用实现。

| 部分 | 当前状态 | Win7 适配内容 |
| --- | --- | --- |
| 界面 | 现代 Qt 运行库 | Qt 6.8 SDK 编译，固定 Qt 6.8.5 Win7 回移植库；二级界面仍需 Win7 实测 |
| Rust | `x86_64-pc-windows-msvc` | 已单独构建 `x86_64-win7-windows-msvc` 标准库与内核，不混用主版本静态库 |
| 系统 API | 源码中的线程名称和 DPI 接口已改为按能力动态调用，缺失时使用系统 DPI | 继续检查主程序、插件和运行库的导入表，移除强制依赖的新系统接口 |
| 视频采集 | 主版本含 DXGI、Win32、DirectShow、Media Foundation 和浏览器 WebRTC | Win7 首版以 Win32 和驱动支持的 DirectShow 采集卡为目标。Media Foundation、网页云游戏需要单独适配与验收。 |
| 输入 | SendInput、KMBox Net | 验证坐标、按住／释放、网络回复、暂停和异常释放；不改变连招时序 |
| OCR 与模型推理 | OpenVINO，PP-OCRv6 small | OpenCV 5.0 DNN CPU；共用模型、字典与图像处理；开发机回放已通过，Win7 性能待测 |
| Python 工坊 | Python 3.12；项目与 ok-script 要求 Python 3.11 以上 | 固定 Python 3.12.14 兼容发行与 PySide6 6.8.3，保留同一工坊 API；完整包仍待 Win7 验收 |
| 更新 | `win10-11-x64` 固定环境与累计应用包 | Win7 采用独立环境标识，测试版禁用在线升级，防止装入现代运行库 |

## 发布前验收

首次 Win7 版本必须在干净的 Win7 SP1 x64 环境完成验证，不能仅凭 Windows 11 上编译通过或静态扫描结果发布。

1. 完整解压后启动：主程序、Qt 插件、推理库和便携 Python 均能加载，不依赖开发机环境。
2. Win32 画面采集、分辨率缩放和预览；采集卡另用真实设备及对应 Win7 驱动验证。
3. 同一批每日页面、队伍头像、战斗血条和 OCR 样本的离线回放，对比现代版识别结果。
4. KMBox 与 SendInput 的输入、暂停、异常释放和重连。普通任务结束后，实时触发仍按原有生命周期工作。
5. 工坊联网刷新、缓存离线导入、内置／工坊切换、通用脚本与活动流程。新版 Python 语法不兼容时给出具体原因，不得标记为“已兼容”。
6. 定时任务、个人配置保存及重新启动；确认测试版无法安装现代更新。以后开放 Win7 更新时，另行验收下载、校验、替换与回滚。

Win7 运行库固定后，普通任务修复仍从同一份业务代码构建两个版本。涉及依赖、采集、输入、模型或更新器的变更必须重新执行对应平台验收；缺少 Win7 验证的产物继续标为实验版，不替代可用的 Win7 正式包。

首个 Win7 完整包验收前，主版本继续按原流程发布，并保持当前系统要求；准备阶段的接口回退不等同于已经支持 Win7。

源码检查可运行 `python tools_release/audit_win7.py --check-optional-apis --output win7-audit.json`。该工具列出当前依赖、Python 3.8 语法和标准库审查项，并阻止重新引入清单中的新系统 API 直接调用；它不会检查全部传递依赖，也不能证明完整包可在 Win7 运行。

具体测试步骤见 [Win7 测试记录](win7-testing.md)。Python 3.8 扫描项仅供旧迁移方案参考，当前实验包使用上文固定的 3.12 兼容发行，不以通过 3.8 语法扫描作为验收条件。

## 依据

- [Qt 6.8 的 Windows 支持范围](https://doc.qt.io/qt-6.8/windows.html)：从 Windows 10 1809 起。
- [Rust Win7 目标](https://doc.rust-lang.org/rustc/platform-support/win7-windows-msvc.html)：Tier 3，不提供预编译标准库，需自建工具链或标准库。
- [Python Windows 支持](https://docs.python.org/3.12/using/windows.html)：官方 Win7 路线停留在 Python 3.8，当前工坊环境不能直接照搬。
- [DXGI 桌面复制](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgioutput1-duplicateoutput)：Win7 平台更新上的 `DuplicateOutput` 返回 `E_NOTIMPL`。
- [线程名称接口](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-setthreaddescription)：`SetThreadDescription` 从 Windows 10 1607 起提供，需保留可选调用路径。
