FBI HRT Ballistics（FBI HRT 弹道学）—— 子弹穿透 / 伤害衰减 / 木质破碎 / 真实跳弹（dk2ml 插件）
=========================================================================

已知问题
--------
1. 墙体破口默认关闭（break_walls=0）。启用后会走游戏 Wall_Server 破坏路径，移除整段墙体，而不是只切出局部小洞。
2. 可选材质 glass 仍为预留：默认不归类任何物体，不播放命中粒子，也永不跳弹。保留名称 heavybullet_gen、hel_ric、water 同样尚未接线。
3. 跳弹轨迹使用源武器的 tracerTemplate；源武器没有可见 tracer 模板时，跳弹也不会有可见轨迹。
4. 回放可能缺少 FHB 额外特效和跳弹轨迹，因为回放只保存游戏指令；原版命中粒子仍然可用。

运行条件
--------
1. Door Kickers 2 1.16（game version 116）。
2. dk2ml Modloader v2.1.0：游戏根目录下要有 dk2ml.dll、dbghelp.dll，
   以及匹配的符号文件（DoorKickers2.pdb 或 dk2ml-symbols-*.dk2sym）。

安装
----
1. 把整个文件夹放进 <游戏目录>\mods_upload\ 或订阅创意工坊版本。
2. 启动游戏，在 Mods 菜单里启用 FBI HRT Ballistics。
3. 启用后需要“完全重启”游戏，原生代码才会加载。

子弹命中触发 F7 状态（XML）
--------------------------

FHB 还会从任意 equipment XML 读取新的 <BulletEffectRules> 文档（文件名不限；不修改任何现有弹药模板）。文档可把
F7 AI 面板的状态操作绑定到某种弹药，在命中后按时间轴分阶段执行，并可覆盖该弹药的基础 damage、criticalChance
和 armorPenetration。游戏自身的装备加载器会忽略这个自定义根节点。

仓库自带的 equipment\bullet_effects_fhb.xml 示例会把 HRT_NeedlePrick_Taser 的伤害、暴击和穿甲覆盖为零，射程限制为 7.62 米，
在命中时执行 ForceSurrender，下一阶段执行 15000 毫秒（15 秒）的 Stun。它的 priority=-1 允许其它模组用默认优先级 0 的规则覆盖同一种弹药。

damage、criticalChance、armorPenetration 三项都遵循同一规则：写 0 会归零；写 1 或省略则保持弹药模板原值、
距离曲线和正常的 FHB 衰减；其它非负数值仍是绝对值覆盖。
可选的 range 为正数，单位为米，用于限制子弹最大飞行距离并丢弃更远的命中。

支持的效果：Pin、Suppress、Clear Suppression、Stun、Burn、Knockback Right、Knockback Down、Force Surrender、
Force Unsurrender、Force VIP Reached、Force Arrest。所有 time 和 duration 的单位都是毫秒。time="-1" 表示与上一效果
同阶段（同时），time="0" 表示下一阶段并在下一游戏帧执行，正数表示在上一阶段之后延迟多少毫秒。Stun/Burn 的
duration 默认 1000 和 3000 毫秒。ForceSurrender/ForceUnsurrender 后面的独立阶段会等待原生投降命令完成后再执行；
time="-1" 才是真正同阶段同时执行。若要在眩晕后自动逮捕，再增加一个独立的 ForceArrest 阶段。
普通逮捕、F7 Force Arrest 和 ForceArrest 都会通过 FHB 清除被逮捕者的眩晕，因此逮捕可以中断眩晕。
同一种弹药由高优先级规则生效。修改 XML 后必须完全重启游戏。完整语法和说明见 README.md / README.zh-CN.md。

功能
----
- 十类弹道材料外加 block/pass：wall（墙）、wood（木）、metal（薄金属）、fence（围栏/厚墙）、
  thickmetal（厚金属）、armorsteel（装甲钢）、human（人体）、plastic（塑料家具）、soil（沙袋）、glass（预留玻璃），以及 block（不可穿透）、pass（从命中列表移除）。
  plastic 的穿透概率/衰减/穿甲衰减沿用 thickmetal，用于冰箱等塑料家具，特效用墙的；soil 沿用 fence，用于沙袋，特效用墙的；
  glass 预留：穿透概率100%、伤害/穿甲不损失、无特效、不默认归类物品，玻璃音效已接入。未分类阻挡物会播放 soil 音效，但不获得 soil 的穿透能力。
