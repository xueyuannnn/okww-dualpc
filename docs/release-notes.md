## 0.2.0-beta.175

- 优化“无复苏药时队友阵亡试切确认”逻辑：切人冷却期内不再清零连续倒地计数，将触发条件调整为连续检测到 `2` 次且持续满 `1.0` 秒；若试切后成功切出确认队友存活，为该位置增加 `5` 秒防重复冷却以减少实战误触发；若常规切人达到超时上限，优先检查复活弹窗与倒地确认，避免直接报“角色切换超时 / 本轮连招中断”。

## 0.2.0-beta.174

- 为 4C、副本、聚落、每日任务等单场任务战斗（不影响矩阵、深塔、海墟与纯自动战斗）新增“无复苏药时队友阵亡试切确认”：当后台队友连续 `1.0` 秒以上处于倒地状态且当前切人冷却已转好时，主动试切一次；若弹出复苏弹窗或 `1.2` 秒内仍切不过去，则确认阵亡并触发退本去锚点免费复活，若成功切出则继续正常战斗。

## 0.2.0-beta.173

- 优化每日任务页面扫描：活跃度已满（`>= 100`）时不再从头到尾拖动滚动条全表翻页，直接读取首页并进入后续领取/体力流程；未满需要向下找“体力/声骸”项时单步翻页等待由 `0.5` 秒缩短为 `0.25` 秒。
- 安全提升鼠标操作频率：保持“先等停稳再按下、先松开再移动”的硬顺序不变，将双机/远程默认停稳等待由 `120ms` 调至 `70ms`、归位等待由 `50ms` 调至 `25ms`、点击按住最短时间由 `40ms` 调至 `25ms`。

## 0.2.0-beta.172

- 将聚落进战与战后复战的双帧防抖确认间隔由 `0.15` 秒调整为 `0.3` 秒，若 `0.3` 秒后未持续确认战斗状态则继续往前走入聚落中心，避免刚传送落地路过背景误闪进战导致重传。

## 0.2.0-beta.171

- 缩短战斗收尾阶段的重锁等待超时（默认 `1.5s` 调整为 `0.9s`），减少清怪后反复按中键确认导致的退战拖延。
- 切人时若当前非治疗角色协奏进度已达 `85%` 及以上但尚未满格，先补充最多两次短普攻尝试攒满变奏再切人，避免差一点满协奏提前切走丢失延奏/变奏 buff。

## 0.2.0-beta.171

- 退战补锁循环中若敌人血条连续消失超过 `1.2` 秒直接提前退出，解决结束战斗时有时仍按中键多拖 5–10 秒的问题。
- 协奏圆环识别增加 HUD 外圈 4 白色刻度点校验（非纯黑合成场景至少看到 3 个刻度才读数）及环芯防背景透色校验，减少大招过场与满屏特效期间误判满协奏。
- 切人逻辑优化：非奶妈协奏 `>= 0.85` 未满时最多多打 `0.6` 秒普攻攒满变奏再切，切人等待中继续刷新 `has_intro`；新增无变奏常规切人 `2` 秒最短在场保护，并加入主 C 离场超 `25` 秒拉回及 `40s / 70s` 防饿死保底。

## 0.2.0-beta.170

- 修复锁定图标在彩色匹配已偏向“未锁定”时因灰度分数微弱反超导致误判锁定的问题。
- 为聚落进战与战后复战判定增加双帧防抖确认，避免空地背景色偶发闪判触发打空气；同时保持战斗中脱战逻辑不变。
- 取消每日聚落战斗中每帧抢按 F 吸声骸及中途强行断战传走，改为整场打完后统一结算吸收；战后或回传时完成吸收交互或看到左侧掉落提示均计为已吸收（不以书页进度满顶替）。
- 每日聚落保留打完未吸到时直接点击原聚落回传检查一次的兜底，回传仍未吸到则标记本轮已处理并顺延下一个未满进度的聚落，不再反复传送第一个聚落循环。

## 0.2.0-beta.169

- 取消 4C（战歌重奏、讨伐强敌）序号的 9/20 固定上限，改为与无音区一致的无上限纯数字输入；若填的序号超出当前列表实际数量，滚到底部确认无新行后立刻停止并明确提示。
- 为副本内退出小门图标补充云游戏流式压缩画面的容错识别，确保副本内启动 4C 时稳定先退本再传送。
- 在“中断自动继续”恢复流程中补充“确认离开”二次弹窗的识别与自动确认兜底，避免卡在退本确认框直到超时。

