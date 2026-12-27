# Generates mods\FBI HRT Ballistics\defaults\penetration.ini from the game's own data plus the WallPen113 reference settings that ship
# with FBI HRT. Run it with write access to mods\FHB_Ballistics.
# After generating, run tools\classify_ammo.py --apply to fill ammunition from the other installed mods.
$ErrorActionPreference = 'Stop'
$game = 'E:\SteamLibrary\steamapps\common\DoorKickers2'
# Extra mods whose entities and ammunition are merged into the config as well.
$extraMods = @('E:\SteamLibrary\steamapps\workshop\content\1239080\3324749060',
               (Join-Path $game 'mods\Agent 47'))
$refIni = Join-Path $game 'mods\FBI HRT\!!!REQUIRED!!!\dk2ml\WallPen113\ammo_calibers.ini'
$out = Join-Path $game 'mods\FBI HRT Ballistics\defaults\penetration.ini'

# ---------------------------------------------------------------- ammunition: exact names from the reference, then data
$ammoMap = @{}
foreach ($line in Get-Content $refIni -Encoding UTF8) {
    $t = $line.Trim()
    if (-not $t -or $t.StartsWith(';') -or $t.StartsWith('[')) { continue }
    $eq = $t.IndexOf('=')
    if ($eq -lt 0) { continue }
    $name = $t.Substring(0, $eq).Trim()
    $caliber = $t.Substring($eq + 1).Trim()
if ($name -and $caliber) { $ammoMap[$name] = $caliber }
}
foreach ($name in @($ammoMap.Keys)) {
    if ($name -match '(?i)44\s*MAG') { $ammoMap[$name] = '.44MAG' }
}

function Get-AmmoNames {
    param([string[]]$files)
    $set = New-Object System.Collections.Generic.HashSet[string]
    foreach ($f in $files) {
        $text = Get-Content $f -Raw -ErrorAction SilentlyContinue
        if (-not $text) { continue }
        foreach ($m in [regex]::Matches($text, '<Ammo\b[^>]*\bname="([^"]+)"')) { [void]$set.Add($m.Groups[1].Value) }
    }
    $set
}

$ammoFiles = @(
    (Get-ChildItem (Join-Path $game 'data\equipment') -File -Filter '*ammo*.xml' | ForEach-Object { $_.FullName })
    (Get-ChildItem (Join-Path $game 'mods\FBI HRT\equipment') -File -Filter '*ammo*.xml' | ForEach-Object { $_.FullName })
    ($extraMods | ForEach-Object { Get-ChildItem (Join-Path $_ 'equipment') -File -Filter '*ammo*.xml' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName } }))
$dataAmmo = Get-AmmoNames -files $ammoFiles

# Pellet count per ammunition template: 1 pellet = slug, around 8 = buckshot, around 24 = birdshot.
$pellets = @{}
$ammoAp = @{}
foreach ($af in $ammoFiles) {
    $text = Get-Content $af -Raw -ErrorAction SilentlyContinue
    if (-not $text) { continue }
    foreach ($m in [regex]::Matches($text, '(?s)<Ammo\b([^>]*)>(.*?)</Ammo>')) {
        $nm = [regex]::Match($m.Groups[1].Value, 'name="([^"]+)"')
        if (-not $nm.Success) { continue }
        $np = [regex]::Match($m.Groups[2].Value, 'numPellets="(\d+)"')
        $pellets[$nm.Groups[1].Value] = if ($np.Success) { [int]$np.Groups[1].Value } else { 1 }
        $ap = [regex]::Match($m.Groups[2].Value, 'ArmorPenetration start="(\d+)"')
        $ammoAp[$nm.Groups[1].Value] = if ($ap.Success) { [int]$ap.Groups[1].Value } else { -1 }
    }
}

# Which family a base caliber belongs to, so an AP or JHP load can be moved to its family variant.
$familyOf = @{
    '.22LR' = 'pistol'; '9x18' = 'pistol'; '9x19' = 'pistol'; '7.62x25' = 'pistol';
    '.380ACP' = 'pistol'; '.40SW' = 'pistol'; '.45ACP' = 'pistol'; '10AUTO' = 'pistol';
    '.357' = 'large pistol'; '.44MAG' = 'large pistol'; '.50AE' = 'large pistol';
    '4.6x30' = 'pdw'; '5.7x28' = 'pdw';
    '5.45x39' = 'rifle'; '5.56x45' = 'rifle'; '6mmARC' = 'rifle';
    '7.62x39' = 'intermediate'; '9x39' = 'intermediate'; '.300BLK' = 'intermediate';
    '7.62x51' = 'fullpower'; '6.8x51' = 'fullpower'; '7.62x54R' = 'fullpower';
    '.303BRIT' = 'fullpower'; '7.62x63' = 'fullpower';
    '.338' = 'antimateriel'; '.50BMG' = 'antimateriel'
}