- 厚金属：普通载具和金属容器——很难穿透，只有全威力弹有少量机会。
- 装甲钢：坦克、装甲车（militaryvehicle / Humvee）、直升机——完全无法穿透。
- 围栏只有全威力弹有真实概率（7.62x51 25%）；中间威力弹（7.62x39 等）仅 2%；
  更小的口径完全无法穿透。
- 弹药覆盖：73 个口径组，包含 8.6 BLK、6.5 CM、.300 WM、.338 LM/NM、12.7x108/55、
  .50 Beowulf、7.92x57、5.8x42，以及用于冷门/虚构口径的 generic 手枪/PDW/步枪/中间威力/全威力/反器材/霰弹组。
  已覆盖游戏本体与已安装创意工坊的弹药；tools\classify_ammo.py 会自动补新弹药。
- 薄金属（金属门、铁网、车库门）对大多数子弹都容易穿透（首层 60% 起），
  但伤害衰减大（穿一层只保留 40%，第二层 20%）。
- 伤害按“穿透层数”递减：wall=75,55,35 表示穿第一堵墙保留 75%、第二堵 55%、第三堵 35%。
- 被挡住的命中也会播放该材料的命中特效。
- 最重的几档（.338、.50BMG、7.62x63）最多只能穿 3 层表面。
- 人体穿透：每具身体单独判定，概率递减；可用 armor_ap 门槛限制。
- 人物死亡后会在 dead_body_block_ms（默认 500 毫秒，0 关闭）内继续作为 human 材质阻挡子弹，模拟打在尚未
  完全倒下的身体上；沿用人体穿透判定和伤害衰减，不再读取尸体装备。延时结束后恢复正常。
- 鹿弹/鸟弹按单颗弹丸结算：12GABuck 穿透接近 9x19（木头首层 35%、人体 15%）；12GABird 较低但仍保留
  实际穿透机会（木头首层 15%、人体 5%）。独头弹与钢针弹（Flechette）保留各自的高穿透定位。
- 每个口径组都有独立的跳弹倍率 ricochet_scale（百分比；最终角度+材质跳弹概率乘以该值，100=不变，0=不跳弹）。
- 持盾者：盾牌按原版选择防护弧并掷覆盖率；覆盖命中后，用 FHB 的护甲穿甲概率和减伤结算，未穿透时不产生钝伤。
  盾挡住的那一发，对身后目标的伤害会被清零。
- 子弹友伤（默认开启）：friendly_fire=1（或 Modloader 中的“Friendly fire (teammates)”开关）时，子弹也会伤害同侧队友。
  游戏的子弹过滤器默认把同侧人体从射线里剔除；插件在过滤器返回“不命中”后保留该人体，之后完全交给游戏结算：
  护甲、穿透衰减、命中特效、死亡和统计都与正常命中一致。设 friendly_fire=0 可恢复原版（队友不会被子弹误伤）。
- 只有【木质】表面会被打坏；金属门、金属栅栏、墙、围栏、载具不会被打坏。
- 霰弹按弹丸数分档：1 发=独头弹、约 8 发=鹿弹、约 13 发以上=鸟弹。
- 跳弹（真实反弹）见下一节。

- 子弹整体伤害倍率：X1、X1.5、X1.75、X2、X2.5、X3，默认 X1.75，作用于全部子弹伤害。

弹药类型
--------
- AP 与 JHP 现在按口径族拆分：手枪、PDW、小口径步枪、中间威力、全威力、反器材。
- 只有“实际穿甲值足够高”的 AP 弹才会进入对应族的 AP 组；
  名字叫 AP 但穿甲值相对低的，仍留在原口径。
- JHP 即使口径很大，对掩体的穿透也很差；无法穿透人体；木头穿透概率明显低于同族标准弹
  （例如手枪 JHP 木头 20,3，而 9x19 为 35,5），但打木门需要的子弹更少（6 发，而不是 12 发以上）。
- AP 变体的墙、木头、金属、人体穿透高于同族标准弹，围栏和沙袋不低于标准弹
  （例如 .338 AP 墙 70,25,5；fullpower AP 围栏/沙袋 35,18,5）。低穿甲值、仅名字带 AP 的弹药仍留在原口径。