## 0.2.0-beta.168

- 优化网页云游戏视频采集稳定性：彻底移除慢速整页 PNG 截图兜底，未进入游戏前低开销静默等待，识别到游戏视频流或内嵌画布后再开始 30 FPS 捕获，并释放解码期间的通信锁、保留采集喘息间隔。

## 0.2.0-beta.167

- 修复云游戏及流式压缩画面下打完无音区后因领奖图标与交互按钮发虚偏暗导致识别不到、原地卡住 60 秒报错的问题。

## 0.2.0-beta.166

- 修复战斗中或刚执行过按键/普攻后，自动锁定与战中补按中键被全局输入间隔冷却静默吞掉导致无法锁定目标的问题。

## 0.2.0-beta.165

- 完成近期高频问题的自动化回归测试固化（补充体力兑换遮罩层自动点击关闭、战中防抖补锁在连续确认锁定后停手两项回归用例）。
- 完善 `.gitattributes` 统一换行规则并清理发布说明脚本中残存的旧内核描述文案。

## 0.2.0-beta.164

- 修复每日聚落战斗退出后若场上仍可直接接战（已识别并锁定目标）时未直接继续打、反而去翻索拉指南重新传送聚落的问题。
- 修复预览窗口“显示识别监控”缺少锁定目标、敌人血条、当前角色等实时数据的问题：直接复用战斗与状态判断已产出的识别结果推送到监控浮层，不额外开启新的识别实例。
- 修复补充备用体力或使用结晶溶剂后弹出“获得 · 点击空白处继续”遮罩层导致无法读取体力、卡在结算界面的问题。

## 0.2.0-beta.163

- 为 4 类采集入口（采集卡采集、DXGI 远程模式、网页云游戏、原版单机）分别提供独立的“文字识别线程”配置项（采集卡与 DXGI 远程默认 4 线程，原版单机与网页云游戏默认 2 线程，均可在 1～16 线程间自由调节），切模式或启动任务时自动生效。
- 新增同帧同区域 OCR 结果缓存，避免在同一画面里重复识别相同区域造成额外开销。

## 0.2.0-beta.162

- 优化掉帧场景下的战斗锁定稳定性：放宽进战前中键防抖间隔至 `0.35s` 避免卡帧连按取消锁定；开战未锁时只需 2 帧确认即快速发起首次补锁，并将战中补锁窗口延长至 `12s` 以覆盖开场动画与掉帧期。

## 0.2.0-beta.161

- 修复共鸣技能穿插普攻后未更新节流时间戳导致连发 E 的问题，并为爱弥斯常规分支补充 1 秒共鸣节流，保持标准打法流程同时杜绝狂按 E。
- 加速鼠标定位与界面点击操作频率：将点击后光标归位等待由 200ms 缩短至 60ms 并清除冗余定位等待，将界面点击按住耗时收紧至 60ms 上限，同时开放设置页定位等待下限至 0.02 秒。

## 0.2.0-beta.160

- 优化爱弥斯 E 技能连发节流与林奈大招释放等待，减少非预期频繁 2/3 互切与漏大。
- 提升副本列表滚动定位响应与每日无音区/其它副本的结算领奖、退出衔接速度，同时保持列表重叠行与识别稳定。
- 针对带目标坐标的界面点击，在松开后等待 200ms 自动将光标移回左上角，防止按钮悬停高亮或浮窗遮挡新界面识别。

## 0.2.0-beta.159

- 统一全模式战斗锁定与防抖补锁状态机（`session_cpp.cpp`）：保留出场防无敌等待，将副本默认进战等锁超时收紧至 `1.5s`，并在开战初期加入连续确认防误触的中键补锁（连续无锁帧 + ≥`0.7s` 且帧推进后补按，连续多帧确认锁定后自动停手，防止卡帧双按取消锁定）。

## 0.2.0-beta.158

- 修复 `session_cpp.cpp` 中 `WaitHudRestore` 在自动战斗任务下误用 15 秒超时（应为 `AutoTask ? 1.5 : 15.`）导致的 HUD 恢复长卡顿问题。
- 修复战斗初次进入（`!Engaged -> Engaged`）未初始化 `CombatState = 2` 与 `LastEvidenceAt` 导致的瞬时丢证据退战问题。
- 补全 `beta.156`–`beta.158` 发布说明并保留各版本独立构建归档。