$every = New-Object System.Collections.Generic.HashSet[string]
foreach ($n in $dataAmmo) { [void]$every.Add($n.Trim()) }
foreach ($n in $ammoMap.Keys) { [void]$every.Add($n.Trim()) }
# An INI key cannot carry these; drop such names instead of writing a broken line.
$every = @($every | Where-Object { $_ -and $_ -notmatch '[=]' -and -not $_.StartsWith(';') -and -not $_.StartsWith('#') -and -not $_.StartsWith('[') })

# ---------------------------------------------------------------- entities: walls, doors, humans from vanilla + FBI HRT
function Get-Entities {
    param([string[]]$files)
    $rows = @()
    foreach ($f in $files) {
        $text = Get-Content $f -Raw -ErrorAction SilentlyContinue
        if (-not $text) { continue }
        foreach ($m in [regex]::Matches($text, '<Entity\b([^>]*)>')) {
            $attrs = $m.Groups[1].Value
            $name = [regex]::Match($attrs, 'name="([^"]*)"').Groups[1].Value
            $type = [regex]::Match($attrs, 'type="([^"]*)"').Groups[1].Value
            if ($name -and $type) { $rows += [pscustomobject]@{ Name = $name; Type = $type } }
        }
    }
    $rows
}

$entityFiles = (Get-ChildItem (Join-Path $game 'data\entities') -File -Filter '*.xml' | ForEach-Object { $_.FullName }) +
               (Get-ChildItem (Join-Path $game 'mods\FBI HRT\entities') -File -Filter '*.xml' | ForEach-Object { $_.FullName }) +
               ($extraMods | ForEach-Object { Get-ChildItem (Join-Path $_ 'entities') -File -Filter '*.xml' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName } })
$entities = Get-Entities -files $entityFiles

$walls = @($entities | Where-Object { $_.Type -eq 'Wall' } | Select-Object -ExpandProperty Name -Unique | Sort-Object)
$doors = @($entities | Where-Object { $_.Type -eq 'Door' } | Select-Object -ExpandProperty Name -Unique | Sort-Object)
$humans = @($entities | Where-Object { $_.Type -eq 'Human' } | Select-Object -ExpandProperty Name -Unique | Sort-Object)

# Engine helpers that are only collision devices, not real surfaces.
$notASurface = @('Custom Cover', 'FOV Blocker', 'FOV Blocker Destructible', 'Line Guide', 'Movement Blocker',
                 'Invisible Wall', 'Invisible Wall Destructible', 'Invisible Wall Low', 'Invisible Wall Rocks')
$walls = @($walls | Where-Object { $notASurface -notcontains $_ })

# Thin metal doors, gates and grates. Everything else that is a door counts as wood; glass is thin, so wood too.
$metalDoors = @('door_metal_sheet', 'door_metal_sheet_locked', 'gate_metal_sheet', 'gate_metal_sheet_locked',
                'gate_metal_short', 'gate_large_double', 'gate_large_double test', 'gate_large_double_sliding',
                'door_grate_01', 'door_grate_01_locked', 'door_grate_02', 'door_grate_02_locked',
                'door_glass_metal', 'door_elevator', 'door_flat_01', 'door_flat_01_locked',
                'gate_poor_01', 'gate_poor_01_locked', 'garage_door', 'garage_door_small')

# Static props that still stop bullets: thin metal fences and grates count as metal, thin wooden fences as wood.
# They are BasicEntity, so they never show up as Wall/Door and have to be listed by name pattern.
# Gate frames and the non-interactive ("imobile") twin of a door are the parts that make a wide gate look like it
# stops bullets on one half only.
$metalPropNames = @('remote_garage_gate', 'gate_large_mechanism', 'gate_large_double_imobile',
                    'gate_metal_sheet_imobile', 'door_flat_imobile', 'gate_metal_large', 'gate_poor_01_imobile')
$woodPropNames = @()
# Frames and trim around an opening: dropped from the hit list, so they neither block a bullet nor count as a surface.
$blockPropNames = @('Invisible Wall', 'Invisible Wall Destructible', 'Invisible Wall Low', 'Invisible Wall Rocks',
                     'Line Guide', 'Movement Blocker', 'Custom Cover', 'FOV Blocker', 'FOV Blocker Destructible')
$passPropNames = @('gate_frame_poor_01', 'gate_metal_short_frame', 'gate_large_double_frame', 'remote_garage_gate_frame')
$metalProps = @($entities | Where-Object { $_.Type -eq 'BasicEntity' } | Select-Object -ExpandProperty Name -Unique |
    Where-Object { $_ -match '^(fence_metal|fence_chainlink|pole_fence_metal)' -or $metalPropNames -contains $_ } |
    Sort-Object)
