// config.h - the plugin's own settings file (penetration.ini).
//
// The format is small on purpose: the editor writes it, the plugin reads it once in Init().
// Materials are Wall, Wood and Thin metal, each with its own chances and its own penetration loss; a surface may be
// bound to any entity template name, not only to walls and doors.
#pragma once

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace cfg {

enum Material { MAT_WALL = 0, MAT_WOOD = 1, MAT_METAL = 2, MAT_FENCE = 3, MAT_THICKMETAL = 4, MAT_ARMORSTEEL = 5, MAT_HUMAN = 6, MAT_PLASTIC = 7, MAT_SOIL = 8, MAT_GLASS = 9, MAT_COUNT = 10, MAT_NONE = -1, MAT_PASS = -2 };

enum { MAX_STAGES = 8 };

// Chance per obstacle crossed, in percent. The last value repeats when more obstacles are allowed than listed.
struct Chances {
    int pct[MAX_STAGES] = {0, 0, 0, 0, 0, 0, 0, 0};
    int count = 1;
};

struct Caliber {
    std::string name;
    Chances mat[MAT_COUNT];
    // Whether the newer material columns were present in this caliber's config block. Missing plastic/soil columns
    // inherit thickmetal/fence after parsing; glass defaults to 100% penetration.
    bool hasPlastic = false;
    bool hasSoil = false;
    bool hasGlass = false;
    // Human pass-through: per body, in order. "human=vanilla" leaves the game's own flag alone.
    bool humanUsesChance = false;
    Chances human;
    // Bodies are not pierced while the ammunition's armour penetration is below this; 0 disables the check.
    float armorAp = 0.0f;
    // Shots of this caliber needed to break a registered wall or door; 0 leaves it standing forever.
    int breakShots = 0;
    int wallBreakShots = 0; // hits that cut a breach in a thin wall; 0 = this caliber cannot break walls
    int limit = 2;  // obstacles a bullet of this caliber may cross, 1..MAX_STAGES
    bool enabled = true;
    // Percent multiplier applied to the final angle+material ricochet chance (100 = unchanged, 120 = +20%).
    float ricochetScale = 1.0f;
};

struct SurfaceRule {
    std::string name; // entity template name, exactly as the game data spells it
    int material;     // MAT_* or MAT_NONE to block
};

struct AmmoRule {
    std::string match;       // part of the ammo template name
    std::string caliberName; // the [caliber.<name>] group it belongs to
    int caliber = 0;
};

// Configurable impact audio. Each value is a comma-separated list of either a sound-library ID (for example
// "wall_break") or a game-relative .wav/.ogg path. Empty values are valid placeholders for a later custom sound.
struct SoundSettings {
    bool enabled = true;
    std::string wall = "fhb_concrete_hit";
    std::string wood = "fhb_wood_hit";
    std::string metal = "fhb_metal_hit";
    std::string fence = "fhb_concrete_hit";
    std::string thickmetal = "fhb_metal_hit";
    std::string armorsteel = "fhb_metal_hit";
    std::string wallDistant = "fhb_concrete_distant";
    std::string woodDistant = "fhb_wood_distant";
    std::string metalDistant = "fhb_metal_distant";
    std::string fenceDistant = "fhb_concrete_distant";
    std::string thickmetalDistant = "fhb_metal_distant";
    std::string armorsteelDistant = "fhb_metal_distant";
    std::string human = "fhb_body_hit";
    std::string armor = "fhb_bodyarmor_hit";
    std::string humanDistant = "fhb_body_distant";
    std::string armorDistant = "fhb_bodyarmor_distant";
    float humanVolume = 1.0f;
    float armorVolume = 1.0f;
    // All armor/flesh hit sounds get this extra impact multiplier. They also follow camera attenuation and
    // keep their own hit-range fade.
    float hitVolume = 1.0f;
    // Friendly/squad hit sounds start fading later than other sounds; still zero at friendlyRange.
    float hitFadeStart = 8.0f;
    // Delay armor/flesh hit feedback slightly so the gunshot starts first and does not mask it.
    int hitSoundDelayMs = 25;
    // Enemy hit feedback has its own, wider hearing range: full within enemyHitFadeStart, zero at enemyHitRange.
    float enemyHitRange = 22.0f;
    float enemyHitFadeStart = 8.0f;
    // Material impacts (wall/wood/metal/...) that happen after the same bullet has already crossed a human body
    // are lowered so the armor/flesh hit sound remains audible.
    float postHumanMaterialVolume = 0.25f;
    std::string ricochet = "fhb_ricochet";
    std::string nearMiss; // legacy fallback only
    std::string nearMissWhiz = "fhb_near_miss_whiz";
    std::string nearMissCrack = "fhb_near_miss_crack";
    std::string nearMissCrack9 = "fhb_near_miss_crack_9";
    std::string nearMissCrack545 = "fhb_near_miss_crack_545";
    std::string nearMissCrack762 = "fhb_near_miss_crack_762";
    std::string nearMissCrackShotgun = "fhb_near_miss_crack_shotgun";
    float nearMissRadius = 1.2f;
    float nearMissVolume = 1.0f;
    int nearMissDelayMs = 10;
    // Supersonic near miss: the crack is queued after this delay, then its whiz follows after the gap below.
    int nearMissCrackDelayMs = 10;
    int nearMissCrackGapMs = 10;
    float nearMissCrackVolume = 1.0f;
    // Crack is enabled only when the ammo's audibleSoundRadius reaches this many metres; below it only whiz plays.
    float nearMissCrackMinAudibleRadius = 10.0f;
    // Events farther than this from the nearest living friendly prefer the category's _distant group when it exists.
    float distantSoundDistance = 8.0f;
    // Material sound groups: glass/plastic/soil are active with their MAT_* materials; heavybullet/helRic/water stay reserved.
    std::string glass = "fhb_glass_hit";
    std::string glassDistant = "fhb_glass_distant";
    std::string heavybulletGen = "fhb_heavybullet_gen";
    std::string heavybulletGenDistant = "fhb_heavybullet_gen_distant";
    std::string helRic = "fhb_hel_ric";
    std::string plastic = "fhb_plastic_hit";
    std::string plasticDistant = "fhb_plastic_distant";
    std::string soil = "fhb_soil_hit";
    std::string soilDistant = "fhb_soil_distant";
    std::string water = "fhb_water_hit";
    // Only play FHB sounds when the event point is within this distance of a living player-side GOODGUY. 0 disables.
    float friendlyRange = 30.0f;
    // Volume is full within this distance of the nearest living friendly, then fades smoothly to zero at friendlyRange.
    float friendlyFadeStart = 3.0f;
    // Near-miss whiz is triggered only by a bullet passing close to a living GOODGUY unless this is disabled.
    bool nearMissFriendlyOnly = true;
    // Pick one comma-separated near_miss entry at random instead of playing all entries together.
    bool nearMissRandom = true;
    // Material-impact volume: full at materialFullDistance (nearest living friendly), fading to materialMinVolume
    // over materialFadeDistance metres. materialVolume is the overall starting volume (1.0 = game default).
    float materialVolume = 0.9f;
    float materialFullDistance = 3.0f;
    float materialFadeDistance = 0.0f; // camera/zoom gain is the primary distance fade in the combined mode
    float materialMinVolume = 0.15f;
    // Camera/view gain: full volume near the view center, fading to cameraMinVolume near the visible frame edge.
    bool cameraAttenuation = true;
    // Per-category exceptions to camera attenuation: leave a feedback sound at its full range gain when false.
    bool hitCameraAttenuation = true;
    bool nearMissCameraAttenuation = true;
    float cameraInnerRatio = 0.20f;
    float cameraOuterRatio = 1.0f;
    float cameraMinVolume = 0.35f;
};

struct Settings {
    bool enabled = true;
    bool debug = false;
    float bulletDamageMultiplier = 1.75f;
    // Diagnostic switches: each part can be turned off on its own, so a hang can be bisected without a rebuild.
    bool options = true;
    bool hookBullet = true;
    bool hookDamage = true;
    // 0: no human pass-through. 1: the game's own overpenetration flag, one body. 2: per-body rolls driven by the hit
    // list (with the flag still set, so a game that only honours the flag keeps working as before).
    int humanMode = 2;
    // After a human dies, the body keeps acting as a MAT_HUMAN blocker for this many milliseconds (0 disables).
    // Simulates rounds that hit a body before it has finished falling.
    int deadBodyBlockMs = 500;
    // Bullets from a trooper also damage teammates on the same side. The game's bullet filter normally removes them
    // from the ray, so the filter hook keeps them and the game settles the hit like any other.
    bool friendlyFire = true;
    // Friendly fire also damages hostages, civilians and rescued people (not enemies).
    bool friendlyFireCivilians = true;
    bool friendlyFireHvt = true;
    // Teammates closer than this to the shooter are not exposed to friendly fire (metres; 0 = off).
    float friendlyMinDistance = 1.0f;
    bool effects = true;
    // A template the list does not name is classified from the game's naming convention instead of being ignored.
    bool nameFallback = true;
    // true: actually break the surface through the game's damage path. false: only log that it would break.
    bool breakAction = true;
    // Keep FHB from accumulating wooden-door break damage on the shot fired by the native Breacher Shotgun lock-break
    // command. Protection is attached to that shot, so a long or empty reload before it does not expire it.
    bool preserveBreacherDoors = true;
    // Walls only take a breach through Wall_Server, and that path still deletes the whole segment; keep walls solid and
    // break doors only unless this is turned on.
    bool breakWalls = true;
    // What the wall is hit with to cut a breach. The breaching charge uses DAMAGE_EXPLOSIVE and a high value; the
    // fields are exposed so the right combination can be tried without rebuilding.
    int wallBreakDamage = 100;
    int wallBreakType = 2;
    int wallBreakForce = 200;
    // 0 sends the breach damage through the generic entity damage entry (the path a bullet uses), 1 through
    // Wall_Server::TakeDamage directly.
    int wallBreakPath = 0;
    // Wall breaching master switch (wall_breach_area): true uses area-based progress accumulation.
    // false disables FHB wall breaching completely; the legacy immediate per-wall path was removed.
    bool wallBreachArea = true;
    int wallBreachRegionCm = 40;
    int wallBreachRadiusCm = 80;
    // Native Damage.radius used by Wall_Server::TakeDamage to cut the wall hole. 0.25 m gives a moderate hole;
    // the game's EffectRange value 0.55 m produced a much larger breach than wanted.
    int wallBreakRadiusCm = 25;
    // Wall breach shot table: 0 = Realistic (the per-caliber wall_break values), 1 = Destruction (ceil(Realistic/2)).
    int wallBreakMode = 0;
    // Load the plugin but install nothing (no hooks, no options, no events): the isolation switch for a game that stops
    // accepting input after the in-game restart. Off by default; set safe_mode=1 to test without this plugin.
    bool safeMode = false;
    int maxObstacles = 2;
    // How deep the trace may be moved past the entry point to get out of the surface it just hit, in centimetres.
    // A thicker collision box (thick walls, grazing angles) needs a larger value.
    int maxThicknessCm = 100;
    // Ricochet switch. The angle range below spans the chance from 0% to 100%.
    bool ricochet = true;
    bool ricochetTracer = true;
    // Angle from the surface normal at which ricochet chance starts (0%) and ends (100%).
    int ricochetAngle = 45;
    int ricochetAngleMax = 85;
    // Percentage-point chance adjustment per material, added to the metal-based angle curve and clamped to 0-100.
    // Order: wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass.
    float ricochetMaterialBonus[MAT_COUNT] = {-5.0f, -40.0f, 0.0f, -20.0f, 0.0f, 0.0f, 0.0f, -25.0f, -60.0f, 0.0f};
    // A ricochet can continue as our own reflected ray and deal real damage along the bounce.
    bool ricochetDamage = true;
    int ricochetDamageBase = 20;
    float ricochetDamageFraction = 0.5f;
    float ricochetPenetrationFraction = 0.5f;
    float ricochetCritChance = 1.0f;
    // Maximum scatter angle of the ricochet ray in any radial direction (a 2D cone, not a single elevation axis).
    float ricochetAngleJitterDeg = 2.0f;
    // Shield protection uses the game's native ProtectionArc selection and coveragePercent roll. When coverage passes,
    // the FHB armour-penetration table decides whether the round penetrates; a blocked shield deals no blunt damage.
    bool shieldBlocks = true;
    // Triview Assault replaces the aiming and firing path. When its DLL is in the process, drop the parts of this mod
    // that change human hit flags or the client damage path and keep only surface penetration.
    bool compatTriview = true;
    // Reserved compatibility switch. FHB keeps penetration authoritative; WallPen's enemy reactions remain active.
    bool compatWallPen = true;
    // Dev prototype: enemies hit through a surface blind-fire back toward the shooter.
    bool aiCoverReaction = true;
    int aiCoverChance = 50;
    int aiCoverDelayMs = 500;
    int aiCoverRange = 30;
    int aiTargetMemoryMs = 3000;
    int aiMaxLayers = 2;
    bool aiSuppressOpenAir = false;
    int aiDoorChance = 50;
    int aiDoorRadius = 4;
    int aiSupportChance = 30;
    int aiSupportRadius = 8;
    // Armor penetration and blunt damage (Dev experiment). Surface retention is applied by the existing
    // DamagePre / MarkOne path; these values decide what happens after the native coverage roll reports a blocked hit.
    bool armorEnabled = true;
    bool armorPenetrationEnabled = true;
    bool armorBluntEnabled = true;
    bool armorHelmetEnabled = true;
    bool armorUseProtectionArc = true;
    bool armorUseDk2Coverage = true;
    bool armorDamagePenalty = true;
    float armorBluntThroughput = 0.06f;
    // Only high-damage hits keep a fraction of blunt throughput at a full reference-strength armour threshold.
    float armorBluntMinFactor = 0.50f;
    float armorBluntHeavyDamageThreshold = 40.0f;
    bool armorUseAmmoAp = true;
    bool armorFallbackCaliberAp = true;
    float armorDefaultAp = 30.0f;
    float armorReferenceMax = 70.0f;
    bool armorReferenceAuto = true;
    float helmetReferenceMax = 45.0f;
    bool helmetReferenceAuto = true;
    int armorPreset = 1; // 0 vanilla, 1 realistic, 2 hardcore, 3 custom
    float armorBluntScale = 1.0f;
    float helmetBluntScale = 1.0f;
    float armorReductionMax = 0.40f;
    // Custom preset only: parity and +5 penetration chances are percentages; full-advantage is
    // the AP difference at which Custom armor damage reduction reaches zero.
    float armorCustomP0Percent = 15.0f;
    float armorCustomP5Percent = 85.0f;
    float armorCustomFullAdvantage = 5.0f;
    bool armorLimbDamageEnabled = true;
    float armorLimbDamagePercent = 60.0f;
    float armorUnarmoredCoveragePercent = 40.0f;
    bool armorDebugLog = false;
    bool armorLogVerbose = false;
    bool armorLogToFile = false;
    bool armorUsesSurfaceRetention = true;
    bool bluntUsesSurfaceRetention = true;
    // Share of the remaining ammo AP kept after a penetrated layer. 1.0 disables AP decay for that layer.
    // Shield and body-armour/helmet values are percentages in the ini and fractions here.
    float armorApRetention = 0.95f;
    float shieldApRetention = 0.90f;
    int armorTestMode = 0; // 0 off, 1 force penetration, 2 force blunt
    SoundSettings sounds;
    // Damage kept per crossing, by layer: the first value for the first surface, the second for the second, the last
    // one repeats. wall=75,55,35 means one wall keeps 75%, the second 55%, the third 35% of the original damage.
    Chances attenuation[MAT_COUNT] = {
        {{75, 55, 35, 35, 35, 35, 35, 35}, 8},  // wall
        {{85, 65, 45, 45, 45, 45, 45, 45}, 8},  // wood
        {{60, 40, 25, 25, 25, 25, 25, 25}, 8},  // metal
        {{70, 50, 30, 30, 30, 30, 30, 30}, 8},  // fence
        {{45, 25, 12, 12, 12, 12, 12, 12}, 8},  // thick metal
        {{20, 10, 5, 5, 5, 5, 5, 5}, 8},        // armour steel
        {{50, 30, 15, 15, 15, 15, 15, 15}, 8},  // human
        {{45, 25, 12, 12, 12, 12, 12, 12}, 8},  // plastic (same profile as thick metal)
        {{70, 50, 30, 30, 30, 30, 30, 30}, 8},  // soil (same profile as fence)
        {{100, 100, 100, 100, 100, 100, 100, 100}, 8}, // glass: no damage loss
    };
    // Share of the armor-penetration value a bullet keeps after crossing a surface. Same shape as attenuation;
    // when [penetration_attenuation] is absent, the parsed damage attenuation is copied as its initial value.
    Chances penetrationAttenuation[MAT_COUNT] = {
        {{93, 80, 68, 68, 68, 68, 68, 68}, 8},            // wall
        {{100, 92, 85, 85, 85, 85, 85, 85}, 8},           // wood
        {{93, 78, 65, 65, 65, 65, 65, 65}, 8},            // metal
        {{80, 64, 50, 50, 50, 50, 50, 50}, 8},            // fence
        {{55, 38, 25, 25, 25, 25, 25, 25}, 8},            // thick metal
        {{0, 0, 0, 0, 0, 0, 0, 0}, 8},                    // armour steel
        {{95, 86, 77, 77, 77, 77, 77, 77}, 8},            // human
        {{55, 38, 25, 25, 25, 25, 25, 25}, 8},            // plastic (same profile as thick metal)
        {{80, 64, 50, 50, 50, 50, 50, 50}, 8},            // soil (same profile as fence)
        {{100, 100, 100, 100, 100, 100, 100, 100}, 8},    // glass: no armor-penetration loss
    };
    std::vector<Caliber> calibers;
    std::vector<SurfaceRule> surfaces;
    std::vector<AmmoRule> ammo;
    std::string error;

    int DefaultCaliber() const
    {
        for (size_t i = 0; i < calibers.size(); ++i) {
            if (calibers[i].name == "default") {
                return static_cast<int>(i);
            }
        }
        return 0;
    }

    // The material a template name is bound to, or MAT_NONE.
    int SurfaceMaterial(const char* name) const
    {
        if (!name || !*name) {
            return MAT_NONE;
        }
        for (const SurfaceRule& rule : surfaces) {
            if (EqualsIgnoreCase(rule.name.c_str(), name)) {
                return rule.material;
            }
        }
        // Office partitions exist in several mods under these exact names; do not rely on every old ini having them.
        if (EqualsIgnoreCase(name, "panel") || EqualsIgnoreCase(name, "wallpanel")) {
            return MAT_METAL;
        }
        if (EqualsIgnoreCase(name, "panel_wood")) {
            return MAT_WOOD;
        }
        if (!nameFallback) {
            return MAT_NONE;
        }
        // A template the list does not know: use the game's own naming convention, so modded doors, gates and fences
        // are not silently ignored.
        if (StartsWithIgnoreCase(name, "Wall")) {
            return MAT_WALL;
        }
        if (StartsWithIgnoreCase(name, "door_")) {
            if (ContainsIgnoreCase(name, "metal") || ContainsIgnoreCase(name, "grate") ||
                ContainsIgnoreCase(name, "security")) {
                return MAT_METAL;
            }
            return MAT_WOOD;
        }
        if (StartsWithIgnoreCase(name, "gate_")) {
            // Gates are metal grates and frames; only an explicitly wooden one takes the wood chance.
            if (ContainsIgnoreCase(name, "wood")) {
                return MAT_WOOD;
            }
            return MAT_METAL;
        }
        // These are thick cover/barricades and share the thick-wall "fence" material.
        // Check before the generic fence_ fallback: fence_stone is a thick wall, not a fence.
        if (StartsWithIgnoreCase(name, "barricade_concrete") || StartsWithIgnoreCase(name, "low_stone") ||
            StartsWithIgnoreCase(name, "fence_stone")) {
            return MAT_FENCE;
        }
        if (StartsWithIgnoreCase(name, "barricade_sack") || ContainsIgnoreCase(name, "sandbag") ||
            ContainsIgnoreCase(name, "sand_bag")) {
            return MAT_SOIL;
        }
        if (StartsWithIgnoreCase(name, "fence_metal") || StartsWithIgnoreCase(name, "fence_chainlink")) {
            return MAT_METAL;
        }
        if (StartsWithIgnoreCase(name, "pillar")) {
            if (EqualsIgnoreCase(name, "pillar_04")) {
                return MAT_NONE; // pillar_04 stays unclassified and impenetrable
            }
            return MAT_FENCE;
        }
        if (StartsWithIgnoreCase(name, "fence_garden")) {
            return MAT_WALL;
        }
        if (StartsWithIgnoreCase(name, "fence_green") || StartsWithIgnoreCase(name, "fence_test")) {
            return MAT_NONE; // green hedges do not block bullets; fence_test is editor-only
        }
        if (StartsWithIgnoreCase(name, "barricade_metal")) {
            return MAT_THICKMETAL;
        }
        if (StartsWithIgnoreCase(name, "fence_")) {
            // Fences are their own thick material: never fall back to the wall chance.
            return MAT_FENCE;
        }
        // Armour steel: tanks, armoured vehicles and helicopters stop every bullet.
        if (ContainsIgnoreCase(name, "militaryvehicle") || ContainsIgnoreCase(name, "humvee") ||
            ContainsIgnoreCase(name, "helicopter") || ContainsIgnoreCase(name, "chopper") ||
            ContainsIgnoreCase(name, "tank")) {
            return MAT_ARMORSTEEL;
        }
        // Plastic furniture and appliances (fridges, cabinets, sofas, ...). Explicit [surfaces] rules still win.
        if (ContainsIgnoreCase(name, "fridge") || ContainsIgnoreCase(name, "freezer") ||
            ContainsIgnoreCase(name, "cabinet") || ContainsIgnoreCase(name, "cupboard") ||
            ContainsIgnoreCase(name, "wardrobe") || ContainsIgnoreCase(name, "dresser") ||
            ContainsIgnoreCase(name, "sofa") || ContainsIgnoreCase(name, "couch") ||
            ContainsIgnoreCase(name, "armchair") || ContainsIgnoreCase(name, "furniture") ||
            ContainsIgnoreCase(name, "microwave") || ContainsIgnoreCase(name, "washing_machine") ||
            ContainsIgnoreCase(name, "dishwasher")) {
            return MAT_PLASTIC;
        }
        // Thick metal: ordinary vehicles, garage doors and metal containers.
        if (StartsWithIgnoreCase(name, "garage_door") || ContainsIgnoreCase(name, "car") ||
            ContainsIgnoreCase(name, "truck") ||
            ContainsIgnoreCase(name, "van ") || ContainsIgnoreCase(name, "bus") ||
            ContainsIgnoreCase(name, "vehicle") || ContainsIgnoreCase(name, "container")) {
            return MAT_THICKMETAL;
        }
        return MAT_NONE;
    }

    static bool StartsWithIgnoreCase(const char* text, const char* prefix)
    {
        for (; *prefix; ++text, ++prefix) {
            if (!*text || Lower(*text) != Lower(*prefix)) {
                return false;
            }
        }
        return true;
    }

    // The caliber group of an ammo template name: the longest matching rule wins, else "default".
    int CaliberForAmmo(const char* name) const
    {
        if (name && *name) {
            int best = -1;
            size_t bestLength = 0;
            for (const AmmoRule& rule : ammo) {
                if (rule.match.size() <= bestLength || !ContainsIgnoreCase(name, rule.match.c_str())) {
                    continue;
                }
                best = rule.caliber;
                bestLength = rule.match.size();
            }
            if (best >= 0) {
                return best;
            }
        }
        return DefaultCaliber();
    }

    int Limit(int caliber) const
    {
        const int limit = calibers[caliber].limit;
        return limit < 1 ? 1 : (limit > MAX_STAGES ? MAX_STAGES : limit);
    }

    // Damage kept after crossing the (index+1)-th surface of this material, as a fraction.
    float AttenuationAt(int material, int index) const
    {
        if (material < 0 || material >= MAT_COUNT) {
            return 1.0f;
        }
        const Chances& ch = attenuation[material];
        const int at = index < ch.count ? index : ch.count - 1;
        const int pct = ch.pct[at < 0 ? 0 : at];
        if (pct <= 0) {
            return 0.0f;
        }
        return pct >= 100 ? 1.0f : static_cast<float>(pct) / 100.0f;
    }

    // Armor penetration kept after crossing the (index+1)-th surface of this material, as a fraction.
    float PenetrationAttenuationAt(int material, int index) const
    {
        if (material < 0 || material >= MAT_COUNT) {
            return 1.0f;
        }
        const Chances& ch = penetrationAttenuation[material];
        const int at = index < ch.count ? index : ch.count - 1;
        const int pct = ch.pct[at < 0 ? 0 : at];
        if (pct <= 0) {
            return 0.0f;
        }
        return pct >= 100 ? 1.0f : static_cast<float>(pct) / 100.0f;
    }

    int BreakShots(int caliber) const
    {
        const Caliber& c = calibers[caliber];
        if (!c.enabled || c.breakShots < 0) {
            return 0;
        }
        return c.breakShots;
    }

    // Hits that cut a breach in a thin wall, or 0 when this caliber cannot break walls at all.
    int WallBreakShots(int caliber) const
    {
        const Caliber& c = calibers[caliber];
        if (!c.enabled || c.wallBreakShots <= 0) {
            return 0;
        }
        if (wallBreakMode == 1) {
            // Destruction is relative to the Realistic table, rounded up so even a single shot remains possible.
            return (c.wallBreakShots + 1) / 2;
        }
        return c.wallBreakShots;
    }

    int Chance(int caliber, int material, int depth) const
    {
        const Caliber& c = calibers[caliber];
        if (!c.enabled || material < 0 || material >= MAT_COUNT || depth < 0 || depth >= Limit(caliber)) {
            return 0;
        }
        const Chances& ch = c.mat[material];
        const int at = depth < ch.count ? depth : ch.count - 1;
        const int pct = ch.pct[at < 0 ? 0 : at];
        return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
    }

    int HumanChance(int caliber) const
    {
        return HumanChanceAt(caliber, 0);
    }

    // Chance to pass through the body at `index` (0 = nearest). -1 keeps the game's own behaviour.
    int HumanChanceAt(int caliber, int index) const
    {
        const Caliber& c = calibers[caliber];
        if (!c.enabled || !c.humanUsesChance) {
            return -1;
        }
        const int at = index < 0 ? 0 : (index < c.human.count ? index : c.human.count - 1);
        const int pct = c.human.pct[at];
        return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
    }

    static bool EqualsIgnoreCase(const char* a, const char* b)
    {
        for (; *a && *b; ++a, ++b) {
            if (Lower(*a) != Lower(*b)) {
                return false;
            }
        }
        return *a == *b;
    }

    static bool ContainsIgnoreCase(const char* haystack, const char* needle)
    {
        const size_t n = strlen(needle);
        if (!n) {
            return true;
        }
        for (const char* at = haystack; *at; ++at) {
            size_t i = 0;
            while (i < n && at[i] && Lower(at[i]) == Lower(needle[i])) {
                ++i;
            }
            if (i == n) {
                return true;
            }
        }
        return false;
    }

  private:
    static char Lower(char c)
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
};

// --- reading ---

inline std::string Trim(const std::string& text)
{
    size_t first = 0;
    size_t last = text.size();
    while (first < last && (text[first] == ' ' || text[first] == '\t' || text[first] == '\r' || text[first] == '\n')) {
        ++first;
    }
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t' || text[last - 1] == '\r' ||
                            text[last - 1] == '\n')) {
        --last;
    }
    return text.substr(first, last - first);
}

