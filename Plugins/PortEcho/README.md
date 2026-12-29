# PortEcho · 门、房间与调查线索

UE 5.9 运行时源码插件。依赖 Core、CoreUObject 和 Engine。可用于室内潜行、搜寻、诱饵、门后发声与通风口。不会接管音频设备或修改 AI Perception。

## 五分钟接入

若使用已编译的 Win64 插件包，把包含 Binaries、Intermediate、Source 和 PortEcho.uplugin 的整个 PortEcho 目录复制到项目的 Plugins 中。不要删掉预编译产物。启用并重启同一构建的 UE 编辑器，蓝图项目可从第 2 步开始。若引擎提示版本不符，请使用纯源码包并按第 1 步构建。

**打包 Windows 游戏**　请在编辑器的「插件」面板中启用并保存项目，确认项目的 `.uproject` 里 `Plugins` 数组包含 `{ "Name": "PortEcho", "Enabled": true }`。插件描述文件保留 `"EnabledByDefault": false`。纯蓝图工程打包时 UE 会生成临时游戏目标，需要可用的 C++ 工具链和 Windows SDK。编辑器可直接加载预编译 DLL。打包后用生成的 exe 实际进一次关卡，检查日志是否有模块加载错误。

1. 把本目录复制成 `你的项目/Plugins/PortEcho/PortEcho.uplugin` 所在的完整目录，启用 PortEcho，重新生成并编译项目。蓝图可在编译后直接使用这些组件。C++ 代码需在模块的 Build.cs 增加 `"PortEcho"`，再包含 `PortEchoSubsystem.h`。
2. 在关卡中新建一个 Actor 蓝图，根为 Scene，添加两个 **Port Echo Room** 组件。在 Details 的 Shape 中把两个 Box Extent 都设成 (500, 400, 200)。前者相对位置 (−500, 0, 150)，Room Id 填 `Store`。后者位置 (500, 0, 150)，填 `Hall`。这里使用 UE 厘米坐标，两个房间在 X = 0 处相接。
3. 在门框处添加 **Port Echo Gate**，位置 (0, 0, 120)，Box Extent (8, 100, 120)，Gate Id 为 `Door01`，Room A/B 填 `Store` 与 `Hall`。局部 X 朝穿门方向，Y 跨门宽，Z 沿门高。门的 Timeline 每次 Update 时把开度写到 **Open Fraction**，取值 0–1。把组件装在不动的门框上。门板的碰撞和动画仍由游戏处理。
4. 在守卫身上添加 **Port Echo Listener**，附到头部插槽，阈值设 28。选中它，在事件面板添加 **On Heard**。拆开 Clue，把 **Investigate** 投影到导航网格后写入黑板的 Vector 键，让守卫前往调查。**Apparent Origin** 适合驱动转头。实际的导航可达性请用项目自己的 NavMesh 和路径查询确认。
5. 在玩家发声处用蓝图的 **Get Port Echo Subsystem** 取当前世界实例，先运行一次 **Validate Layout**。之后在脚步 Anim Notify、掷物落点或枪口调用 **Emit Noise**。连接 Source、Source Db、Kind，并把发声者接到 Ignore Actor，避免自己听见自己。用真实游戏事件控制频率，不要每帧重复派发同一个脚步。

可在门两侧 X = ±400、Y = 0、Z = 120 试一遍，源强 48，门全开时接收值为 34，守卫应去门前调查。关门后接收值为 4，低于 28。勾选 **Seal When Closed** 时，关闭且没有旁路的门会完全断路。把发声者移到守卫同一房间，线索才直接指向事件位置。

可选示例资产为 `BP_PortEchoDoor`。保留它在项目内的 `Content/HushExamples` 路径。只装插件也能按照上面的步骤自行搭建。

在开发环境里，将 **Trace Sound** 的 Return Value 接到 **Draw Sound Path**，用执行线串起两个节点。青色箭头从声源指向耳朵，橙色点标记最后穿过的门。此节点直接使用已有路径，不重新求解。调试时才把完整路径交给绘制节点，在守卫逻辑中只传 Clue。

## 把线索与混音分开使用

| 需求 | 调用或字段 | 注意 |
| --- | --- | --- |
| 多名 AI 同时收到声响 | `EmitNoise` → `OnHeard` | 一次遍历服务当前世界里的全部合格耳朵。返回派发的组件数量。同步执行，没有自动延迟 |
| 只给某个 AI 评估 | `TraceSound` → `MakeClue` | 失败时清空输出。跨房间不提供声源 Actor 或真实坐标 |
| 本地玩家听一次 | `TraceSound` → `PlayPath` | Ear 取实际的 UE 音频监听器位置。传单声道非循环的 Sound Wave。自动建临时音频组件，过滤和空间化后播放 |
| 已有循环音源 | `TraceSound` → `ApplyPath` | 传独立、非根节点的 Audio Component，先设好空间化，关闭重复距离衰减和遮挡。不可把移动后的代理当作下一次 Source |
| 路线可视化或多听者 | `TraceMany` | 输出顺序与 Ears 一致。Points 与 Gates 均按从耳朵到声源的顺序排列，只用于音频、调试或分析 |
| 门口抖动 | `PreviousGate`、`SwitchMarginDb` | 将上一次 Arrival Gate 回传给 Trace Sound。旧路在 1.5 dB 容差内时保留，实际增益仍按所选路径计算 |

