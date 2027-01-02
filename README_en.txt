FBI HRT Ballistics - bullet penetration, damage attenuation, wooden breakage and real ricochet (dk2ml plugin)

===============================================================================================================



Known issues

------------

1. Wall breaching is off by default (break_walls=0). When enabled, the game's Wall_Server breaching path removes the whole wall segment rather than cutting only a local hole.

2. The optional glass material is reserved: no entity is mapped to it by default, it has no impact particles and it
   never ricochets. The reserved names heavybullet_gen, hel_ric and water are also not wired.

3. Ricochet tracers follow the source weapon's tracerTemplate; if that weapon has no visible tracer template, the
   ricochet also has no visible tracer.
4. Replay playback may omit FHB-added extra effects and ricochet tracers because replays store the game's orders
   rather than plugin state; native hit particles remain available.




Requirements

------------

1. Door Kickers 2 1.16 (game version 116).

2. dk2ml Modloader v2.1.0: dk2ml.dll and dbghelp.dll in the game folder, plus the matching symbol file

   (DoorKickers2.pdb or dk2ml-symbols-*.dk2sym).



Install

-------

1. Put the whole folder into <game folder>\mods_upload\ or subscribe to the Workshop item.

2. Start the game and enable FBI HRT Ballistics in the Mods menu.

3. Fully quit and restart the game so the native code loads.



Bullet-triggered F7 effects (XML)
---------------------------------

FHB also reads new <BulletEffectRules> documents from any equipment XML (the file name is free; no existing ammo
template is edited). A document can bind the F7 AI panel's status actions to an ammo name, run them in timed phases on
hit, and override that ammo's base damage, criticalChance and armorPenetration for the hit. The game's equipment loader
ignores the custom root.

The bundled equipment\bullet_effects_fhb.xml example sets HRT_NeedlePrick_Taser damage/criticalChance/armorPenetration
to zero, caps its range at 7.62 m, runs ForceSurrender on the hit and then Stun for 15000 ms on the next phase. Its priority -1 lets another
mod override the same ammo with a normal priority 0 rule.

For damage, criticalChance and armorPenetration, 0 zeroes the stat while 1 or omission keeps the ammo template's
value, distance curve and normal FHB attenuation. Any other non-negative value remains an absolute override.
The optional positive range attribute limits bullet travel in meters and also discards hits beyond it.

Supported effect types: Pin, Suppress, Clear Suppression, Stun, Burn, Knockback Right, Knockback Down,
Force Surrender, Force Unsurrender, Force VIP Reached and Force Arrest. All time and duration values are in
milliseconds. For an effect, time="-1" joins the previous phase (simultaneous), time="0" starts the next phase on the
following game frame, and a positive time is a delay in milliseconds after the previous phase. Stun/Burn duration
defaults to 1000 and 3000 ms. A separate phase after ForceSurrender/ForceUnsurrender waits for the native surrender
command to finish before the next phase runs; time="-1" is truly simultaneous, and another separate ForceArrest phase
auto-arrests after the stun. Higher-priority rules win for
the same ammo. An arrest order clears the arrestee's stun in FHB, so normal arrest, F7 Force Arrest and ForceArrest
can interrupt an active stun. Changes require a full game restart. Full syntax and notes: README.md / README.zh-CN.md.



Features

--------

- Ten ballistic materials plus block/pass: wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass,

  block (never penetrated) and pass (removed from the hit list). Plastic copies the thickmetal profile for fridges and

  plastic furniture and uses wall-style FX; soil copies fence for sandbags and uses wall-style FX; glass is a reserved

  100%-penetration material with no damage/AP loss, no FX and no default entity mapping. Unclassified blocking props

  play the soil impact sound without receiving soil penetration.

- Thick metal: ordinary vehicles and metal containers - very hard to penetrate, only full-power rifle

  rounds have a small chance.

- Armour steel: tanks, armoured vehicles (militaryvehicle, Humvee) and helicopters - never penetrated.

- Fences: only full-power rounds have a real chance (7.62x51 25%); intermediate rounds (7.62x39 class) get 2%, smaller

  calibers never get through.

- Every caliber group has its own chances, obstacle limit, armour gate, breakage hits, wall-breach hits and ricochet_scale (percent multiplier on the final angle+material ricochet chance; default 100).

- Ammunition coverage: 73 caliber groups, including 8.6 BLK, 6.5 CM, .300 WM, .338 LM/NM, 12.7x108/55,

  .50 Beowulf, 7.92x57 and 5.8x42, plus generic pistol/PDW/rifle/intermediate/full-power/anti-materiel/shotgun

  groups for obscure or fictional rounds. Exact rules cover the game and installed Workshop mods;

  tools\classify_ammo.py adds new ammunition automatically.

- Thin metal (metal doors, grates and garage doors) is easy to punch through for almost every round (60% or more at

  the first surface), but the damage loss is heavy: 40% kept after the first layer, 20% after the second.

- Damage falls with every surface crossed: wall=75,55,35 means a hit behind the first wall keeps 75%, behind the

  second 55%, behind the third 35%. A hit that is stopped still plays the surface's impact effect.

