# FBI HRT Ballistics

面向 **Door Kickers 2** 的原生 [dk2ml](https://github.com/gabrweu/doorkickers-modloader) 插件。功能包括按口径的子弹穿透、逐层伤害与穿甲衰减、木门破坏、真实跳弹、友军伤害、护甲格挡伤害、敌人反应以及可配置的命中音效。

[English](README.md)

## 主要功能

- **材质系统：**`wall`、`wood`、`metal`、`fence`、`thickmetal`、`armorsteel`、`human`、`plastic`、`soil`、`glass`，以及 `block` / `pass`。
- **尸体残留阻挡：**人物死亡后会在 `dead_body_block_ms`（默认 500 毫秒，0 关闭）内继续按 `human` 材质挡弹，模拟子弹打在尚未完全倒下的身体上；穿透判定和伤害衰减沿用人体规则，尸体装备与血量不再参与结算。
- **口径系统：**每种口径有独立的穿透概率、层数限制、伤害保留、AP 保留、护甲门槛、破坏次数和跳弹倍率。AP / JHP 分属不同族；霰弹按弹丸数量分组。
- **护甲：**躯干/头盔防护弧、弹药 AP 距离曲线、护甲减伤、钝伤、四肢回退和持盾者掩护。盾牌/护甲被击穿后的剩余伤害和 AP 会继续传给同一穿戴者的后续护甲层、四肢回退和同一发子弹命中的后续目标；四肢回退也基于进入该层时的剩余伤害，不会再按原始子弹伤害重复计算。被挡下则停止传播。AP 保留默认盾牌 90%、躯干甲/头盔 95%，可在编辑器、游戏内 Armor penetration 面板和 penetration.ini 中调整。Custom 预设可在游戏内面板调整同档与 +5 档击穿率、同档减伤和完全免减伤所需 AP 优势。
- **友军伤害：**队友、平民/人质、HVT 分别由独立设置控制；支持其他模组的不同 group 的 `GOODGUY` 单位。
- **AI 反应：**敌人被穿透射击或压制后可躲避或还击；听到门口动静时会隔着关闭的门开火。
- **子弹命中触发 F7 状态：**新增的 `<BulletEffectRules>` XML 可以把 F7 调试面板的状态操作绑定到某种弹药，在命中后按时间轴多段执行，并可覆盖该弹药的基础伤害、暴击率和穿甲数据，不需要改动弹药模板 XML。
- **命中音效：**材质命中、人体命中、护甲格挡、跳弹和近失弹 whiz。详见[音效](#音效)。
- **工具：**游戏内设置面板、独立配置编辑器、配置生成器和自动弹药扫描器。

## 需求

- Door Kickers 2 **1.16**（游戏版本 116）
- [dk2ml Modloader](https://github.com/gabrweu/doorkickers-modloader) v2.1.0 或兼容版本：游戏根目录需要 `dk2ml.dll`、`dbghelp.dll` 及匹配的符号文件（`DoorKickers2.pdb` 或 `dk2ml-symbols-*.dk2sym`）。
- 可选编辑器是独立的 `.NET Framework` WinForms 可执行文件，Windows 10/11 无需另外安装运行时。

## 安装

仓库已经包含可直接使用的公开版：`native/FHB_Ballistics.dll` 和 `FHB_WallPen_Editor.exe`。

1. 把整个目录放到 `<DoorKickers2>\mods_upload\` 下（文件夹名任意，例如 `FBI-HRT-Ballistics`）。
2. 启动游戏，在 **Mods** 菜单中启用 **FBI HRT Ballistics**。
3. 完全重启游戏，原生 DLL 才会加载。
4. 不要把 `FHB_Ballistics.dll` 再放进 `mods_native`，否则会覆盖本包中的版本。

如果要在仓库内重新构建并安装，请按[从源码构建](#从源码构建)的目录布局操作，然后运行 `install.ps1`。它会把测试/创意工坊上传用的完整目录准备到 `<DoorKickers2>\mods_upload\FBI HRT Ballistics`。

## 子弹命中触发 F7 状态（XML）

FHB 可以让子弹命中人类时执行 F7 AI 面板的状态操作，并可在该次命中中覆盖弹药的基础伤害、暴击率和穿甲数据。这是新增的独立规则文档，**不是修改任何 `<Ammo>` 弹药模板**，文件名也可以任意取。把任意 `*.xml` 放到某个模组的 `equipment` 目录即可；FHB 会从游戏的 `data/equipment`，以及 `mods`、`mods_upload`、创意工坊模组的 `equipment` 中读取根节点为 `<BulletEffectRules>` 的文档。游戏自身的装备加载器会忽略这个自定义根节点。

仓库自带的 [equipment/bullet_effects_fhb.xml](equipment/bullet_effects_fhb.xml) 在注释中写明了所有可用效果和属性说明；当前生效规则为：

```xml
<BulletEffectRules>
  <Ammo name="HRT_NeedlePrick_Taser"
        priority="-1"
        damage="0"
        criticalChance="0"
        armorPenetration="0"
        range="7.62">
    <Effect type="ForceSurrender" time="0"/>
    <Effect type="Stun" time="0" duration="15000"/>
  </Ammo>
</BulletEffectRules>
```

这条规则把电击弹的基础伤害、暴击率和穿甲覆盖为零，并将射程限制为 7.62 米；命中后的第一阶段执行 `Force Surrender`，下一阶段执行 15000 毫秒（15 秒）的 `Stun`。`priority="-1"` 允许其它模组在自己的 equipment XML 中用默认优先级 0 的规则覆盖同一种弹药。

`Ammo` 属性：

- `name`：必填，弹药模板名，例如 `HRT_NeedlePrick_Taser`。
- `enabled`：`1`（默认）或 `0`。
- `priority`：默认 `0`；多个文件定义同一种弹药时高优先级生效，同优先级则扫描顺序靠后的文件生效。
- `damage`、`criticalChance`、`armorPenetration`：三项都遵循同一规则：`0` 归零；`1` 或省略该属性则保持弹药模板原值、距离曲线和正常的 FHB 衰减；其它非负数值为绝对值覆盖，分别使用 `<Damage>`、`CriticalChancePercent`（百分比 0–100）和 `<ArmorPenetration>` 的数值尺度。覆盖在 FHB 全局子弹伤害倍率之后、表面衰减和护甲结算之前应用，所以覆盖为零后整个流程都保持为零。
- `range`：可选，正数，表示从枪口起算的最大子弹飞行距离，单位为米。超过该距离的命中会被丢弃，包括 FHB 的穿透延伸和 FHB 跳弹后续射线。它是实际距离，不是 0/1 保持哨兵（`range="1"` 表示 1 米）；省略则保持游戏正常射程。

`Effect` 属性：

- `type`：`Pin`、`Suppress`、`Clear Suppression`、`Stun`、`Burn`、`Knockback Right`、`Knockback Down`、`Force Surrender`、`Force Unsurrender`、`Force VIP Reached`、`Force Arrest`。匹配时忽略大小写、空格、`-` 和 `_`。这些操作复现 F7 按钮：调用同一原生函数，或直接修改同一个压制值字段；`Knockback Right` 使用向量 `(1.75, 0, 0)`，`Knockback Down` 使用 `(0, 0, 1.75)`，力度都是 `1000`。
- `time`：单位为毫秒，默认 `0`。第一个效果填 0 或 −1 表示按命中时刻触发（命中钩子排队，下一次游戏帧执行），正数表示命中后经过多少毫秒。后续效果：`-1` 加入上一阶段（同一阶段内按 XML 顺序执行），`0` 新建下一阶段并在下一游戏帧执行，正数表示在上一阶段计划时刻之后多少毫秒执行。
- `duration`：`Stun` 和 `Burn` 的持续时间，单位为毫秒；默认分别为 1000 毫秒和 3000 毫秒，与 F7 按钮一致。
- `enabled`：`1`（默认）或 `0`。

说明：

- `ForceSurrender` 或 `ForceUnsurrender` 后面的独立阶段会先等 `m_isSurrendered` 达到要求、且原生投降命令序列全部执行完，再执行下一阶段。这保留了手动两次点击 F7 之间的间隔；`time="-1"` 表示明确要求把效果放在同一阶段、不等待。若希望同一次命中在眩晕后自动逮捕，再增加一个独立阶段：`<Effect type="ForceArrest" time="0"/>`。
- FHB 的 `CmdQueueArrest` 钩子会在任何逮捕指令开始时清除被逮捕者的眩晕。因此普通逮捕操作、F7 Force Arrest 和 XML 的 `ForceArrest` 效果都可以中断正在进行的眩晕，不必等眩晕自然结束。
- 阶段执行时要求目标人类仍然存活并仍在服务器人类列表中；死亡、被移除或指针被复用时会跳过。
- 需要启用 FHB、`hook_damage=1`，且游戏处于运行状态（暂停和回放时不执行）。`Force Arrest` 复刻 F7 的目标选择：在服务器列表中寻找目标之后的第一名存活玩家，由原生命令建立逮捕/跟随关系。`Force VIP Reached` 对玩家阵营目标按 F7 按钮方式执行；玩家子弹命中非玩家时，用子弹所有者作为执行者、命中目标作为伙伴；找不到合法玩家执行者时跳过。
- 规则只在插件初始化时读取；新增或修改 XML 后必须完全重启游戏。初始化日志会报告规则/阶段/效果数量与错误，前几次命中会输出 `bullet rule hit: ammo=... target=... phases=...`。

## 音效

音效配置位于：

```text
%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\FHB_Ballistics\penetration.ini
```

的 `[sounds]` 段。游戏内 **Sound** 设置区提供：

- **Enable FHB sound effects**：FHB 音效总开关，写回 `[sounds] enabled=1/0`。
- **Friendly hearing range (m)**：友军听觉范围，**15–120 米，默认 30 米**，写回 `[sounds] friendly_range`。

### 默认事件映射

| 事件 | 默认值 |
|---|---|
| 墙 / 围栏 | `fhb_concrete_hit`（远距：`fhb_concrete_distant`） |
| 木头 | `fhb_wood_hit`（远距：`fhb_wood_distant`） |
| 金属 / 厚金属 / 装甲钢 | `fhb_metal_hit`（远距：`fhb_metal_distant`） |
| plastic（冰箱及塑料家具） | `fhb_plastic_hit`（远距：`fhb_plastic_distant`） |
| soil（沙袋） | `fhb_soil_hit`（远距：`fhb_soil_distant`） |
| glass（预留材质，声音已接入） | `fhb_glass_hit`（远距：`fhb_glass_distant`） |
| 未分类阻挡物 | 使用 soil 声音（`fhb_soil_hit` / `fhb_soil_distant`） |
| 人体命中 | `fhb_body_hit`（远距：`fhb_body_distant`） |
| 身体护甲格挡 | `fhb_bodyarmor_hit`（远距：`fhb_bodyarmor_distant`） |
| 盾牌格挡 | FHB 不播放（仅保留原版盾牌声） |
| 跳弹 | `fhb_ricochet` |
| 近失弹（所有子弹） | `fhb_near_miss_whiz`（6 个变体） |
| 近失弹（audibleSoundRadius ≥ 10） | 同时播放按弹种选择的 crack（`_9`、`_545`、`_762`、`_shotgun`）；crack 延迟 10 毫秒入队，whiz 在配置的间隔后触发 |
| 预留、尚未调用 | `heavybullet_gen`、`hel_ric`、`water`（含各自的 `_distant` 组） |

每个值都是音效库 ID。FHB 自己的音效声明在 `sounds/fhb_sounds_library.xml`，文件存放在 `sounds/sfx/fhb/`，格式与游戏本体 `data/sounds/sounds_library.xml` 的 `<Sound ID="..."><Path name="data/sounds/..."/></Sound>` 一致。所有自定义 ID 和文件名都带 `fhb_` 前缀，避免与原版或其它模组冲突。自定义 WAV 为标准 16-bit PCM、44.1 kHz 双声道，只含 `fmt` 与 `data` 块，不含会触发游戏报错的 `LIST` 元数据块。

其他默认值：

- `near_miss_radius=1.2`：子弹轨迹水平距离角色多近算近失弹。
- `near_miss_whiz=fhb_near_miss_whiz`、`near_miss_crack=fhb_near_miss_crack`：每次近失都播放 whiz 组；`near_miss_crack` 是通用回退。弹药模板 `audibleSoundRadius` 达到 `near_miss_crack_min_audible_radius=10` 时，按弹种选择的 crack 延迟 10 毫秒排在 whiz 之前：手枪/PDW 用 `near_miss_crack_9`，小口径步枪（5.45/5.56/5.8）用 `near_miss_crack_545`，更大口径步枪用 `near_miss_crack_762`，霰弹用 `near_miss_crack_shotgun`；<10（或未知半径）只播放 whiz。
- `near_miss_volume=1.0`：近失弹 whiz 音量倍率。`near_miss_crack_volume=1.0` 是仅作用于 crack 的额外倍率（默认下 crack 总音量为 1.0 倍）。`near_miss_delay_ms=10` 是无 crack 子弹的 whiz 基础延迟；`near_miss_crack_delay_ms=10` 让 crack 延迟 10 毫秒入队，`near_miss_crack_gap_ms=10` 让 whiz 在 crack 后再隔 10 毫秒入队。近失弹声同时受相机衰减和友军距离衰减。
- `distant_sound_distance=8.0`：距最近存活友军超过该距离时，有 `_distant` 组的类别会使用远距离素材；设为0关闭。`plastic` 的穿透概率、伤害衰减和穿甲衰减沿用 thickmetal，用于冰箱及塑料家具，普通命中特效使用 wall 的；`soil` 沿用 fence 的弹道配置，用于沙袋，普通命中特效同样使用 wall 的；两者跳弹仍使用金属火花。未分类阻挡物播放 soil 音效，但不会获得 soil 的穿透能力。`glass` 只预留：穿透概率100%、伤害/穿甲保留100%（衰减损失0）、不播放特效、玻璃音效已接入，默认不归类任何物品。`heavybullet_gen`、`hel_ric`、`water` 仍未调用。
- `near_miss_friendly_only=1`：只有玩家方 `GOODGUY` 普通战斗人员触发 whiz；平民、人质、被救援角色、VIP/HVT 和敌人不会触发。
- `armor_volume=1.0`、`human_volume=1.0`：身体护甲格挡声和肉体命中声的独立音量倍率。命中声从真实客户端伤害结果触发（护甲挡住 / 穿透 / 无甲肉体命中），而不是只依赖穿透轨迹。
- `hit_volume=1.0`：所有护甲/肉体命中声（敌我双方）的音量倍率。命中声和其他 FHB 音效一样受相机衰减。友方/队友命中使用 `hit_fade_start=8.0`（距离最近存活友军 8 米内满音量，到 `friendly_range=30` 平滑归零）。
- `hit_sound_delay_ms=25`：命中提示声会先入队，延迟这么短的时间再播放，让枪声先响起、避免枪声盖住命中声；设为 0 关闭延迟。
- `ricochet_damage_fraction=0.5`、`ricochet_penetration_fraction=0.5`：跳弹直接命中造成50%伤害，并使用该发子弹有效穿甲的50%。跳弹命中人体现在走正常的护甲/伤害结算（包括友伤），不再使用旧的按护甲等级直接拦截的静态预检查。
- `ricochet_crit_chance=1.0`：所有跳弹直接命中都有1%暴击率。`ricochet_angle_jitter_deg=2.0`：反射方向在任意径向做±2°的二维锥形随机散布（两个互相垂直的轴，X/Y/Z都会变化，不再只是上下角度），避免连续跳弹总是落在完全相同的位置；会钻回墙面一侧的样本会被拒绝（设为0关闭随机偏转）。
- `ricochet_angle=45`、`ricochet_angle_max=85`：命中方向与表面法线的夹角 ≤45° 时跳弹概率0%，从45°到85°线性升高到100%，≥85°必定跳弹。每次命中掷一次随机数；调试日志会显示概率和骰值。
- `ricochet_material_<name>`（wall、wood、metal、fence、thickmetal、armorsteel、human、plastic、soil、glass）：按材质调整跳弹概率，数值为百分点，在角度曲线算出的概率上加减后限制在0–100%。现有45–85°曲线作为金属基准，`metal`、`thickmetal`、`armorsteel` 的修正均为0。默认调整：`wall=-5`、`wood=-40`、`fence=-20`、`plastic=-25`、`soil=-60`；`human` 使用人体护甲路径，`glass` 永不跳弹，因此均为0。例如 60° 时金属基准为37.5%，`wood=-40` 后为0%，`plastic=-25` 后为12.5%。
- `[caliber.<name>] ricochet_scale`：按口径的跳弹概率百分比倍率，在角度和材质修正之后乘算：`最终概率 = clamp(角度概率 + 材质修正, 0%, 100%) × ricochet_scale / 100`，再限制在0–100%。默认：鹿弹30、鸟弹10、JHP和独头弹40、AP 120，其余子弹及未识别弹药100。编辑器的 Calibers 页面提供 **Ricochet scale (%)** 输入框。
- 被护甲挡住的钝伤会把客户端伤害副本清零，防止原版游戏生成穿透/飙血粒子；服务器已结算的钝伤血量不变。Triview 兼容模式的只读声音监听也会执行同样的抑制。
- 护甲钝伤公式：`钝伤基础伤害 × blunt_throughput × 钝伤倍率 × max(0, 1 − ratio × (1 − minFactor)) × clamp(有效AP / 护甲阈值, 0, 1)`，其中 `ratio = max(0, 护甲阈值 / 参考最大值)`（不把上限截到 1），`minFactor` 只在 `钝伤基础伤害 >= blunt_heavy_damage_threshold` 时取 `blunt_min_factor`，否则为 0；`有效AP` 是命中时经过穿透衰减后的弹药 AP。当前 `blunt_throughput=0.06`、`blunt_min_factor=0.50`、`blunt_heavy_damage_threshold=40`：以50基础伤害为例，30穿甲打70甲为0.54钝伤，50穿甲打60甲为1.25，50穿甲打70甲为0.89。伤害低于40且被达到/超过参考最大值的护甲完全挡住时，钝伤为0。
- `enemy_hit_range=22.0`、`enemy_hit_fade_start=8.0`：敌人被命中的护甲/肉体声拥有独立的更远听觉范围：距最近存活友军 8 米内满音量，然后平滑衰减到 22 米归零；不受普通 15 米声音范围限制。
- `post_human_material_volume=0.25`：同一发子弹先穿过人体、再命中墙/木/金属等材质时，后续材质声乘以该值压低，避免墙后命中声盖住人体命中声。
- `material_volume=0.9`：材料命中声的基础音量。
- `camera_attenuation=1`、`camera_inner_ratio=0.20`、`camera_outer_ratio=1.0`、`camera_min_volume=0.35`：当前画面中心附近保持全音量，向视野边缘平滑衰减到 0.35 的下限。视野取自当前 `Camera` 的视锥，所以相机平移和缩放都会影响响度。`hit_camera_attenuation=1` 和 `near_miss_camera_attenuation=1` 分别决定护甲/肉体命中反馈和近失弹 whiz/crack 是否遵守这项相机衰减；任一项设为0，该类声音就会保持原有距离淡出并按全音量播放。
- `friendly_fade_start=3.0`：距离最近存活友军多少米时开始友军距离衰减。音量先保持 100%，然后平滑（smoothstep）降到 `friendly_range=30` 米时的 0。超出范围后仍发起播放请求，但音量为 0，不直接跳过。`material_fade_distance=0` 会停用旧的仅材料友军距离衰减，避免出现第三层衰减。
- FHB 音效通过 `SoundManager::Play` 播放；命中反馈和近失弹使用各自的延迟队列，同一时刻到期时在音频混音器中叠加。
- 距离最近存活玩家方 `GOODGUY` 到 `friendly_range` 时音量平滑降到 0；超过后仍播放但音量为 0，而不是跳过。

Modloader 选项面板现在提供这些声音配置：友军听觉范围、普通声音衰减起点、敌人命中范围、敌人命中衰减起点、命中音量、命中声延迟、友方命中衰减起点、护甲命中音量、肉体命中音量、穿人后材质声倍率、材质命中音量、近失弹半径、近失弹音量、近失弹延迟、相机衰减开关、命中声相机衰减、近失弹相机衰减、相机最低音量。

仓库附带的音效文件为标准 16-bit PCM、44.1 kHz 双声道 WAV，只含 `fmt` 和 `data` 块，不含会触发游戏报错的 `LIST` 元数据块。

## 配置与编辑器

完整运行时配置位于上面的 `penetration.ini`。较完整的机制和配置参考：[README_zh.txt](README_zh.txt) · [README_en.txt](README_en.txt)。

`FHB_WallPen_Editor.exe` 可编辑穿透、口径、弹药映射、表面、衰减和护甲设置。`Scan_Ammo.bat` / `tools/classify_ammo.py` 会扫描已安装的游戏与创意工坊 XML，补全新弹药和口径。修改前请备份配置；大部分设置需要完全重启游戏。

## 仓库结构

```text
src/                 原生插件源码（C++17，CMake + MSVC x64）
editor/Program.cs    WinForms 配置编辑器源码
tools/               配置生成器与弹药分类器
defaults/            随附默认 penetration.ini
sounds/              随附音效
equipment/           随附 <BulletEffectRules> 规则示例及其它模组的规则 XML
native/              预构建发布 DLL
mod.xml              Door Kickers 2 模组清单
build.ps1            构建 native/FHB_Ballistics.dll
build_editor.ps1     构建 FHB_WallPen_Editor.exe
install.ps1          准备本地 mods_upload 文件夹
```

## 从源码构建

需要 Windows、Visual Studio 2022（使用 C++ 的桌面开发 / MSVC x64）、CMake 3.20+、Ninja 和 dk2ml 头文件。默认的 CMake 路径假定仓库位于 `<DoorKickers2>\mods_upload\<仓库文件夹>`，并会自动选择已安装的最新 `<DoorKickers2>\dk2ml-template-for-devs-v*\dk2ml` 开发模板（当前为 v2.1.0）。

```powershell
cd "<DoorKickers2>\mods_upload\FBI-HRT-Ballistics"
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\build_editor.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

`build.ps1` 把 DLL 输出到 `<DoorKickers2>\_fhb_build\FHB_Ballistics.dll`；`install.ps1` 会把 DLL、默认配置、文档、清单、图片、编辑器和 `equipment` XML 复制到 `<DoorKickers2>\mods_upload\FBI HRT Ballistics`。

如果 Modloader 头文件位于别处，可手动配置：

```powershell
cmake -S .\src -B ..\..\_fhb_build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDK2ML_INCLUDE="C:\path\to\dk2ml"
cmake --build ..\..\_fhb_build
```

## 致谢

- 各口径对墙体和木门的概率数据参考 [Wall Penetrating](https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547)。
- 兼容目标：[Triview Assault](https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717)。
- 加载 Triview Assault 时，FHB 保留表面穿透与声音系统；护甲/肉体命中提示通过只读的 `Human_Client::TakeDamage` 监听触发，不修改 Triview 的伤害流程。FHB 音效使用自己的 `fhb_` XML ID，不与 Triview 的音效条目共用。
- [Door Kickers 2 Modloader](https://github.com/gabrweu/doorkickers-modloader)。
- 插件、配置生成器与编辑器使用 DeepSeek Harness 开发。

## 许可

本仓库未附带许可证文件。重新分发本模组或其附带资源前，请先联系作者。