## 0.2.0-beta.157

- 修复纯 C++ 迁移中 `targetEnemy()` 循环内漏判 `engaged &&` 导致刷 4C 靠近 Boss 仅见血条未锁定就提前进战的问题（先按中键等待锁定图标，超时后才按血条兜底）。
- 同步修复 `bookRowSimilarity()` 角色列表单字 OCR 漏字导致的周本/4C 选本滚动卡死问题。

## 0.2.0-beta.156

- 修复纯 C++ 迁移后 `GaugePhoebeAnalyze` 菲比能量条参数缺失、`execWait`/`execUntil` 轮询间隔异常、`UpdatePortraits`/`SwitchHealer` 递归与 `RethrowHandled` 空指针检查。

## 0.2.0-beta.155

- 完成内核从 Rust 到纯 C++ 的全面迁移并移除 Rust 依赖，同时继续保持原有的 22 MB 增量包更新机制。
- 对齐 `dualpc/` 原版 Python 识别与运行逻辑，恢复无体力登录弹窗勾选、备用体力补充、Esc 重开及中键自动锁定等行为，仅保留采集卡场景所需的夏空音律条色相容差与莫宁空中闪避去抖两项适配。

## 0.2.0-beta.144

- 修复云游戏浏览器模式下 C++ 盒子状态缺少 `buttons` / `keys` / `modifiers` 导致 Python 工坊战斗脚本抛出 `KeyError: 'buttons'` 的问题。
- 浏览器输入状态现在与硬件键鼠通道一致，返回当前按下的鼠标键、按键和修饰键。
- 工坊输入包装层兼容旧版宿主：宿主不返回按住状态时由本地维护，避免战斗中断。

## 0.2.0-beta.143

- 修复体力魔方弹窗库存被误读为备用体力增加的问题。只有一侧恰好增加 60、另一侧不变且总数恰好增加 60 时才视为补充成功。
- 魔方库存减少作为消耗成功的权威证据；库存未变且体力未增加时释放当日预留次数，避免同日后续操作被永久阻塞。
- 15:34 现场遗留的待确认记录已在个人版配置中重置。

## 0.2.0-beta.142

- 修复前一日待确认的体力魔方记录在 04:00 日切后仍阻塞新一天的问题。同一天继续核对库存与体力变化，防止重复使用。
- 每日活跃度只点已达到的最高里程碑，一次领取该档及以下已解锁的奖励。

## 0.2.0-beta.141

- 预览识别监控以独立的 500 毫秒定时器刷新。诊断记录使用运行中程序的版本。

## 0.2.0-beta.140

- 画面预览和独立预览新增「显示识别监控」。显示当前角色、锁定、血条、协奏、技能和每日体力等读数，暂时读不到时显示「未识别」。

## 0.2.0-beta.139

- 协奏环暂时读不到时标记为未知，避免把空白画面当成已确认结果并记住错误元素。
- 工坊使用标准技能区域与白色参数时，调用内置技能取色。按当前采集方式使用原生或允许压缩容差的读数。

## 0.2.0-beta.138

- 刷 4C 声骸时，在战斗收尾前保留本轮已识别到的成功或失败结算。提示消失后仍可正常继续本轮流程。

## 0.2.0-beta.137

- 副本双倍领奖后，识别同时显示「挑战成功」「退出副本」「重新挑战」的结算页。连续两张新画面确认后继续每日任务，避免重复扣体力。
- 备用体力兑换时识别实际确认按钮，点击一次后等待余额变化。

# 0.2.0-beta.136

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 副本领奖后核对奖励页面或体力变化。画面闪过、读数不明时保留待确认状态。

# 0.2.0-beta.135

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 索拉指南连续滚动时保留鼠标位置，等待列表稳定后按行进入。修复战歌重奏单人难度页识别。
- 预览支持点击取色，可比较不同格式在同一位置的 RGB 值。RGB24 采集共用单机的颜色基线。

# 0.2.0-beta.134

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 战歌重奏支持「推荐等级」列表和只有「单人挑战」的副本页。确认所选难度高亮后再进入编队。

# 0.2.0-beta.133

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 内置和工坊切人时，等待两张新画面确认重按条件。重试沿用原目标。
- 切人耗时统计只记录已确认的登场。