$woodProps = @($entities | Where-Object { $_.Type -eq 'BasicEntity' } | Select-Object -ExpandProperty Name -Unique |
    Where-Object { $_ -match '^(wooden_fence|fence_garden)' -or $woodPropNames -contains $_ } | Sort-Object)
$passProps = @($entities | Where-Object { $_.Type -eq 'BasicEntity' } | Select-Object -ExpandProperty Name -Unique |
    Where-Object { $passPropNames -contains $_ } | Sort-Object)

# ---------------------------------------------------------------- calibers: the reference parameters
# name, wall first/second/third/fourth, wood first/second/third/fourth, limit, human chance (percent, or 'vanilla')
$calibers = @(
    @{ Name = 'unknown';   Wall = @(0, 0, 0, 0);        Wood = @(0, 0, 0, 0);         Limit = 2; Human = '0' },
    @{ Name = '.22LR';     Wall = @(0, 0, 0, 0);        Wood = @(15, 0, 0, 0);        Limit = 2; Human = '10,0,0' },
    @{ Name = '9x18';      Wall = @(0, 0, 0, 0);        Wood = @(30, 5, 0, 0);        Limit = 2; Human = '10,0,0' },
    @{ Name = '9x19';      Wall = @(0, 0, 0, 0);        Wood = @(35, 5, 0, 0);        Limit = 2; Human = '15,3,0' },
    @{ Name = '7.62x25';   Wall = @(0, 0, 0, 0);        Wood = @(40, 10, 0, 0);       Limit = 2; Human = '25,8,0' },
    @{ Name = '.380ACP';   Wall = @(0, 0, 0, 0);        Wood = @(30, 5, 0, 0);        Limit = 2; Human = '8,0,0' },
    @{ Name = '.40SW';     Wall = @(0, 0, 0, 0);        Wood = @(35, 5, 0, 0);        Limit = 2; Human = '18,5,0' },
    @{ Name = '.45ACP';    Wall = @(0, 0, 0, 0);        Wood = @(35, 5, 0, 0);        Limit = 2; Human = '12,3,0' },
    @{ Name = '10AUTO';    Wall = @(0, 0, 0, 0);        Wood = @(55, 15, 0, 0);       Limit = 2; Human = '22,6,0' },
    @{ Name = '.357';      Wall = @(0, 0, 0, 0);        Wood = @(50, 10, 0, 0);       Limit = 2; Human = '22,8,0' },
    @{ Name = '.44MAG';    Wall = @(0, 0, 0, 0);        Wood = @(53, 12, 0, 0);       Limit = 2; Human = '25,9,0' },
    @{ Name = '.50AE';     Wall = @(0, 0, 0, 0);        Wood = @(55, 15, 0, 0);       Limit = 2; Human = '28,10,0' },
    @{ Name = '4.6x30';    Wall = @(5, 0, 0, 0);        Wood = @(70, 25, 5, 0);       Limit = 3; Human = '25,8,0' },
    @{ Name = '5.7x28';    Wall = @(5, 0, 0, 0);        Wood = @(70, 25, 5, 0);       Limit = 3; Human = '30,12,0' },
    @{ Name = '5.45x39';   Wall = @(10, 0, 0, 0);       Wood = @(85, 45, 15, 5);      Limit = 4; Human = '45,20,5' },
    @{ Name = '5.56x45';   Wall = @(10, 0, 0, 0);       Wood = @(85, 45, 15, 5);      Limit = 4; Human = '45,20,5' },
    @{ Name = '6mmARC';    Wall = @(20, 5, 0, 0);       Wood = @(90, 55, 20, 5);      Limit = 4; Human = '50,25,8' },
    @{ Name = '.300BLK';   Wall = @(10, 0, 0, 0);       Wood = @(80, 40, 10, 5);      Limit = 4; Human = '40,15,5' },
    @{ Name = '6.8x51';    Wall = @(30, 5, 0, 0);       Wood = @(95, 65, 30, 10);     Limit = 4; Human = '55,30,10' },
    @{ Name = '7.62x39';   Wall = @(10, 0, 0, 0);       Wood = @(85, 45, 15, 5);      Limit = 4; Human = '50,22,6' },
    @{ Name = '7.62x51';   Wall = @(25, 5, 0, 0);       Wood = @(90, 60, 25, 10);     Limit = 4; Human = '60,35,12' },
    @{ Name = '7.62x54R';  Wall = @(25, 5, 0, 0);       Wood = @(90, 60, 25, 10);     Limit = 4; Human = '60,35,12' },
    @{ Name = '.303BRIT';  Wall = @(25, 5, 0, 0);       Wood = @(90, 60, 25, 10);     Limit = 4; Human = '60,35,12' },
    @{ Name = '9x39';      Wall = @(10, 0, 0, 0);       Wood = @(80, 40, 10, 5);      Limit = 4; Human = '45,20,5' },
    @{ Name = '.338';      Wall = @(55, 15, 0, 0);      Wood = @(100, 90, 60, 30);    Limit = 3; Human = '70,45,20' },
    @{ Name = '.338LM';   Wall = @(55, 15, 0, 0);      Wood = @(100, 90, 60, 30);    Limit = 3; Human = '80,55,30' },
    @{ Name = '.338NM';   Wall = @(55, 15, 0, 0);      Wood = @(100, 90, 60, 30);    Limit = 3; Human = '80,55,30' },
    @{ Name = '.338 AP';  Wall = @(70, 25, 5, 0);      Wood = @(100, 90, 60, 30);    Limit = 4; Human = '85,60,35' },
    @{ Name = '7.62x63';   Wall = @(40, 8, 0, 0);       Wood = @(100, 80, 50, 20);    Limit = 3; Human = '70,45,20' },
    @{ Name = '.50BMG';    Wall = @(90, 45, 10, 0);     Wood = @(100, 95, 80, 50);    Limit = 3; Human = '85,60,30' },
    @{ Name = '12GA';      Wall = @(0, 0, 0, 0);        Wood = @(30, 5, 0, 0);        Limit = 2; Human = '25,8,0' },
    @{ Name = '12GABuck';  Wall = @(0, 0, 0, 0);        Wood = @(45, 10, 0, 0);       Limit = 3; Human = '25,8,0' },
    @{ Name = '12GABird';  Wall = @(0, 0, 0, 0);        Wood = @(20, 5, 0, 0);        Limit = 2; Human = '15,0,0' },
    @{ Name = '12GAslug';  Wall = @(10, 0, 0, 0);       Wood = @(80, 35, 10, 5);      Limit = 4; Human = '35,15,3' },
    @{ Name = '12GAFlechette'; Wall = @(0, 0, 0, 0);   Wood = @(35, 8, 0, 0);        Limit = 3; Human = '30,12,0' },
    @{ Name = '40mm';      Wall = @(0, 0, 0, 0);        Wood = @(0, 0, 0, 0);         Limit = 2; Human = '0' },
    @{ Name = 'pistol AP';        Wall = @(30, 5, 0, 0);        Wood = @(90, 50, 20, 5);      Limit = 3; Human = '35,12,0' },
    @{ Name = 'pistol JHP';       Wall = @(0, 0, 0, 0);         Wood = @(95, 70, 40, 15);     Limit = 2; Human = '5,0,0' },
    @{ Name = 'large pistol AP';  Wall = @(40, 10, 0, 0);       Wood = @(95, 65, 35, 12);     Limit = 3; Human = '45,18,5' },
    @{ Name = 'large pistol JHP'; Wall = @(0, 0, 0, 0);         Wood = @(100, 80, 50, 20);    Limit = 2; Human = '5,0,0' },
    @{ Name = 'pdw AP';           Wall = @(45, 10, 0, 0);       Wood = @(95, 60, 30, 10);     Limit = 3; Human = '45,20,5' },
    @{ Name = 'pdw JHP';          Wall = @(0, 0, 0, 0);         Wood = @(95, 70, 40, 15);     Limit = 2; Human = '5,0,0' },
    @{ Name = 'rifle AP';         Wall = @(55, 20, 5, 0);       Wood = @(100, 80, 50, 20);    Limit = 4; Human = '55,25,8' },
    @{ Name = 'rifle JHP';        Wall = @(0, 0, 0, 0);         Wood = @(95, 70, 40, 15);     Limit = 2; Human = '5,0,0' },
    @{ Name = 'intermediate AP';  Wall = @(50, 15, 5, 0);       Wood = @(100, 80, 50, 20);    Limit = 4; Human = '60,30,10' },
    @{ Name = 'intermediate JHP'; Wall = @(0, 0, 0, 0);         Wood = @(95, 70, 40, 15);     Limit = 2; Human = '5,0,0' },
    @{ Name = 'fullpower AP';     Wall = @(70, 35, 10, 0);      Wood = @(100, 90, 60, 30);    Limit = 4; Human = '70,45,18' },
    @{ Name = 'fullpower JHP';    Wall = @(10, 0, 0, 0);        Wood = @(95, 70, 40, 15);     Limit = 2; Human = '5,0,0' },
    @{ Name = 'antimateriel AP';  Wall = @(90, 50, 20, 0);      Wood = @(100, 90, 60, 30);    Limit = 4; Human = '90,70,40' },
    @{ Name = 'antimateriel JHP'; Wall = @(20, 0, 0, 0);        Wood = @(95, 70, 40, 15);     Limit = 2; Human = '10,0,0' }
)
$caliberNames = @{}
foreach ($c in $calibers) { $caliberNames[$c.Name] = $true }

