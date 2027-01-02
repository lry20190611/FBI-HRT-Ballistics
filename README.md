# FBI HRT Ballistics

A native [dk2ml](https://github.com/gabrweu/doorkickers-modloader) plugin for **Door Kickers 2**. It adds caliber-based bullet penetration, layered damage and armor-penetration retention, wooden-door breakage, real ricochet, friendly fire, armor-block damage, AI reactions, and configurable impact audio.

[中文说明](README.zh-CN.md)

## Highlights

- **Materials:** `wall`, `wood`, `metal`, `fence`, `thickmetal`, `armorsteel`, `human`, `plastic`, `soil`, `glass`, plus `block` and `pass`.
- **Dead bodies:** a human who has just died keeps blocking bullets as `human` material for `dead_body_block_ms` (default 500 ms, 0 disables), so rounds that arrive before the body has fallen still roll human pass-through and attenuation.
- **Calibers:** per-caliber penetration chances, obstacle limits, damage retention, AP retention, armor gates, and breakage counts. AP/JHP loads get separate families; shotgun loads are split by pellet count.
- **Armor:** torso/helmet protection arcs, ammunition AP curves, armor-damage reduction, blunt damage, limb fallback, and shield-carrier cover. Residual damage and AP from penetrated shield/armor layers carry to later armor layers, the limb fallback on the same wearer, and later targets on the same shot; the limb fallback also scales the damage carried into that layer instead of re-using the original bullet damage. A blocked layer stops propagation. AP retention defaults to 90% for shields and 95% for torso armor/helmets (configurable in the editor, the in-game Armor penetration panel and penetration.ini). The Custom preset exposes same-tier and +5 penetration chances, parity damage reduction, and the full-damage AP advantage in the in-game panel.
- **Friendly fire:** teammates, civilians/hostages, and HVTs are controlled by separate settings. Other mods' `GOODGUY` units are supported without requiring the same group ID.
- **AI reactions:** enemies can duck, return fire after a penetrated shot, and fire through closed doors when they hear a trooper.
- **Bullet-triggered F7 effects:** new `<BulletEffectRules>` XML files bind the F7 AI panel's status actions to an ammo template and run them in timed phases on hit, and can override that ammo's base damage, critical chance and armor penetration without editing an ammo template.
- **Impact audio:** material hits, human hits, armor blocks, ricochet and near-miss whiz sounds. See [Sound](#sound).
- **Tools:** in-game option panel, standalone configuration editor, config generator, and automatic ammunition scanner.

## Requirements

- Door Kickers 2 **1.16** (game version 116)
- [dk2ml Modloader](https://github.com/gabrweu/doorkickers-modloader) v2.1.0 or a compatible build: `dk2ml.dll`, `dbghelp.dll`, and the matching symbols (`DoorKickers2.pdb` or `dk2ml-symbols-*.dk2sym`) in the game root.
- The optional editor is a contained `.NET Framework` WinForms executable; no runtime installation is needed on Windows 10/11.

## Installation

The repository includes the ready-to-use public build: `native/FHB_Ballistics.dll` and `FHB_WallPen_Editor.exe`.

1. Place this folder under `<DoorKickers2>\mods_upload\` (any folder name is fine; for example `FBI-HRT-Ballistics`).
2. Start Door Kickers 2, open the **Mods** menu, and enable **FBI HRT Ballistics**.
3. Fully restart the game so the native DLL is loaded.
4. Do not also put `FHB_Ballistics.dll` in `mods_native`; it would shadow the packaged copy.

To install from this repository while also building it, use the path layout under [Building from source](#building-from-source), then run `install.ps1`. It prepares `<DoorKickers2>\mods_upload\FBI HRT Ballistics` for local testing or Workshop upload.

## Bullet-triggered F7 effects (XML)

FHB can run the F7 AI panel's status actions when a bullet hits a human and can override that ammo's base damage, critical chance and armor penetration for the hit. This is a new rule document, not an edit to an `<Ammo>` template, and the file name is free. Put any `*.xml` under a mod's `equipment` folder; FHB loads documents whose root element is `<BulletEffectRules>` from the game's `data/equipment` and from `mods`, `mods_upload` and Workshop mods. The game's own equipment loader ignores that custom root.

The bundled [equipment/bullet_effects_fhb.xml](equipment/bullet_effects_fhb.xml) contains all available effect descriptions in its comments; its active rule is:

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

The rule replaces the taser's base damage, critical chance and armor penetration with zero and limits its range to 7.62 m; it applies `Force Surrender` on the hit, then runs `Stun` for 15,000 ms (15 seconds) as the next phase. `priority="-1"` lets another mod override this ammo with a normal rule (priority 0) in its own equipment XML.

`Ammo` attributes:

- `name` — required ammo template name, for example `HRT_NeedlePrick_Taser`.
- `enabled` — `1` (default) or `0`.
- `priority` — default `0`; the higher priority wins when several files define the same ammo, and at equal priority the later scanned file wins.
- `damage`, `criticalChance`, `armorPenetration` — for each stat, `0` zeroes it; `1` or omitting the attribute keeps the ammo template's value, distance curve and normal FHB attenuation; any other non-negative value is an absolute override at the same scale as `<Damage>`, `CriticalChancePercent` (percent, 0–100), or `<ArmorPenetration>` respectively. Overrides are applied after FHB's global bullet-damage multiplier and before surface attenuation and armor resolution, so zero stays zero through the rest of the hit.
- `range` — optional positive maximum bullet travel distance in meters from the shot origin. Hits beyond it are discarded, including FHB penetration extensions and FHB ricochet follow-up rays. This is a real distance, not a 0/1 sentinel (`range="1"` is one meter); omit it to keep the game's normal range.

`Effect` attributes:

- `type` — one of `Pin`, `Suppress`, `Clear Suppression`, `Stun`, `Burn`, `Knockback Right`, `Knockback Down`, `Force Surrender`, `Force Unsurrender`, `Force VIP Reached`, `Force Arrest`. Matching ignores case, spaces, `-` and `_`. These call the same native game functions or edit the same suppression field as the F7 buttons; `Knockback Right` uses `(1.75, 0, 0)`, `Knockback Down` uses `(0, 0, 1.75)`, both with force `1000`.
- `time` — milliseconds, default `0`. For the first effect, 0 or −1 targets the hit time (the hit hook queues it and it executes on the next game frame); a positive number is milliseconds after the hit. For later effects: `-1` joins the previous phase (effects in that phase run in document order), `0` starts the next phase and runs on the following game frame, and a positive number starts that many milliseconds after the previous phase's scheduled time.
- `duration` — for `Stun` and `Burn`, in milliseconds. Defaults are 1000 ms for Stun and 3000 ms for Burn, matching the F7 buttons.
- `enabled` — `1` (default) or `0`.

Notes:

- A separate phase after `ForceSurrender` or `ForceUnsurrender` waits until `m_isSurrendered` reaches the requested state and the native surrender command sequence drains before running. This preserves the gap between two manual F7 clicks; `time="-1"` intentionally keeps effects in the same phase without waiting. To make the same hit arrest the target after the stun, add `<Effect type="ForceArrest" time="0"/>` as another separate phase.
- FHB's `CmdQueueArrest` hook clears the arrestee's stun when any arrest order begins. Normal arrest orders, F7 Force Arrest and the XML `ForceArrest` effect can therefore interrupt an active stun instead of waiting for it to expire.
- A phase runs only if its target human is still alive and in the server human list. Dead, removed or reused entity pointers are skipped.
- Effects require FHB to be enabled, `hook_damage=1`, and the game to be running (not paused or replaying). `Force Arrest` uses the F7 target selection: the first living player after the target in the server list, and the native command establishes the arrest/follow relationship. `Force VIP Reached` acts on a player-side target exactly like the F7 button (or, when a player's bullet hits a non-player, uses the bullet owner as actor and the hit human as partner); it skips if no valid player-side actor exists.
- Changes are read at plugin initialization; fully restart the game after adding or editing rule XML. The init log reports rule/phase/effect counts and errors, and the first hits log `bullet rule hit: ammo=... target=... phases=...`.

## Sound

The sound system is configured in `[sounds]` inside:

```text
%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\FHB_Ballistics\penetration.ini
```

The in-game **Sound** section provides:

- **Enable FHB sound effects** — persists to `[sounds] enabled=1/0`.
- **Friendly hearing range (m)** — 15–120 m, default **30 m**; persists to `[sounds] friendly_range`.

### Default event mapping

| Event | Default |
|---|---|
| wall / fence | `fhb_concrete_hit` (distant: `fhb_concrete_distant`) |
| wood | `fhb_wood_hit` (distant: `fhb_wood_distant`) |
| metal / thickmetal / armorsteel | `fhb_metal_hit` (distant: `fhb_metal_distant`) |
| plastic (fridges and plastic furniture) | `fhb_plastic_hit` (distant: `fhb_plastic_distant`) |
| soil (sandbags) | `fhb_soil_hit` (distant: `fhb_soil_distant`) |
| glass (reserved material with its sound ready) | `fhb_glass_hit` (distant: `fhb_glass_distant`) |
| unclassified blocking props | soil sound (`fhb_soil_hit` / `fhb_soil_distant`) |
| human hit | `fhb_body_hit` (distant: `fhb_body_distant`) |
| body armor blocked | `fhb_bodyarmor_hit` (distant: `fhb_bodyarmor_distant`) |
| shield blocked | none from FHB (vanilla shield sound only) |
| ricochet | `fhb_ricochet` |
| near miss, all bullets | `fhb_near_miss_whiz` (6 variants) |
| near miss, audibleSoundRadius ≥ 10 | also class-specific crack (`_9`, `_545`, `_762`, `_shotgun`); crack is queued after 10 ms and the whiz follows after the configured gap |
| reserved, not called yet | `heavybullet_gen`, `hel_ric`, `water` (+ their `_distant` groups) |

Every value is a sound-library ID. FHB's own sounds are declared in `sounds/fhb_sounds_library.xml` and stored under `sounds/sfx/fhb/`, following the same `<Sound ID="..."><Path name="data/sounds/..."/></Sound>` layout as the game's `data/sounds/sounds_library.xml`. All custom IDs and filenames use the `fhb_` prefix to avoid collisions with vanilla or other mods. The custom WAV files are standard 16-bit PCM, 44.1 kHz stereo, with `fmt` and `data` chunks only (no `LIST` metadata chunk).

Other defaults:

- `near_miss_radius=1.2` — horizontal distance from the bullet path that counts as a near miss.
- `near_miss_whiz=fhb_near_miss_whiz`, `near_miss_crack=fhb_near_miss_crack` — every near miss plays the whiz group; `near_miss_crack` is the generic fallback. When the ammo template's `audibleSoundRadius` reaches `near_miss_crack_min_audible_radius=10`, a class-specific crack is queued 10 ms before the whiz: `near_miss_crack_9` for pistol/PDW, `near_miss_crack_545` for small-caliber rifles (5.45/5.56/5.8), `near_miss_crack_762` for larger rifles, `near_miss_crack_shotgun` for shotguns; <10 (or unknown radius) plays only the whiz.
- `near_miss_volume=1.0` — near-miss whiz volume multiplier. `near_miss_crack_volume=1.0` is an extra crack-only multiplier (total crack volume 1.0x at the default). `near_miss_delay_ms=10` is the base whiz delay for rounds without a crack; `near_miss_crack_delay_ms=10` queues the crack after 10 ms, and `near_miss_crack_gap_ms=10` queues its whiz 10 ms after the crack. Near-miss sounds follow both camera attenuation and the friendly-range fade.
- `distant_sound_distance=8.0` — impacts farther than this from the nearest living friendly use the `_distant` group when one exists; 0 disables distant selection. `plastic` copies the thickmetal penetration/retention profile and uses wall-style impact FX for fridges and plastic furniture; `soil` copies the fence profile for sandbags and uses wall-style impact FX; ricochets from either still use the metal spark effect. Unclassified blocking props play the soil sound without gaining soil penetration. `glass` is reserved only: 100% penetration with no damage/AP loss (attenuation 100, loss 0), no FX, glass sound ready, and no entity is mapped to it by default. `heavybullet_gen`, `hel_ric` and `water` remain reserved.
- `near_miss_friendly_only=1` — only player-side `GOODGUY` units trigger whiz; civilians, hostages, rescued units, VIP/HVT and enemies do not.
- `armor_volume=1.0`, `human_volume=1.0` — separate multipliers for the body-armour block and flesh-hit sounds. Hit sounds are triggered from the actual client damage result (armour stopped / penetrated or unarmoured flesh), not from the penetration trace alone.
- `hit_volume=1.0` — impact multiplier for every armor/flesh hit sound, friendly or enemy. Hit feedback follows camera attenuation like other FHB sounds. Friendly/squad hit feedback uses `hit_fade_start=8.0` (full volume within 8 m of the nearest living friendly, smoothstep to zero at `friendly_range=30`).
- `hit_sound_delay_ms=25` — hit feedback is queued and played after this short delay so the gunshot starts first and does not mask it; 0 disables the delay.
- `ricochet_damage_fraction=0.5`, `ricochet_penetration_fraction=0.5` — a direct ricochet hit deals 50% damage and uses 50% of the round's effective armor penetration. Bounced hits against humans now go through the normal armor/damage entry (including friendly fire) instead of the old static armor-level pre-check.
- `ricochet_crit_chance=1.0` — every direct ricochet hit has a 1% critical chance. `ricochet_angle_jitter_deg=2.0` — the reflected ray is scattered inside a random ±2° 2D cone (two perpendicular axes, affecting X/Y/Z alike, not just elevation) so repeated ricochets do not all land on exactly the same point; samples that would cross to the wall side are rejected (0 disables the jitter).
- `ricochet_angle=45`, `ricochet_angle_max=85` — angle from the surface normal: at ≤45° ricochet chance is 0%, from 45° to 85° it rises linearly to 100%, and at ≥85° a ricochet always occurs. Each impact rolls once; debug logs show the chance and roll.
- `ricochet_material_<name>` (wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass) — percentage-point chance adjustment added after the angle curve; the result is clamped to 0–100%. The existing 45–85° curve is the metal reference, and `metal`, `thickmetal`, `armorsteel` are all 0. Tuned defaults: `wall=-5`, `wood=-40`, `fence=-20`, `plastic=-25`, `soil=-60`; `human` and `glass` are 0 because bodies use the armor path and glass never ricochets. Example: at 60° the metal reference is 37.5%; `wood=-40` makes it 0%, while `plastic=-25` makes it 12.5%.
- `[caliber.<name>] ricochet_scale` — per-caliber percentage multiplier applied after the angle and material adjustments: `final = clamp(angle + material, 0%, 100%) × ricochet_scale / 100`, then clamped to 0–100%. Defaults: buck 30, bird 10, JHP and slug 40, AP 120, everything else (including unknown ammo) 100. The editor exposes it as **Ricochet scale (%)** on the Calibers tab.
- Armor-blocked (blunt) hits zero the client-side damage copy so the stock game cannot spawn penetration/blood particles; the server-side blunt health loss is unchanged. Triview compatibility mode applies the same suppression in its sound-only client listener.
- Armor blunt formula: `bluntBase × blunt_throughput × bluntScale × max(0, 1 − ratio × (1 − minFactor)) × clamp(pen / armorThreshold, 0, 1)`, where `ratio = max(0, armor threshold / reference max)` (not capped at 1) and `minFactor = blunt_min_factor` only when `bluntBase >= blunt_heavy_damage_threshold` (otherwise 0). `pen` is the effective ammo AP at the hit after penetration attenuation. Current `blunt_throughput=0.06`, `blunt_min_factor=0.50`, `blunt_heavy_damage_threshold=40`: for 50-damage hits, 30 AP vs 70 armor gives 0.54 blunt, 50 AP vs 60 armor gives 1.25 blunt, and 50 AP vs 70 armor gives 0.89 blunt. A low-damage hit (<40) fully stopped by armor at/above the reference max gives zero blunt.
- `enemy_hit_range=22.0`, `enemy_hit_fade_start=8.0` — enemy armor/flesh hit feedback has its own wider hearing range: full volume within 8 m of the nearest living friendly, then smoothstep to zero at 22 m. It is independent of the normal 15 m sound range.
- `post_human_material_volume=0.25` — material sounds (wall/wood/metal etc.) that belong to a shot which already crossed a human body are multiplied by this value, so the earlier armour/flesh hit cue is not masked by the wall behind it.
- `material_volume=0.9` — base volume of material impacts.
- `camera_attenuation=1`, `camera_inner_ratio=0.20`, `camera_outer_ratio=1.0`, `camera_min_volume=0.35` — volume is full near the center of the current camera view and fades smoothly toward the visible frame edge (floor 0.35). The view comes from the active `Camera` frustum, so panning and zooming both affect loudness. `hit_camera_attenuation=1` and `near_miss_camera_attenuation=1` independently choose whether armor/flesh hit feedback and near-miss whiz/crack follow this camera attenuation; set either to 0 to keep its own range fade at full volume.
- `friendly_fade_start=3.0` — distance from the nearest living friendly at which the friendly-distance fade begins. Volume stays at 100%, then falls smoothly (smoothstep) to zero at `friendly_range=30`. Outside the range the playback request is still issued with volume zero instead of being skipped. With `material_fade_distance=0` the old material-only friendly fade is disabled to avoid a third attenuation layer.
- FHB sound effects play through `SoundManager::Play`; hit feedback and near-miss sounds use their configured delay queues, and sounds that become due together overlap in the audio mixer.
- Attenuation reaches zero at `friendly_range` from the nearest living player-side `GOODGUY`; beyond it sounds are played at volume zero rather than skipped.

The Modloader options screen exposes these sound controls: friendly hearing range, friendly fade start, enemy hit range, enemy hit fade start, hit sound volume, hit sound delay, friendly hit fade start, armor hit volume, flesh hit volume, post-human material volume, material impact volume, near-miss radius, near-miss volume, near-miss delay, camera attenuation, hit camera attenuation, near-miss camera attenuation and camera volume floor.

The bundled WAV files are standard 16-bit PCM, 44.1 kHz stereo, with `fmt` and `data` chunks only (no `LIST` metadata chunk).

## Configuration and editor

The full runtime configuration lives at the `penetration.ini` path shown above. Long-form mechanics and option reference: [README_en.txt](README_en.txt) · [README_zh.txt](README_zh.txt).

`FHB_WallPen_Editor.exe` edits penetration, calibers, ammo mappings, surfaces, attenuation, and armor settings. `Scan_Ammo.bat` / `tools/classify_ammo.py` scans installed game and Workshop XML for new ammunition and calibers. Back up local changes before editing; the game must be fully restarted after changing most settings.

## Repository layout

```text
src/                 Native plugin source (C++17, CMake + MSVC x64)
editor/Program.cs    WinForms configuration editor source
tools/               Config generator and ammunition classifier
defaults/            Shipped default penetration.ini
sounds/              Bundled impact audio
equipment/           Bundled <BulletEffectRules> XML examples and other mods' rule files
native/              Prebuilt release DLL
mod.xml              Door Kickers 2 mod manifest
build.ps1            Build native/FHB_Ballistics.dll
build_editor.ps1     Build FHB_WallPen_Editor.exe
install.ps1          Prepare the local mods_upload folder
```

## Building from source

Requirements: Windows, Visual Studio 2022 (Desktop development with C++ / MSVC x64), CMake 3.20+, Ninja, and the dk2ml headers. The default CMake source expects the repository at `<DoorKickers2>\mods_upload\<repo folder>` and automatically selects the newest installed `<DoorKickers2>\dk2ml-template-for-devs-v*\dk2ml` developer template (currently v2.1.0).

```powershell
cd "<DoorKickers2>\mods_upload\FBI-HRT-Ballistics"
powershell -ExecutionPolicy Bypass -File .\build.ps1
powershell -ExecutionPolicy Bypass -File .\build_editor.ps1
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

`build.ps1` puts the DLL in `<DoorKickers2>\_fhb_build\FHB_Ballistics.dll`; `install.ps1` copies the DLL, defaults, docs, manifest, image, editor, and `equipment` XML into `<DoorKickers2>\mods_upload\FBI HRT Ballistics`.

If the Modloader headers are elsewhere, configure manually:

```powershell
cmake -S .\src -B ..\..\_fhb_build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDK2ML_INCLUDE="C:\path\to\dk2ml"
cmake --build ..\..\_fhb_build
```

## Credits

- Per-caliber wall and wooden-door chances based on [Wall Penetrating](https://steamcommunity.com/sharedfiles/filedetails/?id=3813074547).
- Compatibility target: [Triview Assault](https://steamcommunity.com/sharedfiles/filedetails/?id=3826617717).
- With Triview Assault loaded, FHB keeps its surface penetration and sound system; armor/flesh hit feedback uses a read-only `Human_Client::TakeDamage` listener so it does not modify Triview's damage flow. FHB's sounds use its own `fhb_` XML IDs and never share Triview's sound entries.
- [Door Kickers 2 Modloader](https://github.com/gabrweu/doorkickers-modloader).
- Plugin, configuration generator, and editor developed with DeepSeek Harness.

## License

No license file is included in this repository. Contact the author before redistributing the mod or its bundled assets.