跳弹
----
- 触发条件：入射方向与表面法线的夹角大于 ricochet_angle（默认 45°）。
  夹角范围 0°（垂直命中）到 90°（完全擦过），所以设到 90 以上等于关闭跳弹。
- 触发后：播放金属火花，并且插件会用**自己的反射射线**继续这一发：
  反射方向 r = d − 2(d·n)n，沿 r 发射 80 米射线；
  命中人体 → 结算真实伤害（基础 ricochet_damage_base=20 × 穿透衰减）；
  命中表面 → 播放该材料命中特效后停止。
- 作用对象：所有已登记材料，**以及没有材料登记的固体物件**
  （汽车、箱子、家具等，统一用金属火花）。
- 关闭伤害结算可设 ricochet_damage=0（只保留火花效果）。
- 限制：引擎的弹道线/曳光不会跟着折，所以视觉上看到的是火花 + 命中，
  看不到折线；但伤害是真实的。

护盾与护甲
----------
- 盾牌先用原版规则选择当前 ProtectionArc，并按 coveragePercent 掷覆盖；覆盖命中后，FHB 使用与躯干甲相同的
  穿甲概率和减伤，但盾牌未穿透时不产生钝伤。
- 当一发子弹确实命中盾牌并被挡住时，插件会直接跳过持盾者后方目标后续的伤害调用
  （按弹道与盾牌命中点的几何关系匹配；服务端与客户端都跳过），后方目标既不受伤也不播放零伤害命中特效。
- 在防护弧之外、覆盖率未命中或没有激活盾牌的子弹会按正常路径继续。
- 击穿盾牌后保留剩余 AP 的 shield_ap_retention_percent（默认 90%）；击穿躯干甲或头盔后保留
  armor_ap_retention_percent（默认 95%）。当前这一层仍按衰减前的 AP 判定，衰减后的 AP 用于同一穿戴者
  的后续护甲层，以及同一发子弹命中的后续目标。
- 已击穿盾牌或护甲层的剩余伤害和 AP 会继续传给同一穿戴者的后续护甲层、四肢回退和同一发命中的后续目标；
  如果某层把子弹挡下，同一弹道上的后续目标伤害清零。四肢回退按进入该层时的剩余伤害计算 limb_damage_percent，
  不会退回原始子弹伤害。后续目标再用自己的盾牌和护甲对这两个剩余值进行结算。两项保留率都是 penetration.ini 中 [armor]
  段的百分比，也可在编辑器的 Damage & general 页和游戏内 Armor penetration 面板中调整；设为 100 表示不扣 AP。

护甲穿透与钝伤
--------------
- 护甲模块复用原版 coverage 掷骰，只处理“命中覆盖区且被护甲挡住”的原版事件，不重复掷 coverage。
- 躯干甲按来弹方向选择 ProtectionArc，头盔使用 360° arc；穿透值使用弹药 ArmorPenetration 距离曲线，并回退到 caliber armor_ap 与 default_armor_ap。
- 穿透概率使用连续曲线：realistic 和 hardcore 共用 diff<=-5 为 0%；-5 到 0 从 0% 升到 15%；0 到 +5 从 15% 升到 85%；+5 到 +10 从 85% 升到 100%；diff>=+10 为 100%。区间内每个 AP 值都连续计算，所以距离衰减产生的 51–55 等数值仍彼此不同，不会被归档成 5 点档位。Custom 使用同一形状，但同档和 +5 档击穿率可调（默认 15% 和 85%）；+10 档仍固定为 100%，护甲以下的上升段也固定。realistic 的护甲伤害衰减在同档为 40%，hardcore 为 60%，都在 diff +5 线性降到 0%。Custom 可调同档减伤（默认 40%）和完全免减伤所需 AP 优势（默认 +5）。vanilla 保留原来的 15 点衰减。防护 50 对应 NIJ III / M80，60 对应 NIJ IV，51–59 为 III+/III++ 中间等级。成功时使用 baseDamage×(1-reduction)，失败时保持 blocked 并施加钝伤。游戏内 “Armor penetration” 面板提供核心开关、防弹衣/头盔与盾牌 AP 保留率、四个 Custom 调节项和调试日志，高级参数仍在 penetration.ini。
- 有护甲的目标未命中覆盖区且非暴击时按四肢命中结算，使用进入该层时剩余伤害的 limb_damage_percent（默认 60%；盾牌/更早护甲击穿后的剩余伤害会先继承）；没有护甲的目标使用可配置的无护甲 coverage 判定（默认 40%），该比例走四肢回退，其余正常全额。游戏内面板提供 Enable limb damage、Limb damage percent 和 Unarmored coverage percent。
配置文件
--------
%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\FHB_Ballistics\penetration.ini