# Ammo that has no exact entry falls back to these name parts. The longest match wins, so an exact name always beats a
# part. Ordered here from the most specific to the least.
$fallback = @(
    @('12GAFosterTypeSlug', '12GAslug'), @('12GABrennekeSlug', '12GAslug'), @('12GASabotSlug', '12GAslug'),
    @('12GAFrangibleSlug', '12GAslug'), @('FosterTypeSlug', '12GAslug'), @('BrennekeSlug', '12GAslug'),
    @('Flechette', '12GAFlechette'),
    @('300WM', '7.62x51'), @('300BLK', '.300BLK'), @('303BRIT', '.303BRIT'), @('12GA', '12GA'),
    @('44Mag', '.44MAG'),
    @('10AUTO', '10AUTO'), @('5.7x28', '5.7x28'), @('545x39', '5.45x39'), @('556', '5.56x45'),
    @('68X51', '6.8x51'), @('762x39', '7.62x39'), @('762x51', '7.62x51'), @('762x54', '7.62x54R'),
    @('762x63', '7.62x63'), @('762R', '7.62x54R'), @('46FMJ', '4.6x30'), @('46x30', '4.6x30'),
    @('9x18', '9x18'), @('9x19', '9x19'), @('9x39', '9x39'), @('918', '9x18'), @('919', '9x19'),
    @('50AE', '.50AE'), @('50BMG', '.50BMG'), @('357', '.357'), @('380', '.380ACP'), @('40MM', '40mm'),
    @('40FMJ', '.40SW'), @('40JHP', '.40SW'), @('45FMJ', '.45ACP'), @('45JHP', '.45ACP'),
    @('Slug', '12GAslug'), @('762', '7.62x51'), @('338', '.338')
)

