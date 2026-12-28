# 0.6.53 测试版构建

源代码包的 `weasel-0.17.4` 是实际修改后的前端和后台源码；`project` 是笔画算法、设置、安装与补丁工具，`data/provided-wetype` 是用户指定的微信数据快照，`dependencies/boost_1_84_0.7z` 是所用 Boost 完整上游源码归档。前端按 Weasel 的 GPL v3 分发，第三方数据的权利说明见 THIRD-PARTY.txt。Microsoft Windows SDK、ATL 和编译器须自行安装。

1. 使用 VS 2022 v143、Windows SDK、ATL，依据 Weasel 的 INSTALL.md 配置 WTL、Boost 1.84、Rime 1.13.1 库。Release x64 构建 WeaselServer、WeaselDeployer；Release x64 与 Win32 分别构建 WeaselTSF。补丁中的身份须与 native/bihua-profile-identity.json 相同。编译器使用 /MT。项目没有依赖 Codex 的运行接口。
2. 当前仓库直接从 `data/provided-wetype` 读取固定快照，可运行 `python scripts/Build-Provided-Profile.py` 生成隔离的 profile。Build-Release.py 调用 release_profile.py 校验 `packaging/provided-data.lock.json` 并生成字码、前缀排序、词组和逐字联想；四张核心表须与已验证参考表逐字节相同。缺失或不一致即停止，不回退 Conway 或读取真实用户资料。Build-Release.py 列出本机构建目录布局及白名单；其他机器需准备对应依赖产物。Python 嵌入包为官方 3.13.12 x64，另放置 PyYAML 6.0.3 纯 Python 模块。
3. 将 SetupBootstrap.cpp、BootstrapDiagnostics.h、Extract-Payload.ps1、build-bootstrap.cmd、setup.rc 放到一个 ASCII 构建目录。先运行 `build-bootstrap.cmd uninstall`，将 Uninstall.exe 放入 release/0.6.53。运行 Build-Release.py 生成 payload.zip 和源码包；复制 payload.zip 到同一个构建目录，运行 `build-bootstrap.cmd` 生成 setup.exe。该 exe 将 ZIP 作为资源嵌入，自行解包到当前用户目录。
4. `setup.exe /validate <全新的测试目录>` 会解包并运行真正的 Rime 与原生设置测试，不写 TSF、启动任务或真实用户资料。实际安装需要 Windows TSF 机器注册，可能出现 UAC；不能用验证模式替代干净系统安装与重启测试。

Install-Release.py 负责用户级安装事务，BihuaProfileSetup.cpp 负责需要管理员权限的机器级 TSF 注册。二者权限分开，用户词库始终放在 Rime 用户目录中。Test-Release-Transactions.py 用模拟的 Windows 接口验证回滚和数据保留。

升级统一替换产品基础表，保留独立的个人词库、个人笔顺、学习记录及 custom 设置。Test-Provided-Data.py 验证数据身份和损坏拒绝；Test-Provided-Rime.py 在全新用户目录验证真实 Rime 的默认候选，含 `12125` 首屏及前45项排序。

0.6.43 的原生安装器在启动任何子程序前创建实际诊断日志；内嵌 Extract-Payload.ps1 校验 ZIP 身份后直接解包到版本目录，按清单逐文件校验，完成后才启动 Python。包指纹标记区分可续装的部分目录与完整目录；未知目录拒绝覆盖。整个安装过程按目标路径互斥，不依赖目录改名，也不修改目录 ACL。运行 `python -B scripts/Test-Bootstrap-Extraction.py` 可在隔离目录复现 Windows 句柄禁止改名、写入失败后续装、损坏拒绝和未知目录保护；不替代实际新电脑首装。

采用新引导器的安装与卸载共用当前 Windows 会话的产品锁。超过诊断等待阈值时继续等待子进程退出，保持产品锁。旧引导器仍使用各自既有的互斥规则。

0.6.49：开着「不打字时自动隐藏鼠标面板」时，面板只在前台程序使用本输入法时显示。原来前台没有本输入法时保留上一次活动窗口的极简栏，这时改为隐藏：切到桌面或别的程序就隐藏，切回原来的窗口恢复；关着该选项时规则不变。判断抽成 BihuaMousePanel.h 里的 BihuaMouseForegroundSession（按前台的进程和线程、后台的两张表和上一个前台会话，求面板归属的会话），RimeWithWeaselHandler::_MouseProfileSession 调用它，native/MouseStartupProbe.cpp 直接对它核对：关着时保留极简栏，开着时切走隐藏、切回恢复、同一程序的另一线程保持、锁屏不显示且解锁不算激活。设置窗口的两句说明同步：自动隐藏的说明加上“切到别的程序或桌面时隐藏”，极简栏一句改为“程序内失去输入焦点时保留极简栏”。