# 0.2.0-beta.132

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 采集卡新增 RGB24。按所选格式列出分辨率和帧率，战斗识别按实际格式加载颜色配置。
- 中断恢复新增任务报错重试，默认等待 10 秒，重试 5 次。等待时间和次数可调。
- 战歌重奏选难度后等待编队画面，确认进入编队再点击开始挑战。
- 内置和工坊用新画面确认切人。补体力结果待确认时保留现场。

# 0.2.0-beta.131

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 内置和工坊按同一帧读取队伍、锁定和敌人血条，减少战斗识别的重复查询。

# 0.2.0-beta.130

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 角色工坊与内置共用战斗画面识别。统一锁定、敌人血条、协奏和通用技能状态，切人时短暂掉帧会等待队伍栏恢复。

# 0.2.0-beta.129

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 每日任务遇到体力魔方识别失败时会先尝试恢复，并在确认补充后核对体力和库存。

## 0.2.0-beta.128

- 每日任务消耗体力后，如果进度暂未更新，会先刷新并复查，确认进度后再继续刷取。

# 0.2.0-beta.127

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 拉海洛方块会先把列表边缘的关卡移入可点击区域，核对关卡与难度后再开始挑战。

## 0.2.0-beta.126

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉「漂泊的终点」在远程画面上点不到传送确认的问题。抵达附近后会显示与守岸人的距离，提示继续交谈。

## 0.2.0-beta.125

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉追踪「漂泊的终点」时，可从任务日志前往附近信标。到达后会显示与守岸人的距离，并提示交谈。

## 0.2.0-beta.124

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 养成目标选中声骸套装后，现在会从同一行进入对应无音区。目标在列表底部时也能正常挑战和领奖。

## 0.2.0-beta.123

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 养成目标刷技能材料时，选好队伍后会继续挑战，领奖后会核对对应材料的进度。
- 养成目标里的残像聚落现在沿用独立聚落任务的战斗、拾取和退出流程。

## 0.2.0-beta.122

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉可在结局阶段的保存提示处继续任务。

## 0.2.0-beta.121

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉可从黑海岸提示页继续。回到活动大厅后检查奖励，并提示当前旅程的下一步。

## 0.2.0-beta.120

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 云·鸣潮同步 4C 重开恢复。启用自动传送时，重开失败会尝试返回同一副本，并保留已完成轮数。
- 云·鸣潮同步编队按钮和周常乐园的压缩画面识别，等待特殊事件确认后再继续。

## 0.2.0-beta.119

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉右侧剧情选项的 F 提示未被文字识别时，任务无法继续的问题。

## 0.2.0-beta.118

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复 4C 副本多轮刷取时，上一轮结束后可能跳过再次挑战的问题。

## 0.2.0-beta.117

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复 UU 模式下副本地图详情遮住常规地图控件时，任务无法返回大世界的问题。

## 0.2.0-beta.116

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 模拟领域和凝素领域按画面选择单人挑战，确认进入编队后再开打。
- 修复 UU 统计浮层压暗滚动条后，无音区列表到底仍提示未确认的问题。

## 0.2.0-beta.113

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 原版单机自动定位鸣潮窗口，提供 WGC、WGC HDR 和 BitBlt 截图，以及 PostMessage、Pynput 前台输入。
- 单机采集、识别分辨率和键鼠设置单独保存。
- 包含 beta.112 的无音区末项选择修复。

## 0.2.0-beta.112

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 每日任务和无音区单独任务选择最后一项时，会先滑到底，等列表停稳后再进入副本。

## 0.2.0-beta.111

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 点击副本后若列表未切换，核对原分类和副本位置后重试一次。仍未进入时，诊断记录保留副本名称和按钮坐标。

## 0.2.0-beta.110

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 鼠标遮住「活跃度」页签时，每日任务也能通过下方奖励和目标列表认出页面。
- 多账号日常只跑当前账号时，会确认已回到大世界再结束。

## 0.2.0-beta.109

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 每日活跃度达到 100 后也会翻页领取新完成的目标，核对后回到原来的列表位置。
- 多账号日常只跑一个账号时，直接使用当前登录的账号。

## 0.2.0-beta.108

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉遇到课程过场会等待播放，识别到倍速提示时按 Ctrl 加速。

## 0.2.0-beta.107

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉遇到可选刮奖时会退出并继续旅程。
- 修复地图上校庆入口紧邻中央广场时漏选校庆的问题。
- 修复旅程节点解锁提示偶尔认不出确认按钮的问题。
- 修复第二索拉只看奖励首屏就判定完成的问题。现在会滚动核对列表底部的奖励。
- 从命令行启动任务并指定结束后退出时，任务出错也会保存诊断并退出。

