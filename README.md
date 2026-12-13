# OKWW双机版 · OKWW-DualPC

我做这个双机版，是想把《鸣潮》的画面识别和键鼠控制放到另一台电脑上。游戏机照常运行，副机用采集卡读画面，通过 KMBox Net 发键鼠输入。只有一台电脑也能用，可以选 DXGI 采集和 SendInput；需要玩网页端云·鸣潮时，有独立的采集入口。

目前能跑每日任务和常用副本。刷声骸可以指定副本和轮数，自动战斗可以按队伍换用内置连招或工坊脚本。主程序和内置连招用 C++，界面用 Qt 6，工坊脚本在独立的 Python 进程里运行。

当前公开预览版是 [0.2.0-beta.175](https://github.com/xueyuannnn/okww-dualpc/releases/tag/v0.2.0-beta.175)，支持 Windows 10／11 x64。这版主要修了队友倒地确认和切人超时。第一次安装需要固定环境包和累计更新包，已有匹配环境只用更新后者。

项目基于 [OK-WW](https://github.com/ok-oldking/ok-wuthering-waves)、[OK-WW Enhanced](https://github.com/zzc-tongji/ok-ww-enhanced) 和 [ok-script](https://github.com/ok-oldking/ok-script) 开发。

## 下载与安装

| 下载 | 用途 |
| --- | --- |
| **[① 固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)** · 约 625 MB | 首次安装下载一次，包含运行库、Python 和识别模型 |
| **[② beta.175 累计更新包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/v0.2.0-beta.175)** · 约 22 MB | 程序、脚本和界面资源；每个版本只需安装这一份 |
| [其他版本](https://github.com/xueyuannnn/okww-dualpc/releases) · [使用说明](docs/usage.md) · [问题反馈](https://github.com/xueyuannnn/okww-dualpc/issues) | 源码和校验文件在对应版本的 Assets 中 |

**首次安装**：下载①和②，将两个 ZIP 内的 `OKWW-DualPC-full` 文件夹合并解压到同一个位置，运行其中的 `OKWW-DualPC-Native-Dev.exe`，无需另装 Python。

**已有软件**：从托盘退出，备份 `native-full-data`，再将增量包中 `OKWW-DualPC-full` **里面的全部内容**复制到旧版 EXE 所在目录，替换同名文件。不要只复制 ZIP，也不要多套一层文件夹。之后可在「关于 → 检查更新」更新。如果提示缺少 Python 脚本环境，请重新解压固定环境包和增量包，再迁入备份的配置。

增量包以固定环境为基准，可跨版本安装，不需要逐版更新。环境标识为 `win10-11-x64-67a1e8aae098`；运行库或模型变化时会另发环境包，并在版本说明中注明。每个版本的发布页都附有对应环境链接。

![任务界面](docs/images/tasks.png)

## 主要功能

网页云游戏：先在双机设置点击「打开云游戏浏览器」，登录并进入游戏后再点「开始」。登录状态保留，启动任务时复用专用窗口。

- **采集与输入**：采集卡、DXGI 单机模式、DXGI 远程模式和网页云游戏四种采集方式，KMBox Net、SendInput 两种输入方式。选中后展开对应设置，支持设备参数检测和鼠标移动测试。参数自动保存，连接时应用。
- **自动战斗**：识别当前队伍，支持 58 名内置角色，按队伍选择内置连招或 Python 工坊连招。运行栏显示队伍、当前角色和代码模式。
- **每日任务**：优先完成每日目标并领取奖励，再清理剩余体力、聚落和周常；缺少声骸时可先刷残像聚落。支持体力补充、任务重试与中断恢复。
- **副本循环**：4C 声骸、无音区、凝素领域、模拟领域和高级技能材料。4C 可设置副本顺序、起始分类与位置、每个副本的轮数。
- **周常乐园**：设置流派偏好，按推荐标记和品质选卡，检查战斗技能，商店购买时保留指定数量的货币。
- **限时活动**：拉海洛方块·逆转、第二索拉：未名之梦。从对应活动页开始，使用当前选择的采集和输入设备。
- **声骸管理**：声骸合成、强化调谐和主属性重构。
- **角色工坊**：按队伍、作者和版本查找方案，查看三人头像和使用说明；导入、编辑、导出队伍代码，定期同步代码库，已下载内容可离线使用。
- **脚本与录制**：编写 Python 任务，录制预览区域内的键鼠操作，设置次数或持续循环，导入导出 `.okscript` 脚本包；提供中文动作模板和图片标注工具。
- **任务管理**：图形化参数、运行阶段与进度、定时计划、实时触发、日志、通知和已保存账号的多账号日常。可为不同账号设置独立每日参数，体力魔方按账号每天最多 4 个。实时触发的开关与参数修改后自动保存。
- **画面预览**：等比显示、独立窗口、窗口置顶；预览帧率可选 30 / 60 / 120 / 144 / 165 / 240 / 无限制。
- **软件更新**：「关于」页可检查 GitHub 新版本并查看摘要。下载匹配固定环境的累计增量包，在原目录更新并保留个人配置。也可在此打开当前使用的配置目录。

## 运行方法

按上方步骤合并环境包与增量包后运行。GitHub 提供的是普通包，不含个人配置；首次启动会创建 `native-full-data`。源码 ZIP 用于开发，不能直接运行。

1. 在游戏机打开鸣潮，确认采集卡能收到游戏画面。
2. 打开「双机设置」，点击「检测设备与参数」，选择采集卡、图像格式、分辨率和帧率。默认使用 NV12，驱动支持时也可选择 RGB24。
3. 选择输入方式。使用 KMBox Net 时填写地址、端口和 UUID；使用 SendInput 时，运行时保持目标窗口在前台。连接后可点击「测试移动」检查鼠标输出。
4. 在「实时触发」启用需要的功能，再点击「双机设置」右上角的「开始」。也可以在「任务」页直接开始指定任务，软件会先连接设备。
5. 按 **F9** 全局暂停或继续自动操作。普通任务完成，或在任务页点击「暂停」「停止」后，已启用的实时触发继续运行；双机设置右上角「停止」才结束线程并断开设备。准备期间可点击「取消启动」。

只看画面或测试盒子时，展开「双机设置 → 设备调试」，选择「仅连接预览」。退出软件请右键系统托盘图标，选择「退出」。

[使用说明](docs/usage.md) · [设备与预览](docs/devices.md) · [角色代码工坊](docs/workshop.md) · [脚本与模板](docs/scripts.md)

## 设备支持

| 模块 | 支持范围 |
| --- | --- |
| 系统 | Windows 10／11 x64；不支持 Windows 7／8.x |
| 视频采集 | 采集卡（DirectShow、Media Foundation）、DXGI |
| 键鼠输入 | KMBox Net、本机 SendInput |
| 图像参数 | 按采集卡驱动枚举结果选择 |
| 预览帧率 | 独立于采集帧率设置 |

Win7 SP1 x64 兼容版正在准备，当前完整包仍不可用于 Win7；进度与功能范围见 [Windows 兼容维护](docs/windows-compatibility.md)。

DXGI 默认采集主显示器，可在视频采集的高级设置中选择显示器或窗口。窗口采集需保持可见、未遮挡，完整位于同一显示器内；改变窗口尺寸后重新连接。采集帧率可跟随显示器刷新率，也可选择或输入 1–1000。建议使用 16:9 游戏画面。

在采集方式中直接选择「DXGI 单机模式」或「DXGI 远程模式」，启动时不再弹窗。单机模式使用清晰画面参数，远程模式保留压缩容错；内置连招和 Python 工坊共用这项设置。

SendInput 默认向当前前台窗口发送输入，运行时将游戏或远程窗口放在前台即可；指定窗口放在高级设置中，选定后该窗口需保持前台。配合远程窗口使用时，输入能否传到游戏机由远程软件决定。程序权限需与目标一致，部分游戏可能不接收软件输入。采集卡支持 NV12、RGB24 和相应的设备驱动模式。

采集卡列出的帧率是驱动支持的模式，实际收帧率请以软件状态栏为准。预览帧率、采集帧率和游戏帧率分别设置。

## 工坊与脚本格式

| 文件 | 导入位置 | 用途 |
| --- | --- | --- |
| `.zip` | 角色代码 | OK-WW / OK-WW-E 标准 Python 队伍包 |
| `.okww-team` | 角色代码 | 按本项目接口编译打包的 C++ 队伍模块 |
| `.okscript` | 脚本 | 通用 Python 任务及资源 |

单独的 `.cpp`、`.c` 文件和任意 DLL 不能作为队伍包导入。工坊使用原有角色接口；依赖额外 Python 库、直接调用本机键鼠或使用尚未支持角色的代码，需要单独适配。

切换代码前先暂停任务。切回内置连招会保留导入副本，之后可以再次启用工坊代码。切换在后台完成，界面会显示进度；首次加载工坊环境需要稍等。

请只导入可信代码，Python 工坊进程具有普通进程权限。自动同步只更新代码库，导入后才会更改当前队伍。

## 问题反馈

联系邮箱：[lidada0202@gmail.com](mailto:lidada0202@gmail.com)。软件「关于」页也可复制地址或打开邮件客户端。

反馈时请附上软件版本、任务名称、采集卡与盒子型号、复现步骤和相关日志。工坊问题请同时说明队伍、方案作者及版本。发送前请检查并隐藏设备凭据和个人信息。

当前为预览版，不同采集卡、盒子固件和游戏版本的表现可能不同。模块与离线测试不能替代实际设备和游戏内测试。

## 开发

项目以 Cargo 工作区组织，`okww-core` 使用 Rust 1.100.0。Qt 6 桌面界面和 Windows / 图像 SDK 绑定使用 C++20，Python 负责兼容现有工坊、通用脚本和活动流程。完整包包含运行环境。

| 目录 | 职责 |
| --- | --- |
| [`crates/okww-core`](crates/okww-core/) | 业务内核、角色策略、任务流程、设备控制与协议 |
| [`native/ui`](native/ui/) | Qt 页面与控件 |
| [`native/platform`](native/platform/) | Windows、采集与输入接口 |
| [`native/host`](native/host/) | SDK 对象和 Rust 调用边界 |
| [`workshop`](workshop/) | Python 工坊与通用脚本执行入口 |
| [`tests/parity`](tests/parity/) | 行为一致性对照数据 |

`src/`、`dualpc/` 与 `vendor/ok-script/` 保留工坊依赖的 Python 导入接口。构建与测试见[开发说明](docs/development.md)。

```powershell
cargo fmt --all --check
cargo clippy --workspace --all-targets --locked -- -D warnings
cargo test --workspace --locked
```

桌面程序构建：

```powershell
.\Build-Native.ps1 -QtRoot C:\Qt\6.8.3\msvc2022_64 `
    -OpenCvRoot C:\SDK\opencv\build -OpenVinoRoot C:\SDK\openvino -Test
```

个人配置保存在程序旁的 `native-full-data/`。更新前建议备份此目录，请勿将其中的设备配置、导入队伍和日志提交到公开仓库。

## 相关项目

- [OK-WW](https://github.com/ok-oldking/ok-wuthering-waves)：原版鸣潮自动化项目。
- [OK-WW Enhanced](https://github.com/zzc-tongji/ok-ww-enhanced)：任务与角色扩展，[版本发布](https://github.com/zzc-tongji/ok-ww-enhanced/releases)。
- [ok-script](https://github.com/ok-oldking/ok-script)：Python 自动化框架。
- [角色工坊镜像](https://github.com/yamadafz/ok-ww-char-code)：社区保存的原工坊快照，当前默认同步来源。

来源版本和组件许可见 [THIRD-PARTY-DUALPC.md](THIRD-PARTY-DUALPC.md)。

## 许可

本项目免费开源，应用代码遵循 [AGPL-3.0](LICENSE.txt)。第三方代码和游戏素材保留各自的许可与版权。

本项目与游戏官方无关联。使用自动化功能可能带来账号风险，请了解游戏相关规则后使用。