`EmitNoise` 只发玩法事件。`PlayPath` 只播放音频。已有标准听觉时，同一事件不要再通过 `ReportNoiseEvent` 直接设置调查坐标，否则会绕过入口限制。一次发声可以先在服务器做玩法判断，再由本地玩家按自己的听点计算音频。内置的 Authority Only 仅过滤监听者，不负责网络复制、RPC、阵营过滤或反作弊。

以下 C++ 片段可放在包含 `Engine/World.h`、`PortEchoSubsystem.h` 与 `Sound/SoundBase.h` 的实现文件中。

```cpp
void ReportStep(UWorld* World, AActor* Walker, FVector Foot)
{
    if (auto* Echo = World ? World->GetSubsystem<UPortEchoSubsystem>() : nullptr)
    {
        Echo->EmitNoise(Foot, 48.f, TEXT("Footstep"), Walker);
    }
}

void PlayStepForLocalView(UWorld* World, USoundBase* Sample, FVector Foot, FVector Listener)
{
    if (auto* Echo = World ? World->GetSubsystem<UPortEchoSubsystem>() : nullptr)
    {
        const FPortEchoPath Path = Echo->TraceSound(Foot, Listener);
        if (Path.Found()) Echo->PlayPath(Path, Sample);
    }
}
```

## 建图和调参

- 同一房间内默认为声学直通。墙角、L 形走廊、楼梯井可拆成多个凸区，中间放低损耗的虚拟开口。矮箱只挡视线时无需拆区。局部未分区、超出 Box 范围或流式卸载时返回 No Room 或 Disconnected，不使用穿墙兜底。多个盒子复用同一 Room Id 会视作一个连通空间，应确认任意两点可以直通。
- 房间允许旋转。重叠时优先级高者胜，同优先级按 ID 字典序确定。门两端要有有效房间，Gate Id 在加载区域内唯一。开口由设计者指定，插件不自动分析墙体，也无法判断一扇门在地图上摆错了位置。运行 Validate Layout 检查静态配置。
- 开门损耗默认 2 dB，关门损耗默认 32 dB。两者按开度线性插值。截止频率在 650–16000 Hz 之间按对数插值。沿路径取最小截止频率。距离损耗默认 1.5 dB/m，接收值等于源强减去距离损耗和各门损耗。振幅倍数为 `10^(-总损耗/20)`，不包含低通对特定声音频谱产生的额外变化。数值是游戏标尺，不能作为声压测量。
- 门中心与门宽方向 ±80%、高度方向 ±70% 的位置各提供候选点，门越窄，横向采样范围越小。关闭 Sample Apertures 后只看中心。状态表示从某一开口进入某一房间，在有向采样点上做最小损耗搜索。多听者复用这一次搜索。近似误差来自开口采样、凸区划分和人为损耗。没有反射、干涉、穿墙频谱、混响尾音或连续波动求解。
- 计算发生在游戏线程。每个打开的双向开口最多 10 个状态。射线、Tick 和后台线程均非必需。默认最多 128 个有效门，超限返回 Over Budget。一个大厅里有大量门时，房内任意两开口都可能成为候选，应按地图实测。门数量限制不能替代 CPU 帧预算。
- `TravelSeconds` 根据路径长度和 343 m/s 给出参考延时。游戏需要延时可自行调度。调查点最多向听者侧偏 85 cm，门外的地面高度、门厚和可通行性需游戏校验。连续音源建议 10–20 Hz 重算、对代理位置和增益插值，门密封或区域失效时及时静音。多本地监听器要自行组织音频路由。
- 音频组件使用低通前，必须同时处理播放前的属性与播放中的更新。UE 5.9 的低通 setter 只向已激活声音发送命令。本插件对两者都设置，项目里无需再重复操作。

## 检查

在 Unreal 编辑器的 Session Frontend → Automation 中选择 `HushDock.PortEcho`，可只使用本插件检查调查线索及蓝图接口。完整示例另含真实世界门、旁路、楼层、400 个穷举对照、子混音录制、控制器和关卡测试。源码入口在 [PortEchoSubsystem.h](Source/PortEcho/Public/PortEchoSubsystem.h) 与 [PortEchoSubsystem.cpp](Source/PortEcho/Private/PortEchoSubsystem.cpp)。
