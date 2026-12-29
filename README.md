# 夜岗 · Night Shift

六辆搬运车分两批过桥。岗亭听到动静就开灯，只有辨认出车辆才停止放行。第一批获准通行的车还能驶离。桥清空后闸杆才下降，中途有人进入会触发回抬。

[30 秒实机录像](Docs/NightShift.mp4)　·　[离线逐时回放](Docs/index.html)　·　[蓝图接入](接入说明.md)　·　[实测与限制](Docs/验证与边界.md)

![探照灯亮起，一辆车正在过桥](Docs/Frames/watch.png)

## 试玩

要先看运行效果，请下载仓库后在浏览器中打开 [Docs/index.html](Docs/index.html)。要亲自试玩，请按下方步骤编译 Win64 版本，或用 UE 5.9 编译三个项目插件后打开 [TryNightShift.uproject](TryNightShift.uproject)，点击 Play。

- **1** 开启通风口，等两辆车通过后落锁。先按住 **E** 再按 **空格**，看剩下的四辆车通过。只按空格仍可能再次被发现。
- **2** 密封通风口。岗亭听不到，探照灯保持熄灭。**3** 只增加视线遮板，能听见，但开灯也看不清。
- **4** 用总共八秒的断电额度，让六辆全部到站且不被发现。按住 **E** 切断照明，松开恢复。两批车之间有可用的空档。看到 CLEAR 和 6 / 6 即成功。
- **R** 重开当前地图，**Esc** 退出。无声单机演示，HEARD 指 AI 收到游戏事件。

## 工程

项目没有自定义运行时游戏模块。每张地图使用自己的 BP_ShiftMode，玩法都能在蓝图事件图中改动。三个 C++ 插件分别提供以下功能。

| 插件 | 本关用途 | 接入说明 |
| --- | --- | --- |
| PortEcho | 声音经指定房间和通风口送达岗亭 | [声音事件](Plugins/PortEcho/README.md) |
| ShadeWatch | 观察五个目标点，逐车积累警觉 | [光照与遮挡](Plugins/ShadeWatch/README.md) |
| OneLane | 管理两端队列、在途许可和桥面占用 | [窄道接入](Plugins/OneLane/README.md) |

三个插件的源码都在 `Plugins` 下，首次运行需要编译。复制蓝图到其他游戏时按 [迁移补充](Tools/迁移补充.md) 合并必要配置。仅使用某个机制时，可单独移植对应插件。

## 从源码重建

将源码解压到较短的英文路径。使用 UE 5.9.0、Windows x64、可以正常编译 UE 的 C++ 工具链、PowerShell 7、Python 3.10 或更新版本。离线页面检查另需 Node.js。下面每条命令都从工程根目录运行。将引擎和工作目录换成本机路径。

```powershell
python -B -X utf8 Tests/verify.py
node Tests/page.cjs
pwsh -NoProfile -File Tools/BuildSource.ps1 -Engine 'C:\UE_5.9\Engine' -Work 'D:\ShiftBuild'
```

BuildSource 会把 Config、Content、工程描述和插件源码放进新的英文路径，调用 UE 的 BuildCookRun，最后用四张地图验证生成的 Win64 Development 包。输出位置记录在工作目录的 Night/LastSource.txt。命令里没有硬编码的地图清单，打包范围来自 DefaultGame.ini。若使用 AutoSDK，可给脚本传入 -SDK 参数。源码重建不需要另外安装三个插件，也不需要三个独立示例工程。

## 修改或重做蓝图

可在内容浏览器打开 NightShift 下的 BP_ShiftGate、BP_Courier、BP_ShiftHUD 和 BP_ShiftMode。前两张蓝图是玩法实现，后两张是样例界面和游戏模式。Assets 生成流程是可选项，已保存的资产可以直接编辑。

- 默认用 UE 自带的基础模型和自制材质实例。将地图另存到别处进行美术调整时，更新数字键的 OpenLevel 名称。
- 如需从编辑器代码重新生成，运行 `pwsh -NoProfile -File Tools/Shift.ps1 -Mode All -Work D:\ShiftBuild`。工具在独立 KitHost 编译蓝图生成器，由 UE Python 放置物体。首次生成材质需要后台 D3D11 渲染，已交付的地图不需要 Python 插件。
- 如只改蓝图生成器，可加 `-Colors` 并传入已生成的 Content/NightShift/Colors 绝对路径复用材质。结果写在新的工作目录，不替换现有地图。工作目录的 Night/KitTests/LastMaps.txt 指向最近结果。
- 在完成上述工具构建后，用 `pwsh -NoProfile -File Tools/Trials.ps1 -Case all -Work D:\ShiftBuild` 测试输入、开闸和占用。加测另一帧率时使用 `-Case inputs -FPS 30` 或 `-Case inputs -FPS 120`。测试器只在编辑器宿主中运行。
- 若要重录演示，在相同工作目录分别对 watch、sealed、cover、timed 运行 Trials.ps1，使用 `-Case`、`-FPS 30` 和 `-Record`。运行 Movie.ps1，传入相同的 -Work 和本机 -FFmpeg 可执行文件路径。此操作会更新 Docs 内的录像、静帧与录像报告。

本机验证使用 UE 5.9.0 CL 61469031。这里的百分比表示游戏规则下的视觉证据，不等于屏幕可见面积。声音刻度、照明代理、单观察者和固定窄道的适用边界见[验证记录](Docs/验证与边界.md)。

## 许可

本项目的原创代码、文档和示例采用 [MIT + NO CLAUDE 1.0](LICENSE)（`LicenseRef-MITNC-1.0`）。再分发时请保留版权声明和许可全文，遵守第 2 条对 Anthropic 等主体的限制。Unreal Engine、引擎资源和第三方内容仍受各自的许可条款约束。