0.6.50：开着「不打字时自动隐藏鼠标面板」时，面板只在前台程序的可输入位置有焦点时显示：同一个程序里输入位置失去焦点也隐藏，不再保留极简栏；面板隐藏时复制或选中单个汉字，面板带着自定义笔顺入口出现，取消或保存后重新隐藏，开机后第一次激活之前和桌面上也一样。关着该选项时规则全部不变：程序内没有输入焦点仍保留极简栏，入口仍只在面板在屏时打开。改动在 BihuaMousePanel.h：面板记下该选项（BihuaMouseVisibility::Load 调用 SetFollowsForeground），显示条件在选项开启时要求输入位置有焦点，入口（EntryShown）在选项开启时自己成为显示的理由；两处入口条件、显示条件和四处点击拖动条件随之调整，后台和前端未改。native/MouseStartupProbe.cpp 更新预期并新增用例（程序内失焦隐藏、点回恢复、桌面/开机未激活/程序内失焦时复制或选中唤起入口、笔画键可用、取消后隐藏、入口开着时回到输入位置保留、关着时极简栏规则不变、常驻面板关时没有入口），剪贴板为私有提供者；native/MousePersonalProbe.cpp 在该选项下从隐藏状态走通保存，并自行清理沙箱注册表键。

0.6.51：开着「不打字时自动隐藏鼠标面板」时，复制或选中唤出的自定义笔顺入口还没点进去就切到别的程序，入口收回（回到原来的程序不会自己回来，再复制一次才出现）；进入录入后切到别的程序，录入保留，笔画键照常可用；取消或保存后按前台规则隐藏。关着该选项时入口照旧留着，同以前。改动：BihuaMousePanel.h 新增 ObserveForeground，记下后台每次心跳（150 毫秒）告诉它的前台程序，程序变了且入口还停在“刚唤出”就收回；BihuaMouseBackend.h 的 _MouseHeartbeat 多一行把前台程序告诉面板（锁屏或没有前台窗口时为 0，不算切换）。native/MouseStartupProbe.cpp 新增 7 项（同一个程序不变、说不清前台时不变、切到别的程序收回、回来不复活、录入中保留且笔画键可用、在屏面板上的入口同样收回、关着选项时留着）；native/MousePersonalProbe.cpp 清理沙箱键时连同空的上层键一起删。文档里删去一句与代码不符的旧话“英文状态仍可用鼠标输入笔画”：后台在英文状态下不收鼠标笔画，面板上只有状态标志可用。

0.6.54：修复 0.6.44 覆盖升级 0.6.53 后鼠标面板调不出与输入时面板消失（issue #5）。前端身份升至 0.5.17：WeaselTSF 的鼠标通路 IPC 预算按命令放宽（TAKE/FINISH/VIEW/SELECTION 400 毫秒、EXECUTE 1000 毫秒，其余不变），会话握手报 0.5.17；Globals.cpp 与 native/bihua-profile-identity.json、BihuaProfileSetup.cpp 使用新 CLSID/profile，前代 0.5.16 归入 previous 与祖先链。RimeWithWeasel.cpp 的 FocusIn 把前台程序内文本框获得焦点视为该 profile 的激活，一次性激活消息丢失后可由后续焦点恢复（覆盖升级后 auto_hide 默认开启时鼠标面板不再永久隐藏）。Install-Release.py 的 uninstall 不再留下 version 残档：卸载后 installation.json 指回仍装着的最高旧版（其 user-install.json 状态为 installed），没有则删除，卸载 0.6.53 后无法重装 0.6.44 的问题随之消除；Test-Release-Transactions.py 新增 remaining-old-release 场景核对。BihuaRuntimeSettingsImpl.h 对不存在的设置文件不再因属性位误报 reparse link。本机真实 0.6.52→0.6.54 升级、卸载、重装与卸载后守卫文件状态已实测；0.6.44→0.6.54 以隔离装置与事务测试覆盖，待报告者实机确认。

0.6.53：本地联想的按键路径按事件缓存编码联想增量。开启本地联想后，每提交一个字符都会暂存一次学习增量；原有实现对整段观察窗（最多 1000 条）逐表重新编码，窗口满时按键路径随历史增长变慢。现在 bihua_association_delta.lua 的 encode 按字段拼装增量，bihua_association_store.lua 以事件唯一 sequence 为键缓存每个窗口事件的编码，暂存时只拼接缓存片段并编码单个新事件，写出格式与原生 writer（BihuaAssociationWriter.h）逐字段一致。真实 Rime 基准 scripts/Test-Association-Perf.py 用满窗口（1000 事件、300 关系）对比三档：关本地联想约 4 ms/键，0.6.44 的同步路径约 60 ms/次提交，异步路径从约 27 ms 降到约 12 ms，并校验增量修订链与窗口事件一致。0.6.44 的迟钝来自同步路径的整文件重编码与原子重写，0.6.45+ 的异步落盘已把这件事移出按键路径；本版进一步把暂存开销降为窗口片段拼接。Test-Local-Rime.py 的联想模式改为部署完整生产 lua 集并统一挂载产品标准键处理器与分段器（Enter 透传依赖它们），复用目录的第二进程因字符学习改变排序，不再逐项对比静态参考首屏。