inline bool ReadWholeFile(const std::wstring& path, std::string* out)
{
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file) {
        return false;
    }
    char buffer[8192];
    size_t got = 0;
    out->clear();
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        out->append(buffer, got);
    }
    fclose(file);
    return true;
}

inline int ParseMaterialName(const std::string& value)
{
    if (Settings::EqualsIgnoreCase(value.c_str(), "wall")) {
        return MAT_WALL;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "wood")) {
        return MAT_WOOD;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "metal")) {
        return MAT_METAL;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "thickmetal") ||
        Settings::EqualsIgnoreCase(value.c_str(), "thick_metal")) {
        return MAT_THICKMETAL;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "armorsteel") || Settings::EqualsIgnoreCase(value.c_str(), "armoursteel") ||
        Settings::EqualsIgnoreCase(value.c_str(), "armor_steel") ||
        Settings::EqualsIgnoreCase(value.c_str(), "armour_steel")) {
        return MAT_ARMORSTEEL;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "fence")) {
        return MAT_FENCE;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "human")) {
        return MAT_HUMAN;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "plastic") || Settings::EqualsIgnoreCase(value.c_str(), "plastics")) {
        return MAT_PLASTIC;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "soil") || Settings::EqualsIgnoreCase(value.c_str(), "sandbag")) {
        return MAT_SOIL;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "glass")) {
        return MAT_GLASS;
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "pass") || Settings::EqualsIgnoreCase(value.c_str(), "ignore") ||
        Settings::EqualsIgnoreCase(value.c_str(), "ghost")) {
        return MAT_PASS; // removed from the hit list: neither penetrable nor blocking
    }
    if (Settings::EqualsIgnoreCase(value.c_str(), "block") || Settings::EqualsIgnoreCase(value.c_str(), "none")) {
        return MAT_NONE;
    }
    return MAT_WALL;
}