- The heaviest rounds (.338, .50BMG, 7.62x63) are limited to three surfaces.

- Human bodies have a separate per-body chance, limited by armor_ap.

- A dead human keeps blocking bullets as the human material for dead_body_block_ms milliseconds after death
  (default 500, 0 disables), simulating a round hitting the body before it has fully fallen. The corpse uses the
  human pass-through roll and attenuation but its equipment is not consulted; the block disappears when the delay
  expires.

- Shotgun pellet loads are evaluated per pellet. 12GABuck is balanced close to 9x19 (wood 35% / human 15%);
  12GABird keeps a lower but real chance (wood 15% / human 5%). Slugs and steel flechettes keep their dedicated
  high-penetration profiles.

- A shield carrier covers the target directly behind it: the damage of the blocked round is cancelled. Shield
  coverage uses the game's ProtectionArc angle and coveragePercent roll; a covered hit is then settled with FHB's
  armour penetration and reduction, with no blunt damage.

- Friendly fire (on by default): with friendly_fire=1 (or the Modloader switch "Friendly fire (teammates)"), a round

  also damages teammates on the shooter's side. The game's bullet filter normally removes those bodies from the ray;

  the plugin keeps them after the filter rejects them, so the game traces the body and applies armour, entry/exit

  effects and the shot's remaining penetration damage like any other hit. Set friendly_fire=0 for vanilla behaviour.

- Only wooden surfaces break from bullets. Metal doors, fences, walls and vehicles never break from one shot.

- Shotgun loads are classified by pellet count: 1 pellet = slug, around 8 = buckshot, around 24 = birdshot.

- Ricochet (see below).

- Bullet damage multiplier: X1, X1.5, X1.75, X2, X2.5 or X3; default X1.75. It applies to all bullet damage.



Ammunition types

----------------

- AP and JHP loads are split per family: pistol, PDW, rifle, intermediate, full-power and anti-materiel.

- A load only moves to its family AP group when its own penetration is actually high; a low-penetration load named AP

  stays on the base caliber.

- JHP keeps a poor barrier chance even in large calibers, cannot pass through bodies, and its wood penetration is

  well below the standard load of the same family (for example pistol JHP wood 20,3 vs 9x19 35,5); it still breaks

  wooden doors in fewer hits (6 instead of 12 or more).

- AP variants keep higher wall, wood, metal and human penetration than their standard family load and never fall

  below the standard load on fences or soil (for example .338 AP wall 70,25,5; fullpower AP fence/soil 35,18,5).



Ricochet

--------

- Trigger: the angle between the shot and the surface normal is greater than ricochet_angle (45 by default). The angle

  runs from 0 (straight on) to 90 (grazing), so a value above 90 disables ricochet.

- On a ricochet the plugin plays the metal spark effect and continues the shot as its own reflected ray:

  r = d - 2(d.n)n, cast 80 m from the impact point. A human hit takes real damage (ricochet_damage_base=20 scaled by

  the penetration attenuation); a surface hit plays its impact effect and stops.

- Applies to every registered material and to solid props without a material entry (cars, crates, furniture), which

  always use the metal spark effect.

- Set ricochet_damage=0 to keep only the sparks.

- Limitation: the engine's tracer does not follow the bounce, so the visual line stays straight while the damage is

  real.

- Penetration depth for thick collision boxes: max_thickness_cm (1000 by default).



Shields and armour

------------------

- Shields use the game's native ProtectionArc selection and coveragePercent roll. Once coverage passes, FHB applies the
  same armour penetration probability and damage reduction used for body armour; a blocked shield deals no blunt damage.

- When a round actually hits the shield and is stopped, the later damage call on the target behind the carrier is
  skipped outright (matched by the line of fire against the shield hit point), on both the server and the client, so
  that target takes no damage and plays no zero-damage hit effect.

- A round that is outside the active shield's arc, misses the coverage roll, or meets no active shield continues
  normally.

- A penetrated shield keeps shield_ap_retention_percent of the remaining AP (default 90%); a penetrated torso armour
  or helmet keeps armor_ap_retention_percent (default 95%). The current layer is still resolved with the incoming
  AP, then the retained AP is used by later armour layers on the same wearer and by later targets on the same shot.

- Residual damage and AP from penetrated shield and body-armour layers are carried to later armour layers, the limb
  fallback on the same wearer, and later targets. Limb fallback scales the damage carried into that layer by
  limb_damage_percent; it never falls back to the original bullet damage. A layer that blocks the round zeroes later
  hits on the same line of fire. Later targets then apply their own shield and armour to the carried values. Both
  retention values are percentages in the [armor] section of penetration.ini, and are also editable in the editor's
  Damage & general tab and the in-game Armor penetration panel; 100 keeps the previous no-AP-loss behaviour.