## 0.2.0-beta.106

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 多账号日常完成设定的账号数后正常结束。
- 修复第二索拉在「可以进行『货品整理』了！」提示出现时卡住的问题。

## 0.2.0-beta.105

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复内置自动战斗反复切换倒地队友的问题。只剩一人时，会用场上角色继续打。

## 0.2.0-beta.104

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉奖励页被性能叠层遮挡时，无法确认领奖状态或返回菜单的问题。

## 0.2.0-beta.103

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复周常乐园卡在阶段目标弹窗，以及商店商品识别不完整的问题。
- 声骸合成先确认游戏的融合提醒，避免误点「智能弃置」。

## 0.2.0-beta.102

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复采集卡模式下拉海洛方块卡在普通棋盘、L 形方块识别错误，以及重玩后的收尾问题。

## 0.2.0-beta.101

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复养成目标漏读材料数量的问题。按材料所在行定位挑战按钮，避免列表顺序变化时点错。

## 0.2.0-beta.100

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复每日声骸目标的计数出现在标题下一行时，已达成仍被判为待完成的问题。

## 0.2.0-beta.99

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复远程编队页受到鼠标指针和串流叠层影响时，无法识别「开启挑战」的问题。

## 0.2.0-beta.98

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 4C 副本确认胜利后，走动和模型搜索只找声骸，避免途中误触发工坊连招。

## 0.2.0-beta.97

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 刷 4C 在确认最后一轮副本胜利后直接收尾，避免战后重新触发连招。

## 0.2.0-beta.96

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- Python 工坊在确认开战时重置连招，待机和战后拾取期间不再反复重置。

## 0.2.0-beta.95

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复养成目标页已打开却被误判的问题，聚落进度读不全时会重新识别。
- 索拉指南兼容「残象聚落」的显示文字。

## 0.2.0-beta.94

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 刷声骸时先确认「吸收」已选中，按键后用新画面核对拾取。每轮记录确认结果。
- 修复讨伐强敌遇到短金色血条时提前结束战斗的问题。副本要确认胜利后才计轮。

## 0.2.0-beta.93

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复远程循环刷声骸退出副本后，因性能叠层遮挡小地图而长时间等换关的问题。
- 声骸重构会区分「暴击」和「暴击伤害」，当前主属性不明确时停止。

## 0.2.0-beta.92

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复声骸合成把其他数量误认为选满一批的问题。

## 0.2.0-beta.91

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复性能叠层遮挡小地图时，梦魇巢穴已退出却误报失败的问题。

## 0.2.0-beta.90

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- UU 等远程窗口只提供黑帧时，自动等待画面恢复并按需重建采集。

## 0.2.0-beta.89

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复 DXGI 和 Win32 跟踪远程窗口时，切回 16:9 全屏后采集无法恢复的问题。

## 0.2.0-beta.88

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 战歌重奏刷声骸完成后自动退出。远程串流漏掉首次点击时，重新识别退出确认框后补点一次。

## 0.2.0-beta.87

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 战歌重奏刷声骸完成后，确认退出副本再结束任务。

## 0.2.0-beta.86

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复部分战歌重奏护盾阶段被误判为战斗结束的问题。
- 刷取完成时处理已打开的副本退出确认。

## 0.2.0-beta.85

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 多账号日常达到运行上限时保留当前已保存账号的选择。

## 0.2.0-beta.84

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复飞讯表情回复的识别和点击位置，避免自动对话卡在“待发送”。

## 0.2.0-beta.83

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 缩短拉海洛方块关卡列表的拖动距离，避免跳过只露出一部分的关卡。
- 接入单难度积分挑战，达到 9999 分后自动结算并确认首通奖励。
- 修复鼠标指针与方块重叠时误判方块形状的问题。

## 0.2.0-beta.82

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复拉海洛方块翻页后关卡位置相同、名称不同却提前结束扫描的问题。
- 支持从通关奖励画面继续检查剩余关卡。

## 0.2.0-beta.81

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复拉海洛方块消行高亮时误判灰色障碍块的问题，并接入棋盘空间不足时的本轮恢复。

## 0.2.0-beta.80

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复 4C 再次挑战时漏认金色护盾血条，导致进场后一直等待的问题。