// "40,20" and "40 20" both give two stages; a single number is one stage.
inline void ParseChances(const std::string& value, Chances* out)
{
    out->count = 0;
    size_t at = 0;
    while (at < value.size() && out->count < MAX_STAGES) {
        while (at < value.size() && (value[at] == ',' || value[at] == ' ' || value[at] == '\t')) {
            ++at;
        }
        if (at >= value.size()) {
            break;
        }
        char* end = nullptr;
        const long number = strtol(value.c_str() + at, &end, 10);
        if (end == value.c_str() + at) {
            ++at; // not a number: skip the character
            continue;
        }
        out->pct[out->count++] = static_cast<int>(number);
        at = static_cast<size_t>(end - value.c_str());
    }
    if (out->count == 0) {
        out->pct[0] = 0;
        out->count = 1;
    }
}

// Reads the file into `out`. A missing file is not an error (the caller ships defaults); returns false only on a
// syntax error, which is explained in out->error.
// The shipped template has historically placed these keys under [general], while the parser reads them under
// [limits]. Accept them in both sections so hand-edited and default files actually take effect.
inline bool IsLimitsSetting(const std::string& key)
{
    static const char* const keys[] = {
        "max_obstacles", "max_thickness_cm", "ricochet", "ricochet_angle", "ricochet_damage",
        "ricochet_damage_base", "ricochet_damage_fraction", "ricochet_penetration_fraction",
        "ricochet_angle_max", "ricochet_tracer", "ricochet_material_wall", "ricochet_material_wood", "ricochet_material_metal",
        "ricochet_material_fence", "ricochet_material_thickmetal", "ricochet_material_armorsteel",
        "ricochet_material_human", "ricochet_material_plastic", "ricochet_material_soil", "ricochet_material_glass",
        "ricochet_crit_chance", "ricochet_angle_jitter_deg", "shield_block", "compat_triview",
        "compat_wallpen", "ai_cover_reaction", "ai_cover_chance", "ai_cover_delay_ms", "ai_cover_range",
        "ai_target_memory_ms", "ai_max_layers", "ai_suppress_open_air", "ai_door_chance", "ai_door_radius",
        "ai_support_chance", "ai_support_radius",
    };
    for (const char* name : keys) {
        if (Settings::EqualsIgnoreCase(key.c_str(), name)) {
            return true;
        }
    }
    return false;
}

