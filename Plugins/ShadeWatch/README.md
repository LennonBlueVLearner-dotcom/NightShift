# ShadeWatch · 掩体、灯光和警觉

UE 5.9 运行时源码插件，依赖 Core、CoreUObject 和 Engine。在无渲染的游戏世界中也能计算目标的露出、受光和发现过程。适合潜行、守卫 AI 和视线反馈。插件没有自己的 Tick，不会自动选中玩家、建立黑板或替换 AI Perception。

## 五分钟接入

若使用已编译的 Win64 插件包，把包含 Binaries、Intermediate、Source 和 ShadeWatch.uplugin 的整个 ShadeWatch 目录复制到项目的 Plugins 中。保留预编译产物，启用并重启同一构建的 UE 编辑器。蓝图项目可从第 2 步开始。若引擎提示版本不符，请使用纯源码包并按第 1 步构建。

**打包 Windows 游戏**　请在编辑器的「插件」面板中启用并保存项目，确认项目的 `.uproject` 里 `Plugins` 数组包含 `{ "Name": "ShadeWatch", "Enabled": true }`。插件描述文件保留 `"EnabledByDefault": false`。纯蓝图工程打包时 UE 会生成临时游戏目标，需要可用的 C++ 工具链和 Windows SDK。编辑器可直接加载预编译 DLL。打包后用生成的 exe 实际进一次关卡，检查日志是否有模块加载错误。

1. 复制本目录到 `你的项目/Plugins/ShadeWatch`，启用插件并重新编译。C++ 调用者在模块的 Build.cs 中添加 `"ShadeWatch"`，实现文件包含 `ShadeWatchComponents.h`。
2. 在玩家角色上添加 **Shade Target**。普通探针从组件原点向上量，组件应放在脚底，局部 X 朝前。若挂在胶囊体中心下方，请随着蹲伏更新脚底位置，站立时 Height Scale 设为 1，蹲下时可先试 0.58。用 Skeletal Mesh 时可改为插槽方式，见下文。
3. 在守卫眼睛处添加 **Shade Observer**。局部 X 轴指向观察方向。默认视距 1750 cm，半角 48°。用 Details 面板设置 Sight Channel。先确认关卡中的箱子、墙和门碰撞对该通道使用 Block。
4. 在 Point Light 或 Spot Light 下面直接挂一个 **Shade Light**。默认启用 Follow Parent Light。组件读取父灯的位置、方向、可见性、衰减半径与聚光锥。Reference Intensity 设成父灯全亮时的值即可跟随调光，设为 0 时只跟随开关。也能脱离渲染灯单独摆放代理，直接控制 Enabled、Range Cm、Strength 和 Spot。
5. 在守卫蓝图里创建一个 **Shade Memory** 类型的成员变量。用 Timer 每 0.1 秒执行一次 **Scan**，输入玩家的 Shade Target。把返回值连到 **Advance** 的 Reading，Memory 接前面创建的成员变量，Delta Seconds 接距上次实际扫描经过的游戏秒数。可以用 Get Game Time in Seconds 两次相减。首帧先保存起始时间。
6. 拆开 Memory。**Just Detected** 触发追击，**Just Lost** 转为搜索。Has Last Seen Point 为真时才读取 Last Seen Point。Suspicion 可驱动警觉条。同一守卫观察多个目标时，每对观察者与目标需要各自的 Memory。对象销毁后清除对应项。

快速验证时让双方相隔约 8 m，观察者眼高 154 cm，目标前方 2 m 放置一只高 130 cm、宽 3 m 的箱子。开启 Scan 的 Details，先检查胸口是否被挡住、头肩是否可见。点亮头顶的灯、关闭灯、蹲下、移开箱子，分别观察数值。在很近的位置 Close Reveal 会让目标在暗处也容易暴露，但仍需先通过视线检查。

可选示例 `BP_ShadeWatchPost` 演示了完整的警觉累积和事件触发。保留它在项目内的 `Content/HushExamples` 路径。

开发时勾选 **Scan** 的 **Details**，把 Reading 连到 **Draw Sight**。黄线表示可见且亮度达到 0.21，蓝线表示可见且较暗，红线止于实际碰撞点，灰点表示超出范围。0.21 仅用于调试着色。被遮挡的探针会记录 **Occlusion Point**。绘制复用已有结果，不用再发一条射线。关闭 Details 后，扫描只判断有无遮挡。**Draw Sight** 仅供开发调试。

## 身体采样

| 默认部位 | 局部偏移 X, Y, Z（cm） | 权重 |
| --- | --- | --- |
| Head | 0, 0, 165 | 0.26 |
| Chest | 0, 0, 112 | 0.31 |
| Left | 0, −23, 137 | 0.13 |
| Right | 0, 23, 137 | 0.13 |
| Legs | 0, 0, 50 | 0.17 |