主要段落：
[general]       enabled、debug、friendly_fire、effects、safe_mode、max_obstacles、max_thickness_cm（默认 1000）、
                ricochet、ricochet_angle、ricochet_damage、ricochet_damage_base、
                shield_block、compat_triview、break_action、break_walls、wall_break_*、dead_body_block_ms
[attenuation]   每种材料按层递减的伤害保留百分比
[penetration_attenuation] 每种材料按层递减的穿透值保留百分比
[surfaces]      实体模板名 = 材料
[caliber.<口径>] 概率、层数、break_shots、wall_break、armor_ap、ricochet_scale
[ammo]          弹药模板名 = 口径组

修改配置后必须完全退出并重启游戏。

设置编辑器
----------
FHB_WallPen_Editor.exe

- --settings <路径> 指定配置文件。
- Damage & general 页：穿透开关、调试日志、人体穿透、子弹友伤、材料伤害保留与穿透衰减。
- Calibers 页：新增/删除口径组，编辑材料概率、层数、break_shots、wall_break、armor_ap、ricochet_scale。
- Damage kept / Penetration kept 栏：可直接编辑完整逗号分层列表（最多 8 个值，最后一个重复）。
- Ammo mapping / Surfaces 页：弹药映射与实体材料绑定。
- 顶部 Scan ammo 按钮：先保存当前配置，再扫描游戏本体与创意工坊 XML，自动补全缺失弹药/口径并重新加载列表。
  需要 PATH 中有 Python 3；同一个扫描器是 tools\classify_ammo.py，模组目录里还有可双击的
  Scan_Ammo.bat，会同时更新 defaults 与用户配置。
- 建议保存前完全退出游戏。

兼容性
------
- 与其他 dk2ml 插件共存：所有钩子都会放行原函数。
- Triview Assault（<https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717>）：检测到其原生 DLL 时进入兼容模式，只保留表面穿透。
- Wall Penetrating（<https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547>）：子弹穿透由 FHB 处理；Wall Penetrating 的敌人反应选项保持启用，FHB 不额外接管或替换其敌人 AI。

参考与致谢
----------
- 口径的墙 / 木门概率数据参考原模组 Wall Penetrating：
  <https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547>
- Triview Assault 兼容目标：
  <https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717>
- 插件、配置生成脚本与编辑器的开发使用了 DeepSeek Harness。

构建（开发者）
--------------
- 插件源码在 src\，CMake + Ninja + MSVC x64，输出 FHB_Ballistics.dll。
- 编辑器源码在 editor\Program.cs，用 csc 编译。
- 配置生成脚本：tools\gen_config.ps1。
- 创意工坊简介文本：WORKSHOP_DESC_en.txt（英文）与 WORKSHOP_DESC_zh.txt（中文）。
  这两个是可直接粘贴的备份；Steam 可能重写 mod.xml，所以简介以这两个文件为准。
- 缺失弹药自动分类：tools\classify_ammo.py（或 tools\classify_ammo.ps1 -Apply）。
  扫描 data\equipment、mods\ 与 Steam 创意工坊，把还没有精确规则的 <Ammo> 依次按
  弹药名、所属武器的 caliberInfoText、武器类别和穿甲值分类，写入缺失的弹药行，并补齐
  新的具体口径与通用口径。在 gen_config.ps1 之后运行；可重复执行，并会输出报告。
  创意工坊路径优先用 --workshop，否则从 --game、libraryfolders.vdf 和 Steam 注册表推导；
  app id 从 steam_appid.txt 读取（DK2 为 1239080）。--workshop 可以传库根目录、steamapps、
  workshop、content，或直接传 ...\1239080 目录。

- Door Kickers 2 Modloader: <https://github.com/gabrweu/doorkickers-modloader>