inline bool ParseRicochetMaterialModifier(const std::string& key, const std::string& value, Settings* out)
{
    static const struct {
        const char* key;
        int material;
    } entries[] = {
        {"ricochet_material_wall", MAT_WALL}, {"ricochet_material_wood", MAT_WOOD},
        {"ricochet_material_metal", MAT_METAL}, {"ricochet_material_fence", MAT_FENCE},
        {"ricochet_material_thickmetal", MAT_THICKMETAL}, {"ricochet_material_armorsteel", MAT_ARMORSTEEL},
        {"ricochet_material_human", MAT_HUMAN}, {"ricochet_material_plastic", MAT_PLASTIC},
        {"ricochet_material_soil", MAT_SOIL}, {"ricochet_material_glass", MAT_GLASS},
    };
    for (const auto& entry : entries) {
        if (Settings::EqualsIgnoreCase(key.c_str(), entry.key)) {
            float bonus = static_cast<float>(strtod(value.c_str(), nullptr));
            if (bonus < -100.0f) bonus = -100.0f;
            if (bonus > 100.0f) bonus = 100.0f;
            out->ricochetMaterialBonus[entry.material] = bonus;
            return true;
        }
    }
    return false;
}

inline bool Parse(const std::string& text, Settings* out)
{
    enum Section { NONE, GENERAL, LIMITS, ATTENUATION, PENETRATION_ATTENUATION, AMMO, SURFACES, CALIBER, ARMOR, ARMOR_SOURCE, UI, SOUNDS } section = NONE;
    std::string line;
    // Skip a UTF-8 byte order mark: a hand-saved file may start with one, and it would hide the first comment.
    size_t at = (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
                 static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
                    ? 3
                    : 0;

    out->calibers.clear();
    out->surfaces.clear();
    out->ammo.clear();
    bool seenAttenuation[MAT_COUNT] = {};
    bool seenPenetrationAttenuation[MAT_COUNT] = {};

    int lineNumber = 0;
    while (at <= text.size()) {
        const size_t end = text.find('\n', at);
        line = Trim(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
        ++lineNumber;
        at = end == std::string::npos ? text.size() + 1 : end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') {
            if (line.size() >= 2 && line[0] == '[' && line.back() == ']') {
                const std::string name = Trim(line.substr(1, line.size() - 2));
                if (Settings::EqualsIgnoreCase(name.c_str(), "general")) {
                    section = GENERAL;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "limits")) {
                    section = LIMITS;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "attenuation")) {
                    section = ATTENUATION;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "penetration_attenuation")) {
                    section = PENETRATION_ATTENUATION;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "ammo")) {
                    section = AMMO;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "surfaces")) {
                    section = SURFACES;
                } else if (name.size() > 8 && Settings::EqualsIgnoreCase(name.substr(0, 7).c_str(), "caliber")) {
                    section = CALIBER;
                    Caliber cal;
                    cal.name = Trim(name.substr(8));
                    cal.limit = out->maxObstacles;
                    out->calibers.push_back(cal);
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "armor")) {
                    section = ARMOR;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "penetration_source")) {
                    section = ARMOR_SOURCE;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "ui")) {
                    section = UI;
                } else if (Settings::EqualsIgnoreCase(name.c_str(), "sounds") ||
                           Settings::EqualsIgnoreCase(name.c_str(), "sound_effects")) {
                    section = SOUNDS;
                } else {
                    section = NONE;
                }
            }
            continue;
        }

        const size_t equals = line.find('=');
        if (equals == std::string::npos) {
            out->error = "line " + std::to_string(lineNumber) + ": expected key=value";
            return false;
        }
        const std::string key = Trim(line.substr(0, equals));
        const std::string value = Trim(line.substr(equals + 1));

        const Section settingSection = section == GENERAL && IsLimitsSetting(key) ? LIMITS : section;
        switch (settingSection) {
        case GENERAL:
            if (Settings::EqualsIgnoreCase(key.c_str(), "enabled")) {
                out->enabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "bullet_damage_multiplier")) {
                out->bulletDamageMultiplier = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->bulletDamageMultiplier < 1.0f) out->bulletDamageMultiplier = 1.0f;
                if (out->bulletDamageMultiplier > 3.0f) out->bulletDamageMultiplier = 3.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "debug")) {
                out->debug = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "options")) {
                out->options = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hook_bullet")) {
                out->hookBullet = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hook_damage")) {
                out->hookDamage = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human_mode")) {
                out->humanMode = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->humanMode < 0 || out->humanMode > 2) {
                    out->humanMode = 2;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "dead_body_block_ms")) {
                out->deadBodyBlockMs = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->deadBodyBlockMs < 0) {
                    out->deadBodyBlockMs = 0;
                } else if (out->deadBodyBlockMs > 10000) {
                    out->deadBodyBlockMs = 10000;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_fire")) {
                out->friendlyFire = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_fire_civilians")) {
                out->friendlyFireCivilians = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_fire_hvt")) {
                out->friendlyFireHvt = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_min_distance")) {
                out->friendlyMinDistance = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->friendlyMinDistance < 0.0f) {
                    out->friendlyMinDistance = 0.0f;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "effects")) {
                out->effects = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "name_fallback")) {
                out->nameFallback = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "break_action")) {
                out->breakAction = value != "0" && !Settings::EqualsIgnoreCase(value.c_str(), "log");
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "preserve_breacher_doors")) {
                out->preserveBreacherDoors = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "break_walls")) {
                out->breakWalls = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_damage")) {
                out->wallBreakDamage = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_type")) {
                out->wallBreakType = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_force")) {
                out->wallBreakForce = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_path")) {
                out->wallBreakPath = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_breach_area")) {
                out->wallBreachArea = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_breach_region_cm")) {
                out->wallBreachRegionCm = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->wallBreachRegionCm < 5) {
                    out->wallBreachRegionCm = 5;
                }
                if (out->wallBreachRegionCm > 500) {
                    out->wallBreachRegionCm = 500;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_breach_radius_cm")) {
                out->wallBreachRadiusCm = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->wallBreachRadiusCm < 5) {
                    out->wallBreachRadiusCm = 5;
                }
                if (out->wallBreachRadiusCm > 500) {
                    out->wallBreachRadiusCm = 500;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_radius_cm")) {
                out->wallBreakRadiusCm = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->wallBreakRadiusCm < 5) {
                    out->wallBreakRadiusCm = 5;
                }
                if (out->wallBreakRadiusCm > 500) {
                    out->wallBreakRadiusCm = 500;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break_mode")) {
                out->wallBreakMode =
                    Settings::EqualsIgnoreCase(value.c_str(), "destruction") || value == "1" ? 1 : 0;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "safe_mode")) {
                out->safeMode = value != "0";
            }
            break;
        case LIMITS:
            if (Settings::EqualsIgnoreCase(key.c_str(), "max_obstacles")) {
                out->maxObstacles = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "max_thickness_cm")) {
                out->maxThicknessCm = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet")) {
                out->ricochet = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_tracer")) {
                out->ricochetTracer = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_angle")) {
                out->ricochetAngle = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_angle_max")) {
                out->ricochetAngleMax = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->ricochetAngleMax < 0) out->ricochetAngleMax = 0;
                if (out->ricochetAngleMax > 90) out->ricochetAngleMax = 90;
            } else if (ParseRicochetMaterialModifier(key, value, out)) {
                // Per-material percentage-point adjustment parsed above.
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_damage")) {
                out->ricochetDamage = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_damage_base")) {
                out->ricochetDamageBase = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_damage_fraction")) {
                out->ricochetDamageFraction = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->ricochetDamageFraction < 0.0f) out->ricochetDamageFraction = 0.0f;
                if (out->ricochetDamageFraction > 2.0f) out->ricochetDamageFraction = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_penetration_fraction")) {
                out->ricochetPenetrationFraction = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->ricochetPenetrationFraction < 0.0f) out->ricochetPenetrationFraction = 0.0f;
                if (out->ricochetPenetrationFraction > 2.0f) out->ricochetPenetrationFraction = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_crit_chance")) {
                out->ricochetCritChance = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->ricochetCritChance < 0.0f) out->ricochetCritChance = 0.0f;
                if (out->ricochetCritChance > 100.0f) out->ricochetCritChance = 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_angle_jitter_deg")) {
                out->ricochetAngleJitterDeg = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->ricochetAngleJitterDeg < 0.0f) out->ricochetAngleJitterDeg = 0.0f;
                if (out->ricochetAngleJitterDeg > 10.0f) out->ricochetAngleJitterDeg = 10.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "shield_block")) {
                out->shieldBlocks = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "compat_triview")) {
                out->compatTriview = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "compat_wallpen")) {
                out->compatWallPen = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_cover_reaction")) {
                out->aiCoverReaction = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_cover_chance")) {
                out->aiCoverChance = atoi(value.c_str());
                if (out->aiCoverChance < 0) {
                    out->aiCoverChance = 0;
                } else if (out->aiCoverChance > 100) {
                    out->aiCoverChance = 100;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_cover_delay_ms")) {
                out->aiCoverDelayMs = atoi(value.c_str());
                if (out->aiCoverDelayMs < 200) {
                    out->aiCoverDelayMs = 200;
                } else if (out->aiCoverDelayMs > 3000) {
                    out->aiCoverDelayMs = 3000;
                }
                out->aiCoverDelayMs = ((out->aiCoverDelayMs + 5) / 10) * 10;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_cover_range")) {
                out->aiCoverRange = atoi(value.c_str());
                if (out->aiCoverRange < 15) {
                    out->aiCoverRange = 15;
                } else if (out->aiCoverRange > 60) {
                    out->aiCoverRange = 60;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_target_memory_ms")) {
                out->aiTargetMemoryMs = atoi(value.c_str());
                if (out->aiTargetMemoryMs < 500) {
                    out->aiTargetMemoryMs = 500;
                } else if (out->aiTargetMemoryMs > 10000) {
                    out->aiTargetMemoryMs = 10000;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_max_layers")) {
                out->aiMaxLayers = atoi(value.c_str());
                if (out->aiMaxLayers < 1) {
                    out->aiMaxLayers = 1;
                } else if (out->aiMaxLayers > 4) {
                    out->aiMaxLayers = 4;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_suppress_open_air")) {
                out->aiSuppressOpenAir = atoi(value.c_str()) != 0;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_door_chance")) {
                out->aiDoorChance = atoi(value.c_str());
                if (out->aiDoorChance < 0) {
                    out->aiDoorChance = 0;
                } else if (out->aiDoorChance > 100) {
                    out->aiDoorChance = 100;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_door_radius")) {
                out->aiDoorRadius = atoi(value.c_str());
                if (out->aiDoorRadius < 2) {
                    out->aiDoorRadius = 2;
                } else if (out->aiDoorRadius > 12) {
                    out->aiDoorRadius = 12;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_support_chance")) {
                out->aiSupportChance = atoi(value.c_str());
                if (out->aiSupportChance < 0) {
                    out->aiSupportChance = 0;
                } else if (out->aiSupportChance > 100) {
                    out->aiSupportChance = 100;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ai_support_radius")) {
                out->aiSupportRadius = atoi(value.c_str());
                if (out->aiSupportRadius < 2) {
                    out->aiSupportRadius = 2;
                } else if (out->aiSupportRadius > 20) {
                    out->aiSupportRadius = 20;
                }
            }
            break;
        case ATTENUATION: {
            if (Settings::EqualsIgnoreCase(key.c_str(), "wall")) {
                ParseChances(value, &out->attenuation[MAT_WALL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wood")) {
                ParseChances(value, &out->attenuation[MAT_WOOD]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "metal")) {
                ParseChances(value, &out->attenuation[MAT_METAL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fence")) {
                ParseChances(value, &out->attenuation[MAT_FENCE]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "thickmetal") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "thick_metal")) {
                ParseChances(value, &out->attenuation[MAT_THICKMETAL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armorsteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armoursteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armor_steel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armour_steel")) {
                ParseChances(value, &out->attenuation[MAT_ARMORSTEEL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human")) {
                ParseChances(value, &out->attenuation[MAT_HUMAN]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "plastic")) {
                ParseChances(value, &out->attenuation[MAT_PLASTIC]);
                seenAttenuation[MAT_PLASTIC] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "soil")) {
                ParseChances(value, &out->attenuation[MAT_SOIL]);
                seenAttenuation[MAT_SOIL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "glass")) {
                ParseChances(value, &out->attenuation[MAT_GLASS]);
                seenAttenuation[MAT_GLASS] = true;
            }
            break;
        }
        case PENETRATION_ATTENUATION: {
            if (Settings::EqualsIgnoreCase(key.c_str(), "wall")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_WALL]);
                seenPenetrationAttenuation[MAT_WALL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wood")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_WOOD]);
                seenPenetrationAttenuation[MAT_WOOD] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "metal")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_METAL]);
                seenPenetrationAttenuation[MAT_METAL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fence")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_FENCE]);
                seenPenetrationAttenuation[MAT_FENCE] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "thickmetal") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "thick_metal")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_THICKMETAL]);
                seenPenetrationAttenuation[MAT_THICKMETAL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armorsteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armoursteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armor_steel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armour_steel")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_ARMORSTEEL]);
                seenPenetrationAttenuation[MAT_ARMORSTEEL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_HUMAN]);
                seenPenetrationAttenuation[MAT_HUMAN] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "plastic")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_PLASTIC]);
                seenPenetrationAttenuation[MAT_PLASTIC] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "soil")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_SOIL]);
                seenPenetrationAttenuation[MAT_SOIL] = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "glass")) {
                ParseChances(value, &out->penetrationAttenuation[MAT_GLASS]);
                seenPenetrationAttenuation[MAT_GLASS] = true;
            }
            break;
        }
        case AMMO: {
            AmmoRule rule;
            rule.match = key;
            rule.caliberName = value;
            out->ammo.push_back(rule); // the group is resolved once the whole file is read
            break;
        }
        case SURFACES: {
            SurfaceRule rule;
            rule.name = key;
            rule.material = ParseMaterialName(value);
            out->surfaces.push_back(rule);
            break;
        }
        case CALIBER: {
            Caliber& cal = out->calibers.back();
            if (Settings::EqualsIgnoreCase(key.c_str(), "wall")) {
                ParseChances(value, &cal.mat[MAT_WALL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wood")) {
                ParseChances(value, &cal.mat[MAT_WOOD]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "metal")) {
                ParseChances(value, &cal.mat[MAT_METAL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fence")) {
                ParseChances(value, &cal.mat[MAT_FENCE]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "thickmetal") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "thick_metal")) {
                ParseChances(value, &cal.mat[MAT_THICKMETAL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armorsteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armoursteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armor_steel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armour_steel")) {
                ParseChances(value, &cal.mat[MAT_ARMORSTEEL]);
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "vanilla")) {
                    cal.humanUsesChance = false;
                } else {
                    ParseChances(value, &cal.human);
                    cal.humanUsesChance = true;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "plastic")) {
                ParseChances(value, &cal.mat[MAT_PLASTIC]);
                cal.hasPlastic = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "soil")) {
                ParseChances(value, &cal.mat[MAT_SOIL]);
                cal.hasSoil = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "glass")) {
                ParseChances(value, &cal.mat[MAT_GLASS]);
                cal.hasGlass = true;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "limit")) {
                cal.limit = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_ap")) {
                cal.armorAp = static_cast<float>(strtod(value.c_str(), nullptr));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "break_shots")) {
                cal.breakShots = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_break")) {
                cal.wallBreakShots = static_cast<int>(strtol(value.c_str(), nullptr, 10));
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet_scale")) {
                float pct = static_cast<float>(strtod(value.c_str(), nullptr));
                if (pct < 0.0f) pct = 0.0f;
                if (pct > 1000.0f) pct = 1000.0f;
                cal.ricochetScale = pct / 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "enabled")) {
                cal.enabled = value != "0";
            }
            break;
        }
        case ARMOR:
            if (Settings::EqualsIgnoreCase(key.c_str(), "enabled") ||
                Settings::EqualsIgnoreCase(key.c_str(), "armor_enabled")) {
                out->armorEnabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "penetration_enabled")) {
                out->armorPenetrationEnabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_damage") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "blunt_enabled")) {
                out->armorBluntEnabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "helmet_enabled")) {
                out->armorHelmetEnabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "use_protection_arc")) {
                out->armorUseProtectionArc = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "use_dk2_coverage")) {
                out->armorUseDk2Coverage = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_damage_penalty")) {
                out->armorDamagePenalty = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_throughput")) {
                out->armorBluntThroughput = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorBluntThroughput < 0.0f) out->armorBluntThroughput = 0.0f;
                if (out->armorBluntThroughput > 0.30f) out->armorBluntThroughput = 0.30f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_min_factor")) {
                out->armorBluntMinFactor = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorBluntMinFactor < 0.0f) out->armorBluntMinFactor = 0.0f;
                if (out->armorBluntMinFactor > 1.0f) out->armorBluntMinFactor = 1.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_heavy_damage_threshold")) {
                out->armorBluntHeavyDamageThreshold = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorBluntHeavyDamageThreshold < 0.0f) out->armorBluntHeavyDamageThreshold = 0.0f;
                if (out->armorBluntHeavyDamageThreshold > 1000.0f) out->armorBluntHeavyDamageThreshold = 1000.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "custom_p0_percent")) {
                out->armorCustomP0Percent = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorCustomP0Percent < 0.0f) out->armorCustomP0Percent = 0.0f;
                if (out->armorCustomP0Percent > 100.0f) out->armorCustomP0Percent = 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "custom_p5_percent")) {
                out->armorCustomP5Percent = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorCustomP5Percent < 0.0f) out->armorCustomP5Percent = 0.0f;
                if (out->armorCustomP5Percent > 100.0f) out->armorCustomP5Percent = 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "custom_full_damage_advantage")) {
                out->armorCustomFullAdvantage = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorCustomFullAdvantage < 1.0f) out->armorCustomFullAdvantage = 1.0f;
                if (out->armorCustomFullAdvantage > 15.0f) out->armorCustomFullAdvantage = 15.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_reference_max")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "auto")) {
                    out->armorReferenceAuto = true;
                } else {
                    const float v = static_cast<float>(strtod(value.c_str(), nullptr));
                    if (v > 0.0f) {
                        out->armorReferenceMax = v;
                        out->armorReferenceAuto = false;
                    }
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "helmet_reference_max")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "auto")) {
                    out->helmetReferenceAuto = true;
                } else {
                    const float v = static_cast<float>(strtod(value.c_str(), nullptr));
                    if (v > 0.0f) {
                        out->helmetReferenceMax = v;
                        out->helmetReferenceAuto = false;
                    }
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_uses_surface_retention")) {
                out->armorUsesSurfaceRetention = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_uses_surface_retention")) {
                out->bluntUsesSurfaceRetention = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_ap_retention_percent")) {
                out->armorApRetention = static_cast<float>(strtod(value.c_str(), nullptr)) / 100.0f;
                if (out->armorApRetention < 0.0f) out->armorApRetention = 0.0f;
                if (out->armorApRetention > 1.0f) out->armorApRetention = 1.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "shield_ap_retention_percent")) {
                out->shieldApRetention = static_cast<float>(strtod(value.c_str(), nullptr)) / 100.0f;
                if (out->shieldApRetention < 0.0f) out->shieldApRetention = 0.0f;
                if (out->shieldApRetention > 1.0f) out->shieldApRetention = 1.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_test_mode")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "force_pen")) {
                    out->armorTestMode = 1;
                } else if (Settings::EqualsIgnoreCase(value.c_str(), "force_blunt")) {
                    out->armorTestMode = 2;
                } else {
                    out->armorTestMode = 0;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "limb_damage_enabled")) {
                out->armorLimbDamageEnabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "limb_damage_percent")) {
                out->armorLimbDamagePercent = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorLimbDamagePercent < 0.0f) out->armorLimbDamagePercent = 0.0f;
                if (out->armorLimbDamagePercent > 100.0f) out->armorLimbDamagePercent = 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "unarmored_coverage_percent")) {
                out->armorUnarmoredCoveragePercent = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorUnarmoredCoveragePercent < 0.0f) out->armorUnarmoredCoveragePercent = 0.0f;
                if (out->armorUnarmoredCoveragePercent > 100.0f) out->armorUnarmoredCoveragePercent = 100.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "limb_damage_multiplier")) {
                // Legacy multiplier key from the first limb-fallback build.
                out->armorLimbDamagePercent = static_cast<float>(strtod(value.c_str(), nullptr)) * 100.0f;
                if (out->armorLimbDamagePercent < 0.0f) out->armorLimbDamagePercent = 0.0f;
                if (out->armorLimbDamagePercent > 100.0f) out->armorLimbDamagePercent = 100.0f;
            }
            break;
        case ARMOR_SOURCE:
            if (Settings::EqualsIgnoreCase(key.c_str(), "use_ammo_armor_penetration")) {
                out->armorUseAmmoAp = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fallback_to_caliber_ap")) {
                out->armorFallbackCaliberAp = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "default_armor_ap")) {
                out->armorDefaultAp = static_cast<float>(strtod(value.c_str(), nullptr));
            }
            break;
        case UI:
            if (Settings::EqualsIgnoreCase(key.c_str(), "penetration_preset")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "vanilla")) {
                    out->armorPreset = 0;
                } else if (Settings::EqualsIgnoreCase(value.c_str(), "hardcore")) {
                    out->armorPreset = 2;
                } else if (Settings::EqualsIgnoreCase(value.c_str(), "custom")) {
                    out->armorPreset = 3;
                } else {
                    out->armorPreset = 1;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "blunt_scale_ui")) {
                out->armorBluntScale = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorBluntScale < 0.0f) out->armorBluntScale = 0.0f;
                if (out->armorBluntScale > 3.0f) out->armorBluntScale = 3.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "helmet_blunt_scale")) {
                out->helmetBluntScale = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->helmetBluntScale < 0.0f) out->helmetBluntScale = 0.0f;
                if (out->helmetBluntScale > 3.0f) out->helmetBluntScale = 3.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "reduction_max_ui")) {
                out->armorReductionMax = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->armorReductionMax < 0.0f) out->armorReductionMax = 0.0f;
                if (out->armorReductionMax > 1.0f) out->armorReductionMax = 1.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_reference_mode")) {
                // A numeric armor_reference_max in [armor] is an override even when the mode says auto.
                if (Settings::EqualsIgnoreCase(value.c_str(), "manual")) {
                    out->armorReferenceAuto = false;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "helmet_reference_mode")) {
                if (Settings::EqualsIgnoreCase(value.c_str(), "manual")) {
                    out->helmetReferenceAuto = false;
                }
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "debug_log")) {
                out->armorDebugLog = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "log_verbose")) {
                out->armorLogVerbose = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "log_to_file")) {
                out->armorLogToFile = value != "0";
            }
            break;
        case NONE:
            break;
        case SOUNDS:
            if (Settings::EqualsIgnoreCase(key.c_str(), "enabled")) {
                out->sounds.enabled = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall")) {
                out->sounds.wall = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wood")) {
                out->sounds.wood = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "metal")) {
                out->sounds.metal = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fence")) {
                out->sounds.fence = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "thickmetal") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "thick_metal")) {
                out->sounds.thickmetal = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armorsteel") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armor_steel")) {
                out->sounds.armorsteel = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human")) {
                out->sounds.human = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor")) {
                out->sounds.armor = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wall_distant")) {
                out->sounds.wallDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "wood_distant")) {
                out->sounds.woodDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "metal_distant")) {
                out->sounds.metalDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "fence_distant")) {
                out->sounds.fenceDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "thickmetal_distant") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "thick_metal_distant")) {
                out->sounds.thickmetalDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armorsteel_distant") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "armor_steel_distant")) {
                out->sounds.armorsteelDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human_distant")) {
                out->sounds.humanDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_distant")) {
                out->sounds.armorDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "glass")) {
                out->sounds.glass = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "glass_distant")) {
                out->sounds.glassDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "heavybullet_gen")) {
                out->sounds.heavybulletGen = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "heavybullet_gen_distant")) {
                out->sounds.heavybulletGenDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hel_ric")) {
                out->sounds.helRic = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "plastic")) {
                out->sounds.plastic = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "plastic_distant")) {
                out->sounds.plasticDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "soil")) {
                out->sounds.soil = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "soil_distant")) {
                out->sounds.soilDistant = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "water")) {
                out->sounds.water = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "human_volume")) {
                out->sounds.humanVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.humanVolume < 0.0f) out->sounds.humanVolume = 0.0f;
                if (out->sounds.humanVolume > 2.0f) out->sounds.humanVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "armor_volume")) {
                out->sounds.armorVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.armorVolume < 0.0f) out->sounds.armorVolume = 0.0f;
                if (out->sounds.armorVolume > 2.0f) out->sounds.armorVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hit_volume") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "self_hit_volume")) {
                out->sounds.hitVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.hitVolume < 0.0f) out->sounds.hitVolume = 0.0f;
                if (out->sounds.hitVolume > 2.0f) out->sounds.hitVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hit_fade_start")) {
                out->sounds.hitFadeStart = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.hitFadeStart < 0.0f) out->sounds.hitFadeStart = 0.0f;
                if (out->sounds.hitFadeStart > 200.0f) out->sounds.hitFadeStart = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hit_sound_delay_ms")) {
                out->sounds.hitSoundDelayMs = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->sounds.hitSoundDelayMs < 0) out->sounds.hitSoundDelayMs = 0;
                if (out->sounds.hitSoundDelayMs > 250) out->sounds.hitSoundDelayMs = 250;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "enemy_hit_range")) {
                out->sounds.enemyHitRange = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.enemyHitRange < 1.0f) out->sounds.enemyHitRange = 1.0f;
                if (out->sounds.enemyHitRange > 200.0f) out->sounds.enemyHitRange = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "enemy_hit_fade_start")) {
                out->sounds.enemyHitFadeStart = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.enemyHitFadeStart < 0.0f) out->sounds.enemyHitFadeStart = 0.0f;
                if (out->sounds.enemyHitFadeStart > 200.0f) out->sounds.enemyHitFadeStart = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "post_human_material_volume")) {
                out->sounds.postHumanMaterialVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.postHumanMaterialVolume < 0.0f) out->sounds.postHumanMaterialVolume = 0.0f;
                if (out->sounds.postHumanMaterialVolume > 2.0f) out->sounds.postHumanMaterialVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "ricochet")) {
                out->sounds.ricochet = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss") ||
                       Settings::EqualsIgnoreCase(key.c_str(), "whiz")) {
                out->sounds.nearMiss = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_whiz")) {
                out->sounds.nearMissWhiz = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack")) {
                out->sounds.nearMissCrack = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_9")) {
                out->sounds.nearMissCrack9 = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_545")) {
                out->sounds.nearMissCrack545 = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_762")) {
                out->sounds.nearMissCrack762 = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_shotgun")) {
                out->sounds.nearMissCrackShotgun = value;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_radius")) {
                out->sounds.nearMissRadius = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.nearMissRadius < 0.1f) out->sounds.nearMissRadius = 0.1f;
                if (out->sounds.nearMissRadius > 10.0f) out->sounds.nearMissRadius = 10.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_volume")) {
                out->sounds.nearMissVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.nearMissVolume < 0.0f) out->sounds.nearMissVolume = 0.0f;
                if (out->sounds.nearMissVolume > 2.0f) out->sounds.nearMissVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_delay_ms")) {
                out->sounds.nearMissDelayMs = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->sounds.nearMissDelayMs < 0) out->sounds.nearMissDelayMs = 0;
                if (out->sounds.nearMissDelayMs > 250) out->sounds.nearMissDelayMs = 250;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_gap_ms")) {
                out->sounds.nearMissCrackGapMs = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->sounds.nearMissCrackGapMs < 0) out->sounds.nearMissCrackGapMs = 0;
                if (out->sounds.nearMissCrackGapMs > 500) out->sounds.nearMissCrackGapMs = 500;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_delay_ms")) {
                out->sounds.nearMissCrackDelayMs = static_cast<int>(strtol(value.c_str(), nullptr, 10));
                if (out->sounds.nearMissCrackDelayMs < 0) out->sounds.nearMissCrackDelayMs = 0;
                if (out->sounds.nearMissCrackDelayMs > 250) out->sounds.nearMissCrackDelayMs = 250;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_volume")) {
                out->sounds.nearMissCrackVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.nearMissCrackVolume < 0.0f) out->sounds.nearMissCrackVolume = 0.0f;
                if (out->sounds.nearMissCrackVolume > 3.0f) out->sounds.nearMissCrackVolume = 3.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_crack_min_audible_radius")) {
                out->sounds.nearMissCrackMinAudibleRadius = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.nearMissCrackMinAudibleRadius < 0.0f) out->sounds.nearMissCrackMinAudibleRadius = 0.0f;
                if (out->sounds.nearMissCrackMinAudibleRadius > 200.0f) out->sounds.nearMissCrackMinAudibleRadius = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "distant_sound_distance")) {
                out->sounds.distantSoundDistance = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.distantSoundDistance < 0.0f) out->sounds.distantSoundDistance = 0.0f;
                if (out->sounds.distantSoundDistance > 200.0f) out->sounds.distantSoundDistance = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_range")) {
                out->sounds.friendlyRange = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.friendlyRange < 15.0f) out->sounds.friendlyRange = 15.0f;
                if (out->sounds.friendlyRange > 120.0f) out->sounds.friendlyRange = 120.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "friendly_fade_start")) {
                out->sounds.friendlyFadeStart = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.friendlyFadeStart < 0.0f) out->sounds.friendlyFadeStart = 0.0f;
                if (out->sounds.friendlyFadeStart > 200.0f) out->sounds.friendlyFadeStart = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_friendly_only")) {
                out->sounds.nearMissFriendlyOnly = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_random")) {
                out->sounds.nearMissRandom = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "material_volume")) {
                out->sounds.materialVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.materialVolume < 0.0f) out->sounds.materialVolume = 0.0f;
                if (out->sounds.materialVolume > 2.0f) out->sounds.materialVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "material_full_distance")) {
                out->sounds.materialFullDistance = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.materialFullDistance < 0.0f) out->sounds.materialFullDistance = 0.0f;
                if (out->sounds.materialFullDistance > 200.0f) out->sounds.materialFullDistance = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "material_fade_distance")) {
                out->sounds.materialFadeDistance = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.materialFadeDistance < 0.0f) out->sounds.materialFadeDistance = 0.0f;
                if (out->sounds.materialFadeDistance > 200.0f) out->sounds.materialFadeDistance = 200.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "material_min_volume")) {
                out->sounds.materialMinVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.materialMinVolume < 0.0f) out->sounds.materialMinVolume = 0.0f;
                if (out->sounds.materialMinVolume > 2.0f) out->sounds.materialMinVolume = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "camera_attenuation")) {
                out->sounds.cameraAttenuation = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "hit_camera_attenuation")) {
                out->sounds.hitCameraAttenuation = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "near_miss_camera_attenuation")) {
                out->sounds.nearMissCameraAttenuation = value != "0";
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "camera_inner_ratio")) {
                out->sounds.cameraInnerRatio = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.cameraInnerRatio < 0.0f) out->sounds.cameraInnerRatio = 0.0f;
                if (out->sounds.cameraInnerRatio > 2.0f) out->sounds.cameraInnerRatio = 2.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "camera_outer_ratio")) {
                out->sounds.cameraOuterRatio = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.cameraOuterRatio < 0.01f) out->sounds.cameraOuterRatio = 0.01f;
                if (out->sounds.cameraOuterRatio > 3.0f) out->sounds.cameraOuterRatio = 3.0f;
            } else if (Settings::EqualsIgnoreCase(key.c_str(), "camera_min_volume")) {
                out->sounds.cameraMinVolume = static_cast<float>(strtod(value.c_str(), nullptr));
                if (out->sounds.cameraMinVolume < 0.0f) out->sounds.cameraMinVolume = 0.0f;
                if (out->sounds.cameraMinVolume > 2.0f) out->sounds.cameraMinVolume = 2.0f;
            }
            break;
        }
    }

    // Older templates/configs predate the plastic/soil/glass columns: inherit the reference profiles.
    if (!seenAttenuation[MAT_PLASTIC]) out->attenuation[MAT_PLASTIC] = out->attenuation[MAT_THICKMETAL];
    if (!seenAttenuation[MAT_SOIL]) out->attenuation[MAT_SOIL] = out->attenuation[MAT_FENCE];
    // A new setting file may not have [penetration_attenuation] yet: mirror the parsed damage retention.
    for (int i = 0; i < MAT_COUNT; ++i) {
        if (!seenPenetrationAttenuation[i]) {
            out->penetrationAttenuation[i] = out->attenuation[i];
        }
    }
    if (!seenPenetrationAttenuation[MAT_PLASTIC]) {
        out->penetrationAttenuation[MAT_PLASTIC] = out->penetrationAttenuation[MAT_THICKMETAL];
    }
    if (!seenPenetrationAttenuation[MAT_SOIL]) {
        out->penetrationAttenuation[MAT_SOIL] = out->penetrationAttenuation[MAT_FENCE];
    }

    // Second pass: an ammo rule names its caliber group, which may appear later in the file.
    bool hasDefault = false;
    for (const Caliber& cal : out->calibers) {
        if (Settings::EqualsIgnoreCase(cal.name.c_str(), "default")) {
            hasDefault = true;
            break;
        }
    }
    if (!hasDefault) {
        Caliber placeholder;
        placeholder.name = "default";
        placeholder.limit = out->maxObstacles;
        out->calibers.insert(out->calibers.begin(), placeholder);
    }
    for (AmmoRule& rule : out->ammo) {
        rule.caliber = out->DefaultCaliber();
        for (size_t i = 0; i < out->calibers.size(); ++i) {
            if (Settings::EqualsIgnoreCase(out->calibers[i].name.c_str(), rule.caliberName.c_str())) {
                rule.caliber = static_cast<int>(i);
                break;
            }
        }
    }
    for (size_t i = 0; i < out->calibers.size(); ++i) {
        out->calibers[i].limit = out->calibers[i].limit < 1 ? out->maxObstacles : out->calibers[i].limit;
    }
    for (Caliber& cal : out->calibers) {
        if (!cal.hasPlastic) cal.mat[MAT_PLASTIC] = cal.mat[MAT_THICKMETAL];
        if (!cal.hasSoil) cal.mat[MAT_SOIL] = cal.mat[MAT_FENCE];
        if (!cal.hasGlass) {
            cal.mat[MAT_GLASS] = Chances{};
            cal.mat[MAT_GLASS].count = 1;
            cal.mat[MAT_GLASS].pct[0] = 100;
        }
    }
    return true;
}