# ---------------------------------------------------------------- emit
$lines = New-Object System.Collections.Generic.List[string]
function Add([string]$text) { $lines.Add($text) }

Add '; FBI HRT WP - wall penetration settings.'
Add ';'
Add '; Generated from Door Kickers 2 1.14 game data and the WallPen113 reference settings that ship with FBI HRT.'
Add '; Materials: wall, wood, metal (thin metal doors and gates) and human (a body a shot can pass through).'
Add '; The game reads this file once at start: fully quit and relaunch after changing it.'
Add ''
Add '[general]'
Add 'enabled=1'
Add 'debug=0'
Add '; Human pass-through: 0 = off, 1 = the game''s own flag (one body), 2 = per-body rolls'
Add 'human_mode=2'
Add '; Penetration spark/dust effects (the game''s own hit particles)'
Add 'effects=1'
Add '; Classify a template the list does not name from its name (Wall*, door_*, gate_*, fence_*)'
Add 'name_fallback=1'
Add '; Shots that break a registered wall or door; 0 = never. Per caliber below.'
Add '; break_action: 1 = break through the game damage path, 0/log = only report it.'
Add 'break_action=1'
Add '; Walls are left solid: their breach path removes the whole segment. 1 turns that back on.'
Add 'break_walls=0'
Add '; What a wall is hit with to cut a breach: damage, type (2 explosive, 3 melee, 4 destroy) and force.'
Add '; The mod grenade EffectRange uses damage=100 damageType=2 radius=0.55 for exactly one small hole.'
Add 'wall_break_damage=100'
Add 'wall_break_type=2'
Add 'wall_break_force=200'
Add 'wall_break_radius_cm=25'
Add '; 0 = generic entity damage (the path a bullet uses), 1 = Wall_Server::TakeDamage directly.'
Add 'wall_break_path=0'
Add '; Wall breach shot table: 0 = Realistic (wall_break values), 1 = Destruction (about half).'
Add 'wall_break_mode=0'
Add '; Area-based wall breaching: accumulate hits in a regional bucket, then cut once on threshold.'
Add 'wall_breach_area=1'
Add 'wall_breach_region_cm=40'
Add 'wall_breach_radius_cm=80'
Add '; A hit closer to grazing than this many degrees is deflected instead of pierced.'
Add 'ricochet=1'
Add 'ricochet_angle=45'
Add '; 1 = the ricochet continues as our own reflected ray and deals real damage.'
Add 'ricochet_damage=1'
Add 'ricochet_damage_base=20'
Add '; 1 = a shield carrier blocks the bullet instead of getting a body pass-through roll.'
Add 'shield_block=1'
Add '; 1 = when Triview Assault is loaded, keep to surface penetration only.'
Add 'compat_triview=1'
Add ''
Add '[limits]'
Add '; How many surfaces one bullet may cross (1-8). A caliber''s own "limit=" overrides this.'
Add 'max_obstacles=2'
Add '; How deep (cm) the trace may start past a hit to get out of a thick surface, before the shot is given up.'
Add 'max_thickness_cm=1000'
Add ''
Add '[attenuation]'
Add '; Share of the original damage a bullet keeps, by how many surfaces it has crossed.'
Add '; wall=75,55,35: the first wall keeps 75%, the second 55%, the third 35%.'
Add 'wall=75,55,35'
Add 'wood=85,65,45'
Add 'metal=60,40,25'
Add 'fence=70,50,30'
Add 'thickmetal=45,25,12'
  Add 'armorsteel=20,10,5'
  Add 'human=50,30,15'
  Add ''
  Add '[penetration_attenuation]'
  Add '; Share of armor-penetration value a bullet keeps after crossing a surface, percent.'
  Add '; A single value repeats on later layers; missing keys copy the parsed damage-kept value.'
  Add 'wall=93,80,68'
  Add 'wood=100,92,85'
  Add 'metal=93,78,65'
  Add 'fence=80,64,50'
  Add 'thickmetal=55,38,25'
  Add 'armorsteel=0'
  Add 'human=95,86,77'
  Add ''
  Add '[surfaces]'