0.6.52：设置窗口「鼠标面板」页里自动隐藏的说明加第三行「英文状态面板隐藏，按 Shift 或 Caps Lock 切回中文」，上面两行说明随之上移，窗口大小不变。只改 scripts/Native-Settings.py 的三行（两个标签的位置和这段说明），没有行为改动。

0.6.48：把「开机启动时默认隐藏」换成单一选项「不打字时自动隐藏鼠标面板」（bihua_mouse/auto_hide，默认开启），bihua_mouse/start_hidden 不再使用。开启时可见性跟随输入法激活，规则同 0.6.47；关闭时同 0.6.43。设置窗口里这一项紧挨「开启常驻鼠标面板」下方，只在常驻面板开启时显示（Native-Settings.py 的 panel_options）。安装时 Install-Release.py 把用户 weasel.custom.yaml 里旧键的值搬到新键；Settings-Panel.py 读取时兼容旧键，下次保存时移除旧键。native/MouseStartupProbe.cpp 另外覆盖运行中切换开关：关掉立即显示，打开后从下一次激活算起。

0.6.47：开机默认隐藏的常驻面板改为跟随输入法激活。后台每次启动先隐藏面板，直到前端经现有管道报告激活：已加载的本输入法配置被重新激活（用户切回本输入法），或前台窗口里本输入法的可输入位置获得焦点（FocusIn，前端只在本程序处于前台且本输入法激活时发送）。新客户端的登记不算激活：登录时系统会在前台窗口自动登记本输入法，与切换时新装入的程序无法区分。此后面板按原有规则跟随输入法，失活和锁屏时隐藏。后台不再读取切换键，也不记录前台线程。native/MouseStartupProbe.cpp 用真实面板窗口核对该策略，会显示窗口，只在独立桌面或隔离会话运行。

0.6.46 合并公网 0.6.44 的安装器改动与本地开发线 0.6.43 的全部功能。前端身份为 0.5.16，后台从本仓库源码构建。前端 DLL、BihuaProfileSetup.exe 和 BihuaFrontendProbe 用本代前端首次构建的固定文件（构建区的 package 目录），不用重新编译的产物：同一代前端的文件必须逐字节相同，已登记的文件与安装包内的不同时，安装器报 existing_binary_conflict 并停止。用本仓库源码和同一工具链重新构建 WeaselTSF，代码段、数据段和资源段与固定文件逐字节相同，只有时间戳和调试标识不同，可据此核对源码与固定文件一致。构建树由 vendor/weasel 加 native 下的扩展头文件组成：native/*.h 须全部放进构建树的 include 目录（BihuaRuntimeSettings.h、BihuaMouseTSF.h 只在 native 下）。编译器会把源文件路径写进程序，构建树与 Boost 须放在不含个人目录名的路径下，例如用 subst 映射的盘符。鼠标面板新增“开机启动时默认隐藏”（bihua_mouse/start_hidden），只作用于常驻面板，关闭鼠标输入时的圆角候选栏照常显示。Test-Hot-Settings-Backend.py 的后台隔离探针没有面板，启动可见性相关代码须判空。

0.6.43：设置启动器直接调用随包 pythonw.exe 与 Native-Settings.py，发行载荷不再包含 Open-Settings.ps1。构建时还须用同一工具链从 native 目录按相对文件名编译 native/BihuaSettingsLauncher.cpp（/MT、/O2、/SUBSYSTEM:WINDOWS、user32.lib），将 BihuaSettingsLauncher.exe 放入 release/0.6.53。验证模式通过真实启动器运行设置冒烟测试。个人联想 JSON 解析改为分块拼接；运行 python -B scripts/Test-Json-Decode.py --runtime <候选解包目录> --packaged 验证实际发行解析器。

0.6.43：配置由 compile_settings.py 在隔离目录编译，经 PREPARE/COMMIT/QUERY 发布；中断事务以 journal 与备份恢复。运行 Test-Settings-Transactions.py、Test-Settings-HotApply.py，以及 Test-Hot-Settings-Backend.py --runtime <解包目录> --server <候选后台> 验证真实会话；--interrupted-publications 0..5 覆盖发布中断。Test-Horizontal-Priority.py 验证单横的最终候选置顶。KeyboardCandidate 的原生验收使用 MouseEditorProbe --self-test，在受控 TSF 编辑框运行，覆盖 32/64 位；不能用浏览器 DOM 键盘事件代替物理输入验收。