每个目标最多读取前 12 个探针。空 Socket 使用组件局部坐标，只有 Z 乘以 Height Scale。若指定 Socket，应把 Shade Target **直接挂在对应 Mesh 下**，Offset 改成相对插槽的局部偏移，通常从零开始。此时不再按身高缩放。可用 Probe Location 查看世界坐标。需要服务器骨骼动画时应确保项目会及时更新对应骨骼。父组件没有该插槽时记为 Missing，权重仍计入分母，避免误把剩余一个部位当作全身。

Scan 先检查视距、方向和遮挡，之后只计算可见部位的受光。Sight Channel 负责眼睛到身体，目标的 Shadow Channel 负责身体到灯，两者可以不同。射线忽略目标本人，以及观察者或灯的所属 Actor。尽量把阻挡几何与灯分开成不同 Actor。若视觉玻璃、铁丝网等有特殊需求，应按关卡语义设置专用碰撞通道。透明材质不会自动改变碰撞。

| 输出 | 用途 |
| --- | --- |
| Visible Fraction | 视线无阻挡的权重占全部权重的比例。头与双肩共 52%。不是画面像素占比 |
| Visible Brightness | 只统计可见部位的加权平均亮度，0–1 |
| Evidence | 距离、锥边、部位权重、暗处可见度和受光共同给出的单次证据值，0–1 |
| Strongest Point | 本次贡献最大的可见探针。实际 AI 应优先采用经过 Advance 筛选的记忆 |
| Details | 可选的逐点诊断。包含被挡住的身体坐标，勿交给行为树作目标位置 |
| Sight Rays / Light Rays | 本次实际执行的两类射线数量 |
| Reused Samples / Capped Samples / Invalid Samples | 复用、光源候选被截断、探针配置失效的数量 |

## 警觉如何变化

默认 Minimum Evidence 为 0.12。超过它才更新最后目击点并积累警觉。积累速率为 `(Evidence − Minimum) / ((1 − Minimum) × FullNoticeSeconds)`。证据为 1 时持续 0.8 s 可从零达到发现。证据减弱到阈值或以下后，保留 0.25 s，再按 1.8 s 从满值降到零的速度衰减。已发现的目标在警觉降至 0.32 时才丢失。最后目击点默认 4 s 后过期。正好跨过宽限期的更新只扣除超出的时间。

以下 C++ 片段应由观察者按自己的节奏调用。传入的 Memory 在下次扫描前保留，建议按目标的弱引用存放。读不到目标时，空读数会使旧的警觉正常衰减。

```cpp
void UpdateSight(UShadeObserverComponent* Eye, UShadeTargetComponent* Target,
                 float Elapsed, FShadeMemory& Memory)
{
    if (!IsValid(Eye)) return;
    const FShadeReading Reading = Eye->Scan(Target);
    Eye->Advance(Reading, Elapsed, Memory);
    if (Memory.bJustDetected && Memory.bHasLastSeenPoint)
    {
        UE_LOG(LogTemp, Display, TEXT("Detected near %s"), *Memory.LastSeenPoint.ToString());
    }
}
```

## 性能与限制

- 同帧多名守卫可以复用同一目标、同一点的受光，仍分别检查自己的视线。一次 Scan 之后若在**同帧**改变遮挡物或灯光，调用目标的 **Invalidate Lighting** 或当前世界 Shade Watch Subsystem 的 **Invalidate All Lighting**。跨帧会自动重算。禁用 Share Lighting This Frame 可用于核对。
- 每次未命中的受光查询会遍历该世界注册的灯，按未遮挡时的贡献取最强的 K 个再测遮挡。K 默认为 3，最大为 8，设为 0 时只使用 Ambient。前 K 盏灯全部被挡住时可能忽略能照到角色的弱灯。请用 Capped Samples 和关卡实测决定是否增大 K。大量目标应先用游戏的候选列表、距离筛选和分帧调度。
- 代理亮度来自归一化强度、平滑距离衰减和锥角。需要单独校准环境光与源强。不会读取屏幕颜色、实际阴影贴图、Lumen、自动曝光或间接光，也不会自动注册场景中所有灯。网络游戏自行处理权威判定、同步和客户端表现。
- 在编辑器 Session Frontend → Automation 中选择 `HushDock.ShadeWatch`，可独立运行时间积分和光锥测试。完整示例另含实际 UWorld 碰撞、开关灯、缺失插槽、多观察者复用和不同更新频率的通关检查。

接口与实现见 [ShadeWatchComponents.h](Source/ShadeWatch/Public/ShadeWatchComponents.h) 和 [ShadeWatchComponents.cpp](Source/ShadeWatch/Private/ShadeWatchComponents.cpp)。