Add '; Entity template name = material (wall, wood, metal, fence, human, block).'
Add '; Every entity the game builds can be listed, not only walls and doors.'
Add ''
Add '; --- fences: metal/chainlink are thin metal, wooden garden fences are wood, the rest stay fence ---'
foreach ($e in ($entities | Select-Object -ExpandProperty Name -Unique | Sort-Object)) {
    if ($e -match '^fence_(metal|chainlink)') { Add "$e=metal" }
    elseif ($e -match '^fence_(garden|wood)') { Add "$e=wood" }
    else { Add "$e=fence" }
}
Add ''
Add '; --- walls: vanilla ---'
foreach ($w in $walls) { if ($w -notmatch '^fence_') { Add "$w=wall" } }
Add ''
Add '; --- doors: wooden ones and glass (thin, low resistance) ---'
foreach ($d in $doors) { if ($metalDoors -notcontains $d) { Add "$d=wood" } }
Add ''
Add '; --- doors: thin metal sheets, gates and grates ---'
foreach ($d in $doors) { if ($metalDoors -contains $d) { Add "$d=metal" } }
Add ''
Add '; --- thin metal fences and grates (static props, entity type BasicEntity) ---'
foreach ($p in $metalProps) { if ($p -notmatch '^fence_') { Add "$p=metal" } }
Add ''
Add '; --- thin wooden fences (static props) ---'
foreach ($p in $woodProps) { if ($p -notmatch '^fence_') { Add "$p=wood" } }
Add ''
Add '; --- gates: thick metal grates and frames, always listed explicitly ---'
foreach ($e in ($entities | Select-Object -ExpandProperty Name -Unique | Sort-Object)) {
    if ($e -match '^gate_' -and $e -notmatch '(?i)wood') { Add "$e=metal" }
}
Add ''
Add '; --- armour steel: tanks, armoured vehicles, helicopters (never penetrated) ---'
foreach ($e in ($entities | Select-Object -ExpandProperty Name -Unique | Sort-Object)) {
    if ($e -match '(?i)(militaryvehicle|humvee|helicopter|chopper|tank)') { Add "$e=armorsteel" }
}
Add ''
Add '; --- thick metal: ordinary vehicles, fridges ---'
foreach ($e in ($entities | Select-Object -ExpandProperty Name -Unique | Sort-Object)) {
    if ($e -match '(?i)(militaryvehicle|humvee|helicopter|chopper|tank)') { continue }
    if ($e -match '(?i)fridge' -or $e -match '(?i)(car|truck|bus|vehicle|container)') { Add "$e=thickmetal" }
}
Add ''
Add '; --- frames and trim: removed from the hit list, they neither block a bullet nor count as a surface ---'
foreach ($p in $passProps) { Add "$p=pass" }
Add ''
Add '; --- invisible walls and indestructible walls: never pierced, never broken ---'
foreach ($w in $walls) { if ($w -match 'Unbreakable') { Add "$w=block" } }
foreach ($b in $blockPropNames) {
    if (@($entities | Where-Object { $_.Name -eq $b }).Count -gt 0) { Add "$b=block" }
}
Add ''
Add '; --- humans: vanilla and FBI HRT bodies a shot may pass through ---'
foreach ($h in $humans) { Add "$h=human" }
Add ''
Add '[ammo]'
Add '; Exact ammunition template name = caliber group (vanilla and FBI HRT).'
Add '; The longest matching name wins; anything else falls through to the name parts below.'
foreach ($name in ($every | Sort-Object)) {
    $cal = $ammoMap[$name]
    # Shotgun loads are split by pellet count: a slug hits once, buckshot about eight times, birdshot about twenty-four.
    if ($name -match '^i?12GA') {
        $pelletCount = if ($pellets.ContainsKey($name)) { $pellets[$name] } else { 1 }
        # .338 AP/API use a dedicated group; APFSDS stays anti-materiel.
    if ($name -match '(?i)^i?338.*AP') { $cal = if ($name -match '(?i)APFSDS') { 'antimateriel AP' } else { '.338 AP' } }
    $apValue = if ($ammoAp.ContainsKey($name)) { $ammoAp[$name] } else { -1 }
        $slugName = $name -match '(?i)SLUG|BRENNEKE|FOSTER|SABOT|FRANGIBLE'
        $flechetteName = $name -match '(?i)FLE(CHETTE)?(?:_|$)'
        $birdName = $name -match '(?i)BIRD'
        $buckName = $name -match '(?i)BUCK'
        # Flechettes are the multi-pellet shotgun load with high armour penetration (for example 12GA00FLE:
        # 9 pellets, AP 60). A slug name wins first, so 4-pellet high-AP slugs stay slugs.
        if ($slugName) {
            $cal = '12GAslug'
        } elseif ($flechetteName -or ($pelletCount -gt 1 -and $apValue -ge 60)) {
            $cal = '12GAFlechette'
        } elseif ($birdName) {
            $cal = '12GABird'
        } elseif ($buckName) {
            $cal = '12GABuck'
        } elseif ($pelletCount -le 1) {
            $cal = '12GAslug'
        } elseif ($pelletCount -ge 20) {
            $cal = '12GABird'
        } else {
            $cal = '12GABuck'
        }
    }
    if (-not $cal) {
        # Resolve through the same name-part rules the plugin uses, then write the answer out explicitly.
        $best = $null; $bestLen = 0
        foreach ($pair in $fallback) {
            if ($pair[0].Length -gt $bestLen -and $name.IndexOf($pair[0], [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                $best = $pair[1]; $bestLen = $pair[0].Length
            }
        }
        $cal = $best
    }
    if (-not $cal) { continue }
    # AP / JHP loads move to the variant of their family. A load called AP whose penetration is not actually higher
    # than its family stays on the base caliber. The exact map may already say "AP"/"JHP" (the old generic groups):
    # take the family from the ammo name in that case instead of leaving the historical generic group behind.
    # .50 API is an AP load even when its raw AP value is below the generic AP threshold.
    if ($name -match '(?i)^50cal_API') { $cal = 'antimateriel AP' }
    $isJhp = ($name -match '(?i)JHP') -or ($cal -eq 'JHP')
    $isAp = ($name -match '(?i)AP') -or ($cal -eq 'AP')
    if ($familyOf.ContainsKey($cal)) {
        $family = $familyOf[$cal]
    } else {
        $family = if ($name -match '(?i)(50BMG|338)') { 'antimateriel' }
                  elseif ($name -match '(?i)(762x51|762x54|762NATO|68x51|303BRIT|762x63|3006|300WM)') { 'fullpower' }
                  elseif ($name -match '(?i)(762x39|9x39|300BLK)') { 'intermediate' }
                  elseif ($name -match '(?i)(556|545|6mmARC|223)') { 'rifle' }
                  elseif ($name -match '(?i)(46x30|4\.6|MP7|57x28|5\.7|P90)') { 'pdw' }
                  else { 'pistol' }
    }
    $apValue = if ($ammoAp.ContainsKey($name)) { $ammoAp[$name] } else { -1 }
    if ($isJhp) {
        $cal = "$family JHP"
    } elseif ($isAp -and $apValue -ge 50) {
        $cal = "$family AP"
    }
    if (-not $caliberNames.ContainsKey($cal)) { continue }
    Add "$name=$cal"
}
Add ''
Add '; --- fallback name parts for ammunition that has no exact entry ---'
foreach ($pair in $fallback) { Add "$($pair[0])=$($pair[1])" }
Add ''
# Shots of a caliber that break a registered wall or door. Heavier rounds need fewer.
$breakShots = @{ 'unknown' = 0; '.22LR' = 60; '9x18' = 48; '9x19' = 44; '7.62x25' = 40; '.380ACP' = 48;
    '.40SW' = 36; '.45ACP' = 36; '10AUTO' = 32; '.357' = 32; '.44MAG' = 30; '.50AE' = 28; '4.6x30' = 28; '5.7x28' = 24;
    '5.45x39' = 16; '5.56x45' = 16; '6mmARC' = 14; '.300BLK' = 18; '6.8x51' = 12; '7.62x39' = 16; '7.62x51' = 12;
    '7.62x54R' = 12; '.303BRIT' = 12; '9x39' = 16; '.338' = 8; '7.62x63' = 8; '.50BMG' = 4; '12GA' = 80;
    '12GABuck' = 40; '12GABird' = 96; '12GAslug' = 3; '12GAFlechette' = 60; '40mm' = 0;
    '.338 AP' = 6; '.338LM' = 8; '.338NM' = 8;
    'pistol AP' = 20; 'pdw AP' = 16; 'rifle AP' = 12; 'intermediate AP' = 12; 'fullpower AP' = 8; 'antimateriel AP' = 4;
    'pistol JHP' = 6; 'pdw JHP' = 6; 'rifle JHP' = 6; 'intermediate JHP' = 6; 'fullpower JHP' = 6; 'antimateriel JHP' = 6;
    'large pistol JHP' = 6; 'large pistol AP' = 16 }

foreach ($c in $calibers) {
    Add "[caliber.$($c.Name)]"
    # Thin metal is easy to punch through for almost every round; the cost is paid in the attenuation below.
    # First stage at least 60%, later stages at least 25%, capped at 95%. The unknown fallback and 40mm grenades are
    # not bullets and must not gain penetration from that floor.
    $metal = @()
    if ($c.Name -eq 'unknown' -or $c.Name -eq '40mm') {
        $metal = @(0, 0, 0, 0)
    } else {
        for ($i = 0; $i -lt $c.Wall.Count; $i++) {
            $floor = if ($i -eq 0) { 60 } else { 25 }
            $bump = if ($i -eq 0) { 40 } else { 15 }
            $metal += [Math]::Min(95, [Math]::Max($floor, [int]$c.Wall[$i] + $bump))
        }
    }
    Add ("wall=" + (($c.Wall | ForEach-Object { $_ }) -join ','))
    Add ("wood=" + (($c.Wood | ForEach-Object { $_ }) -join ','))
    Add ("metal=" + ($metal -join ','))
    # Fences are thick: full-power rifle rounds keep the wall chance, intermediate rounds (7.62x39 class) only get a
    # tiny chance, and everything smaller never gets through.
    $fullPower = @('7.62x51', '6.8x51', '7.62x54R', '.303BRIT', '.338', '7.62x63', '.50BMG')
    $intermediate = @('7.62x39', '9x39', '.300BLK', '6mmARC')
    if ($fullPower -contains $c.Name) {
        $fence = @($c.Wall)
    } elseif ($intermediate -contains $c.Name) {
        $fence = @(2, 0, 0, 0)
    } else {
        $fence = @(0, 0, 0, 0)
    }
    Add ("fence=" + ($fence -join ','))
    $thickMetal = if ($fullPower -contains $c.Name) { '20,5,0,0' } else { '0,0,0,0' }
    Add ("thickmetal=" + $thickMetal)
    Add 'armorsteel=0,0,0,0'
    Add ("human=" + $c.Human)
    Add ("limit=" + $c.Limit)
    Add ("break_shots=" + $(if ($breakShots.ContainsKey($c.Name)) { $breakShots[$c.Name] } else { 0 }))
    # Wall breach: only full-power rifle rounds cut a hole, heavier ones need fewer hits. 0 = never.
    $wallBreak = @{ '.50BMG' = 4; '12.7x108' = 4; '.338' = 12; '.338LM' = 12; '.338NM' = 12; '.338 AP' = 12; 'antimateriel AP' = 12; 'antimateriel JHP' = 12; '6.8x51' = 24; '7.62x51' = 24; '7.62x54R' = 24; '.303BRIT' = 24; '.300WM' = 24; '7.62x63' = 24; '6.5CM' = 24; '7.92x57' = 24; 'generic fullpower' = 24; 'fullpower AP' = 24; 'fullpower JHP' = 24; '.300PRC' = 24; '6.8SPC' = 60; '6mmARC' = 60; '6.5Grendel' = 60; '.50Beowulf' = 60; '12.7x55' = 60; '8.6BLK' = 60; '7.62x39' = 100; '9x39' = 100; '.300BLK' = 100; '7.92x33' = 100; 'intermediate AP' = 100; 'intermediate JHP' = 100; 'generic intermediate' = 100; '5.56x45' = 120; '5.45x39' = 120; '5.8x42' = 120; 'generic rifle' = 120; 'rifle AP' = 120; 'rifle JHP' = 120 }
    Add ("wall_break=" + $(if ($wallBreak.ContainsKey($c.Name)) { $wallBreak[$c.Name] } else { 0 }))
    Add ''
}

# Write UTF-8 without a byte order mark: the game reads the file byte for byte, and a BOM would hide the first comment.
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllLines($out, $lines, $utf8NoBom)
Write-Host "wrote $out"
Write-Host ("  walls {0}, doors {1} (metal {2}), humans {3}" -f $walls.Count, $doors.Count,
    (@($doors | Where-Object { $metalDoors -contains $_ }).Count), $humans.Count)
Write-Host ("  ammo exact {0}, fallback {1}, calibers {2}" -f ($every.Count), $fallback.Count, $calibers.Count)
Write-Host ("  lines {0}" -f $lines.Count)