## 0.2.0-beta.79

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉地图上的事件标记与固定属性面板重叠时反复点击“人气”的问题。

## 0.2.0-beta.78

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉在成人礼庆典反复进入同一地点的问题。

## 0.2.0-beta.77

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉停在半透明旁白页，以及考试选项漏识别后无法继续的问题。

## 0.2.0-beta.76

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复部分 Windows 10/11 远程串流窗口长时间等不到 DXGI 首帧的问题。

## 0.2.0-beta.75

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉点击特别委托后会核对页面是否打开，疲劳度过高时返回地图继续寻找可用活动。

## 0.2.0-beta.74

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复性能浮层遮挡时的第二索拉学院手册识别。

## 0.2.0-beta.73

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉识别较长的剧情选项，保留当前高亮判断。

## 0.2.0-beta.72

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉能识别委托日程的教学提示。
- 拉海洛方块会根据拖动中的方块位置修正落点，确认预览后放下。

## 0.2.0-beta.71

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 第二索拉适配两种日程标签布局，修复特殊委托按钮漏识别。

## 0.2.0-beta.70

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉首次打开学生证和存档引导后无法继续的问题。

## 0.2.0-beta.69

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复第二索拉在远程画面下读完信件后无法继续的问题。

## 0.2.0-beta.68

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 拉海洛方块会避开串流统计干扰，增加落点校验位置，并识别延迟出现的通关奖励。

## 0.2.0-beta.67

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复远程模式下拉海洛方块的棋盘和锁定关卡识别，支持从当前挑战继续。
- 修复 Python 识别模板配置中的中文文件名读取。

## 0.2.0-beta.66

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复部分采集配置导致活动、通用脚本和角色工坊无法启动的问题。
- 养成目标会跳过游戏页面已省略的材料项。

## 0.2.0-beta.65

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复远程模式下，串流统计遮住滚动条时模拟领域无法选中材料的问题。
- 改进无音区和凝素领域选行、战歌重奏护盾识别，以及失败结算后的任务恢复。

## 0.2.0-beta.61

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 远程战歌重奏连续丢失目标时，确认 Boss 仍在就重接本轮战斗，挑战失败仍最多重开两次。

## 0.2.0-beta.60

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 战歌重奏识别到 Boss 残血时继续本轮，结算确认后再计数。

## 0.2.0-beta.59

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- DXGI 远程模式连续两次未收到首帧时，改用 Win32 采集，设备状态会显示实际使用的方式。

## 0.2.0-beta.58

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 修复自动登录漏掉游戏标题页底部「点击连接」的问题。

## 0.2.0-beta.57

[首次安装：下载固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- 同步拉海洛方块·逆转的搜索优化。四托盘关卡限时算步，超时沿用已找到的合法落点。
- 挑战中弹出玩法说明时，关闭后继续识别棋盘并接着打。

已有配套环境的用户，退出软件并备份 `native-full-data` 后，直接覆盖累计增量包。

## 0.2.0-beta.56

[固定环境包](https://github.com/xueyuannnn/okww-dualpc/releases/tag/environment-win10-11-x64-67a1e8aae098)

- KMBox 回到左上角时按配置分段移动。诊断报告会记录失败的输入操作和移动量。
- 任务或设备报错时自动生成诊断 ZIP，弹窗可打开文件位置并联系开发者。
- 4C 副本重开后若仍停留在上一轮的领奖画面，会重新尝试挑战，确认新一轮后再继续。

- 远程模式降低数字键重试频率，等新画面确认切人，并限制莫宁因声骸图标误判持续后闪。
- 改善远程 4C 的再次挑战识别。已设置自动传送时，重开失败会尝试从指南重新进入同一个副本。
- 同步 OK-WW 网页云游戏的后台鼠标锁定、键鼠事件和视频中断回退行为，改善后台执行时点击被吞、误退出和识别失败。
- 修复 4C 单副本快速重开后漏判转场的问题。再次挑战会结合新出现的敌人血条和挑战计时确认下一轮。
- 修复索拉指南把等级筛选和奖励区域识别成副本行，造成翻页卡住或进入相邻副本的问题。
- 战歌重奏、讨伐强敌、特异梦魇、无音区、凝素领域和模拟领域共用修正后的列表选本。按序号选本前会复核列表位置。
- 养成目标的声骸列表从标题区域滚动，避免滚轮被奖励栏拦截。

已安装配套环境的用户可直接覆盖累计更新包，保留 native-full-data。