Armour penetration and blunt damage
-----------------------------------
- The armour module reuses the game's native coverage roll and handles only hits marked as covered and blocked; it does not roll coverage again.
- Torso armour selects a ProtectionArc by incoming direction; helmets use their 360-degree arc. The ammunition ArmorPenetration distance curve is used, with caliber armor_ap and default_armor_ap fallbacks.
- Penetration uses a continuous curve: realistic and hardcore share 0% at diff <= -5; 0% to 15% from -5 to 0; 15% to 85% from 0 to +5; 85-100% from +5 to +10; 100% at diff >= +10. Every AP value in between is evaluated continuously, so distance-decayed values such as 51-55 remain distinct and are not snapped to 5-point tiers. Custom uses the same shape with configurable parity and +5 penetration chances (defaults 15% and 85%); +10 remains 100% and the below-armor ramp stays fixed. Realistic armor damage reduction is 40% at parity and hardcore is 60%; both fall linearly to 0% at diff +5. Custom has configurable parity damage reduction (default 40%) and a configurable full-damage AP advantage (default +5). Vanilla keeps its original 15-point falloff. Protection 50 is the NIJ III / M80 reference, 60 is NIJ IV, and 51-59 are III+/III++ intermediate levels. A successful roll uses baseDamage * (1 - reduction); a failed roll keeps the hit blocked and applies blunt damage. The in-game "Armor penetration" panel exposes the core controls, body armor/helmet and shield AP retention, the four Custom tuning values and the debug switch; advanced values remain in penetration.ini.
- When an armoured target's native coverage roll misses and the bullet is not critical, it is treated as a limb hit and uses limb_damage_percent (default 60%) of the damage carried into that layer, including any residual from an earlier penetrated shield or armour layer. Targets with no armour use a configurable unarmored coverage roll (default 40%): that percentage uses the limb fallback, and the rest take normal full damage. The in-game panel exposes Enable limb damage, Limb damage percent and Unarmored coverage percent.


Configuration

-------------

%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\FHB_Ballistics\penetration.ini



Sections:

[general]       enabled, debug, friendly_fire, effects, safe_mode, max_obstacles, max_thickness_cm, ricochet,

                ricochet_angle, ricochet_damage, ricochet_damage_base, shield_block, compat_triview, break_action,

                break_walls, wall_break_damage / type / force / path, dead_body_block_ms

[attenuation]   damage kept per crossing, per material
[penetration_attenuation] armor-penetration value kept per crossing, per material

[surfaces]      entity template name = material (wall / wood / metal / fence / human / block / pass)

[caliber.<name>] chances, limit, break_shots, wall_break, armor_ap, ricochet_scale

[ammo]          ammo template name = caliber group (longest match wins)



Fully quit and relaunch the game after editing.



Settings editor

---------------

FHB_WallPen_Editor.exe



- --settings <path> selects the configuration file.

- Damage & general tab: penetration on/off, debug log, human pass-through, friendly fire, damage kept and penetration attenuation.

- Calibers tab: add/remove caliber groups, edit the material chances, limit, break_shots, wall_break, armor_ap and ricochet_scale.

- Damage kept / Penetration kept fields: edit the complete comma-separated per-layer list (up to 8 values; the last repeats).

- Ammo mapping and Surfaces tabs: ammunition mapping and entity-to-material binding.

- Scan ammo button: saves the open config, scans the game and Workshop XML, adds every missing ammo/caliber

  and reloads the lists. It needs Python 3 on PATH; the same scanner is tools\classify_ammo.py, and the mod folder

  also has a double-clickable Scan_Ammo.bat that updates both defaults and the user config.

- Quit the game before saving.



Compatibility

-------------

- Works alongside other dk2ml plugins; every hook passes the original call through.

- Triview Assault (<https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717>) is detected by its native DLL and

  switches the mod to surface penetration only.

- Wall Penetrating (https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547): keeps its enemy
  reaction options enabled; FHB handles bullet penetration and does not install a competing enemy AI.



Credits

-------

- Per-caliber wall and wooden-door chances based on the Wall Penetrating mod:

  <https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547>

- Triview Assault compatibility target: <https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717>

- Plugin, configuration generator and editor written with DeepSeek Harness.



Building (developers)

---------------------

- Plugin source in src\, built with CMake + Ninja + MSVC x64, output FHB_Ballistics.dll.

- Editor source in editor\Program.cs, built with csc.

- Configuration generator: tools\gen_config.ps1.

- Workshop page text: WORKSHOP_DESC_en.txt (English) and WORKSHOP_DESC_zh.txt (Chinese). These are the

  paste-ready copies; Steam may rewrite mod.xml, so keep the page text in these files.

- Missing-ammo classifier: tools\classify_ammo.py (wrapper: tools\classify_ammo.ps1 -Apply).

  It scans data\equipment, mods\ and the Steam Workshop, classifies every <Ammo> that has no exact

  rule yet by name, then by the owning firearm's caliberInfoText, then by category and armour

  penetration, and writes the missing lines plus a handful of new/generic calibers. Run it after

  gen_config.ps1; it is idempotent and prints a report.

  The Workshop path is derived from --game, then libraryfolders.vdf and the Steam registry; the app

  id comes from steam_appid.txt (1239080 for DK2). --workshop accepts the library root, steamapps,

  workshop, content, or the ...\1239080 folder itself.

- Door Kickers 2 Modloader: <https://github.com/gabrweu/doorkickers-modloader>