inline bool Load(const std::wstring& path, Settings* out)
{
    std::string text;
    if (!ReadWholeFile(path, &text)) {
        return false;
    }
    return Parse(text, out);
}

// Copies only the armor experiment fields. The hot-reload path uses this so changing an armor value in the user
// file never disturbs the already loaded penetration/caliber tables.
inline void CopyArmorSettings(const Settings& src, Settings* dst)
{
    dst->armorEnabled = src.armorEnabled;
    dst->armorPenetrationEnabled = src.armorPenetrationEnabled;
    dst->armorBluntEnabled = src.armorBluntEnabled;
    dst->armorHelmetEnabled = src.armorHelmetEnabled;
    dst->armorUseProtectionArc = src.armorUseProtectionArc;
    dst->armorUseDk2Coverage = src.armorUseDk2Coverage;
    dst->armorDamagePenalty = src.armorDamagePenalty;
    dst->armorBluntThroughput = src.armorBluntThroughput;
    dst->armorBluntMinFactor = src.armorBluntMinFactor;
    dst->armorBluntHeavyDamageThreshold = src.armorBluntHeavyDamageThreshold;
    dst->armorUseAmmoAp = src.armorUseAmmoAp;
    dst->armorFallbackCaliberAp = src.armorFallbackCaliberAp;
    dst->armorDefaultAp = src.armorDefaultAp;
    dst->armorReferenceMax = src.armorReferenceMax;
    dst->armorReferenceAuto = src.armorReferenceAuto;
    dst->helmetReferenceMax = src.helmetReferenceMax;
    dst->helmetReferenceAuto = src.helmetReferenceAuto;
    dst->armorPreset = src.armorPreset;
    dst->armorBluntScale = src.armorBluntScale;
    dst->helmetBluntScale = src.helmetBluntScale;
    dst->armorReductionMax = src.armorReductionMax;
    dst->armorCustomP0Percent = src.armorCustomP0Percent;
    dst->armorCustomP5Percent = src.armorCustomP5Percent;
    dst->armorCustomFullAdvantage = src.armorCustomFullAdvantage;
    dst->armorLimbDamageEnabled = src.armorLimbDamageEnabled;
    dst->armorLimbDamagePercent = src.armorLimbDamagePercent;
    dst->armorUnarmoredCoveragePercent = src.armorUnarmoredCoveragePercent;
    dst->armorDebugLog = src.armorDebugLog;
    dst->armorLogVerbose = src.armorLogVerbose;
    dst->armorLogToFile = src.armorLogToFile;
    dst->armorUsesSurfaceRetention = src.armorUsesSurfaceRetention;
    dst->bluntUsesSurfaceRetention = src.bluntUsesSurfaceRetention;
    dst->armorApRetention = src.armorApRetention;
    dst->shieldApRetention = src.shieldApRetention;
    dst->armorTestMode = src.armorTestMode;
}

inline void CopySoundSettings(const Settings& src, Settings* dst)
{
    dst->sounds = src.sounds;
}

} // namespace cfg
