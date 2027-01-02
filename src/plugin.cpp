// FBI HRT WP - probabilistic wall penetration for Door Kickers 2 (dk2ml plugin).
//
// What it does, in one line: bullets that meet a registered surface may cross it, with a chance and a damage loss
// per material, and may also pass through the first human they hit.
//
// Materials are Wall, Wood and Thin metal, each with its own chances and its own penetration loss. A surface is an
// entity template name, so any entity type can be bound - walls, doors, gates, crates, vehicles - not only walls and
// doors. Settings live in penetration.ini under the loader's settings folder and are edited with WallPen_Editor.exe.
//
// Rules of docs\for-agents\rules.md that shape this file: every game name is resolved from the PDB (R2, R4, R7),
// hooks are safe hooks (R1), game calls happen on the main thread only (R5), files are written under GetConfigDir
// (R16), and a failure in Init returns non-zero (R13).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <string>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>

#include "penetration.h"
#include "defaults_generated.h"

// The loader reads this without running plugin code: name, version, author and the game build it was made for.
DK2ML_PLUGIN_MANIFEST(DK2ML_API_VERSION, "FBI HRT Ballistics", "1.0.0", "20190611", "", 116);

namespace {

const DK2ML_API* g_api = nullptr;
cfg::Settings g_settings;
std::wstring g_modDir;
std::wstring g_configDir;
std::wstring g_configFile;bool g_uiEnabled = true;
bool g_armorConfigTimeValid = false;
FILETIME g_armorConfigTime{};
bool g_uiDebug = false;
bool g_uiRicochet = true;
bool g_uiRicochetTracer = true;
bool g_uiWallBreachArea = true;
int g_uiWallBreachMode = 0; // 0 = Realistic, 1 = Destruction
bool g_uiFriendlyFire = false;
bool g_uiFriendlyCivilians = true;
bool g_uiFriendlyHvt = true;
float g_uiFriendlyDistance = 1.0f;
bool g_uiSoundEnabled = true;
int g_uiFriendlyRange = 30;
float g_uiFriendlyFadeStart = 3.0f;
float g_uiHitVolume = 1.0f;
float g_uiHitFadeStart = 8.0f;
int g_uiHitSoundDelayMs = 25;
float g_uiEnemyHitRange = 22.0f;
float g_uiEnemyHitFadeStart = 8.0f;
float g_uiArmorVolume = 1.0f;
float g_uiHumanVolume = 1.0f;
float g_uiPostHumanMaterialVolume = 0.25f;
float g_uiMaterialVolume = 0.9f;
float g_uiCameraMinVolume = 0.35f;
bool g_uiCameraAttenuation = true;
bool g_uiHitCameraAttenuation = true;
bool g_uiNearMissCameraAttenuation = true;
float g_uiNearMissRadius = 1.2f;
float g_uiNearMissVolume = 1.0f;
int g_uiNearMissDelayMs = 10;
bool g_uiAiCover = true;
int g_uiAiChance = 50;
int g_uiAiDelay = 500;
int g_uiAiRange = 30;
int g_uiAiMemory = 3000;
int g_uiAiLayers = 2;
bool g_uiAiSuppressOpen = false;
int g_uiAiDoorChance = 50;
int g_uiAiDoorRadius = 4;
int g_uiAiSupport = 30;
int g_uiAiSupportRadius = 8;
int g_uiArmorRefMode = 0;   // 0 = auto, 1 = manual
int g_uiHelmetRefMode = 0;  // 0 = auto, 1 = manual
float g_uiArmorCustomP0 = 15.0f;
float g_uiArmorCustomP5 = 85.0f;
float g_uiArmorReductionMaxPercent = 40.0f;
float g_uiArmorCustomFullAdvantage = 5.0f;
int g_uiArmorApRetentionPercent = 95;
int g_uiShieldApRetentionPercent = 90;
constexpr float kBulletDamageValues[6] = {1.0f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f};
int g_uiBulletDamageChoice = 2;

int BulletDamageChoiceFromValue(float value)
{
    int best = 0;
    float bestDistance = 1000.0f;
    for (int i = 0; i < 6; ++i) {
        const float distance = value > kBulletDamageValues[i] ? value - kBulletDamageValues[i]
                                                               : kBulletDamageValues[i] - value;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

void SyncSoundUiFromSettings()
{
    const cfg::SoundSettings& s = g_settings.sounds;
    g_uiSoundEnabled = s.enabled;
    g_uiFriendlyRange = static_cast<int>(std::round(s.friendlyRange));
    if (g_uiFriendlyRange < 15) g_uiFriendlyRange = 15;
    if (g_uiFriendlyRange > 120) g_uiFriendlyRange = 120;
    g_uiFriendlyFadeStart = s.friendlyFadeStart;
    g_uiHitVolume = s.hitVolume;
    g_uiHitFadeStart = s.hitFadeStart;
    g_uiHitSoundDelayMs = s.hitSoundDelayMs;
    g_uiEnemyHitRange = s.enemyHitRange;
    g_uiEnemyHitFadeStart = s.enemyHitFadeStart;
    g_uiArmorVolume = s.armorVolume;
    g_uiHumanVolume = s.humanVolume;
    g_uiPostHumanMaterialVolume = s.postHumanMaterialVolume;
    g_uiMaterialVolume = s.materialVolume;
    g_uiCameraMinVolume = s.cameraMinVolume;
    g_uiCameraAttenuation = s.cameraAttenuation;
    g_uiHitCameraAttenuation = s.hitCameraAttenuation;
    g_uiNearMissCameraAttenuation = s.nearMissCameraAttenuation;
    g_uiNearMissRadius = s.nearMissRadius;
    g_uiNearMissVolume = s.nearMissVolume;
    g_uiNearMissDelayMs = s.nearMissDelayMs;
}

void SyncArmorUiFromSettings()
{
    g_uiArmorCustomP0 = g_settings.armorCustomP0Percent;
    g_uiArmorCustomP5 = g_settings.armorCustomP5Percent;
    g_uiArmorReductionMaxPercent = g_settings.armorReductionMax * 100.0f;
    g_uiArmorCustomFullAdvantage = g_settings.armorCustomFullAdvantage;
    g_uiArmorApRetentionPercent = static_cast<int>(std::round(g_settings.armorApRetention * 100.0f));
    g_uiShieldApRetentionPercent = static_cast<int>(std::round(g_settings.shieldApRetention * 100.0f));
}

void SaveOptions(const DK2ML_Option*, void*)
{
    g_settings.enabled = g_uiEnabled;
    if (g_uiBulletDamageChoice < 0) g_uiBulletDamageChoice = 0;
    if (g_uiBulletDamageChoice > 5) g_uiBulletDamageChoice = 5;
    g_settings.bulletDamageMultiplier = kBulletDamageValues[g_uiBulletDamageChoice];
    g_settings.debug = g_uiDebug;
    g_settings.ricochet = g_uiRicochet;
    g_settings.ricochetTracer = g_uiRicochetTracer;
    {
        const bool wasWallBreachEnabled = g_settings.breakWalls && g_settings.wallBreachArea;
        g_settings.breakWalls = g_uiWallBreachArea;
        g_settings.wallBreachArea = g_uiWallBreachArea;
        if (wasWallBreachEnabled && !g_uiWallBreachArea) {
            pen::ResetWallBreachTracking();
        }
    }
    {
        const int previousWallBreakMode = g_settings.wallBreakMode;
        g_settings.wallBreakMode = g_uiWallBreachMode == 1 ? 1 : 0;
        g_uiWallBreachMode = g_settings.wallBreakMode;
        if (previousWallBreakMode != g_settings.wallBreakMode) {
            pen::ResetWallBreachTracking();
        }
    }
    g_settings.friendlyFire = g_uiFriendlyFire;
    g_settings.friendlyFireCivilians = g_uiFriendlyCivilians;
    g_settings.friendlyFireHvt = g_uiFriendlyHvt;
    g_uiFriendlyDistance = std::round(g_uiFriendlyDistance * 100.0f) / 100.0f;
    if (g_uiFriendlyDistance < 0.0f) {
        g_uiFriendlyDistance = 0.0f;
    }
    g_settings.friendlyMinDistance = g_uiFriendlyDistance;
    if (g_uiFriendlyRange < 15) g_uiFriendlyRange = 15;
    if (g_uiFriendlyRange > 120) g_uiFriendlyRange = 120;
    g_settings.sounds.enabled = g_uiSoundEnabled;
    g_settings.sounds.friendlyRange = static_cast<float>(g_uiFriendlyRange);
    {
        const float friendlyRange = g_settings.sounds.friendlyRange;
        g_uiFriendlyFadeStart = std::fmax(0.0f, std::fmin(friendlyRange, g_uiFriendlyFadeStart));
        g_uiHitFadeStart = std::fmax(0.0f, std::fmin(friendlyRange, g_uiHitFadeStart));
        g_uiHitVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiHitVolume));
        if (g_uiHitSoundDelayMs < 0) g_uiHitSoundDelayMs = 0;
        if (g_uiHitSoundDelayMs > 250) g_uiHitSoundDelayMs = 250;
        g_uiEnemyHitRange = std::fmax(1.0f, std::fmin(200.0f, g_uiEnemyHitRange));
        g_uiEnemyHitFadeStart = std::fmax(0.0f, std::fmin(g_uiEnemyHitRange, g_uiEnemyHitFadeStart));
        g_uiArmorVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiArmorVolume));
        g_uiHumanVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiHumanVolume));
        g_uiPostHumanMaterialVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiPostHumanMaterialVolume));
        g_uiMaterialVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiMaterialVolume));
        g_uiCameraMinVolume = std::fmax(0.0f, std::fmin(1.0f, g_uiCameraMinVolume));
        g_uiNearMissRadius = std::fmax(0.1f, std::fmin(10.0f, g_uiNearMissRadius));
        g_uiNearMissVolume = std::fmax(0.0f, std::fmin(2.0f, g_uiNearMissVolume));
        if (g_uiNearMissDelayMs < 0) g_uiNearMissDelayMs = 0;
        if (g_uiNearMissDelayMs > 250) g_uiNearMissDelayMs = 250;
        g_settings.sounds.friendlyFadeStart = g_uiFriendlyFadeStart;
        g_settings.sounds.hitVolume = g_uiHitVolume;
        g_settings.sounds.hitFadeStart = g_uiHitFadeStart;
        g_settings.sounds.hitSoundDelayMs = g_uiHitSoundDelayMs;
        g_settings.sounds.enemyHitRange = g_uiEnemyHitRange;
        g_settings.sounds.enemyHitFadeStart = g_uiEnemyHitFadeStart;
        g_settings.sounds.armorVolume = g_uiArmorVolume;
        g_settings.sounds.humanVolume = g_uiHumanVolume;
        g_settings.sounds.postHumanMaterialVolume = g_uiPostHumanMaterialVolume;
        g_settings.sounds.materialVolume = g_uiMaterialVolume;
        g_settings.sounds.cameraMinVolume = g_uiCameraMinVolume;
        g_settings.sounds.cameraAttenuation = g_uiCameraAttenuation;
        g_settings.sounds.hitCameraAttenuation = g_uiHitCameraAttenuation;
        g_settings.sounds.nearMissCameraAttenuation = g_uiNearMissCameraAttenuation;
        g_settings.sounds.nearMissRadius = g_uiNearMissRadius;
        g_settings.sounds.nearMissVolume = g_uiNearMissVolume;
        g_settings.sounds.nearMissDelayMs = g_uiNearMissDelayMs;
    }
    if (g_uiAiChance < 0) g_uiAiChance = 0;
    if (g_uiAiChance > 100) g_uiAiChance = 100;
    if (g_uiAiDelay < 200) g_uiAiDelay = 200;
    if (g_uiAiDelay > 3000) g_uiAiDelay = 3000;
    g_uiAiDelay = ((g_uiAiDelay + 5) / 10) * 10;
    if (g_uiAiRange < 15) g_uiAiRange = 15;
    if (g_uiAiRange > 60) g_uiAiRange = 60;
    g_settings.aiCoverReaction = g_uiAiCover;
    g_settings.aiCoverChance = g_uiAiChance;
    g_settings.aiCoverDelayMs = g_uiAiDelay;
    g_settings.aiCoverRange = g_uiAiRange;
    if (g_uiAiMemory < 500) g_uiAiMemory = 500;
    if (g_uiAiMemory > 10000) g_uiAiMemory = 10000;
    g_settings.aiTargetMemoryMs = g_uiAiMemory;
    if (g_uiAiLayers < 1) g_uiAiLayers = 1;
    if (g_uiAiLayers > 4) g_uiAiLayers = 4;
    g_settings.aiMaxLayers = g_uiAiLayers;
    g_settings.aiSuppressOpenAir = g_uiAiSuppressOpen;
    if (g_uiAiDoorChance < 0) g_uiAiDoorChance = 0;
    if (g_uiAiDoorChance > 100) g_uiAiDoorChance = 100;
    if (g_uiAiDoorRadius < 2) g_uiAiDoorRadius = 2;
    if (g_uiAiDoorRadius > 12) g_uiAiDoorRadius = 12;
    g_settings.aiDoorChance = g_uiAiDoorChance;
    g_settings.aiDoorRadius = g_uiAiDoorRadius;
    if (g_uiAiSupport < 0) g_uiAiSupport = 0;
    if (g_uiAiSupport > 100) g_uiAiSupport = 100;
    if (g_uiAiSupportRadius < 2) g_uiAiSupportRadius = 2;
    if (g_uiAiSupportRadius > 20) g_uiAiSupportRadius = 20;
    g_settings.aiSupportChance = g_uiAiSupport;
    g_settings.aiSupportRadius = g_uiAiSupportRadius;
    if (g_configFile.empty()) {
        return;
    }
    WritePrivateProfileStringW(L"general", L"enabled", g_uiEnabled ? L"1" : L"0", g_configFile.c_str());
    {
        wchar_t bulletDamage[32]{};
        swprintf_s(bulletDamage, L"%.1f", g_settings.bulletDamageMultiplier);
        WritePrivateProfileStringW(L"general", L"bullet_damage_multiplier", bulletDamage, g_configFile.c_str());
    }
    WritePrivateProfileStringW(L"general", L"debug", g_uiDebug ? L"1" : L"0", g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"ricochet", g_uiRicochet ? L"1" : L"0", g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"ricochet_tracer", g_uiRicochetTracer ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"break_walls", g_uiWallBreachArea ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"wall_breach_area", g_uiWallBreachArea ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"wall_break_mode", g_uiWallBreachMode == 1 ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"friendly_fire", g_uiFriendlyFire ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"friendly_fire_civilians", g_uiFriendlyCivilians ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"friendly_fire_hvt", g_uiFriendlyHvt ? L"1" : L"0",
                               g_configFile.c_str());
    wchar_t distance[32];
    swprintf_s(distance, L"%.2f", g_uiFriendlyDistance);
    WritePrivateProfileStringW(L"general", L"friendly_min_distance", distance, g_configFile.c_str());
    wchar_t aiValue[32];
    swprintf_s(aiValue, L"%d", g_uiAiCover ? 1 : 0);
    WritePrivateProfileStringW(L"general", L"ai_cover_reaction", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiChance);
    WritePrivateProfileStringW(L"general", L"ai_cover_chance", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiDelay);
    WritePrivateProfileStringW(L"general", L"ai_cover_delay_ms", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiRange);
    WritePrivateProfileStringW(L"general", L"ai_cover_range", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiMemory);
    WritePrivateProfileStringW(L"general", L"ai_target_memory_ms", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiLayers);
    WritePrivateProfileStringW(L"general", L"ai_max_layers", aiValue, g_configFile.c_str());
    WritePrivateProfileStringW(L"general", L"ai_suppress_open_air", g_uiAiSuppressOpen ? L"1" : L"0",
                               g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiDoorChance);
    WritePrivateProfileStringW(L"general", L"ai_door_chance", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiDoorRadius);
    WritePrivateProfileStringW(L"general", L"ai_door_radius", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiSupport);
    WritePrivateProfileStringW(L"general", L"ai_support_chance", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiAiSupportRadius);
    WritePrivateProfileStringW(L"general", L"ai_support_radius", aiValue, g_configFile.c_str());
    WritePrivateProfileStringW(L"sounds", L"enabled", g_uiSoundEnabled ? L"1" : L"0", g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_uiFriendlyRange);
    WritePrivateProfileStringW(L"sounds", L"friendly_range", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.friendlyFadeStart);
    WritePrivateProfileStringW(L"sounds", L"friendly_fade_start", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.hitVolume);
    WritePrivateProfileStringW(L"sounds", L"hit_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.hitFadeStart);
    WritePrivateProfileStringW(L"sounds", L"hit_fade_start", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_settings.sounds.hitSoundDelayMs);
    WritePrivateProfileStringW(L"sounds", L"hit_sound_delay_ms", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.enemyHitRange);
    WritePrivateProfileStringW(L"sounds", L"enemy_hit_range", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.enemyHitFadeStart);
    WritePrivateProfileStringW(L"sounds", L"enemy_hit_fade_start", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.armorVolume);
    WritePrivateProfileStringW(L"sounds", L"armor_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.humanVolume);
    WritePrivateProfileStringW(L"sounds", L"human_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.postHumanMaterialVolume);
    WritePrivateProfileStringW(L"sounds", L"post_human_material_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.materialVolume);
    WritePrivateProfileStringW(L"sounds", L"material_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.cameraMinVolume);
    WritePrivateProfileStringW(L"sounds", L"camera_min_volume", aiValue, g_configFile.c_str());
    WritePrivateProfileStringW(L"sounds", L"camera_attenuation", g_settings.sounds.cameraAttenuation ? L"1" : L"0",
                               g_configFile.c_str());
    WritePrivateProfileStringW(L"sounds", L"hit_camera_attenuation",
                               g_settings.sounds.hitCameraAttenuation ? L"1" : L"0", g_configFile.c_str());
    WritePrivateProfileStringW(L"sounds", L"near_miss_camera_attenuation",
                               g_settings.sounds.nearMissCameraAttenuation ? L"1" : L"0", g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.nearMissRadius);
    WritePrivateProfileStringW(L"sounds", L"near_miss_radius", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%.3f", g_settings.sounds.nearMissVolume);
    WritePrivateProfileStringW(L"sounds", L"near_miss_volume", aiValue, g_configFile.c_str());
    swprintf_s(aiValue, L"%d", g_settings.sounds.nearMissDelayMs);
    WritePrivateProfileStringW(L"sounds", L"near_miss_delay_ms", aiValue, g_configFile.c_str());
}

void OpenSettingsFolder(const DK2ML_Option*, void*)
{
    if (g_configDir.empty()) {
        g_api->Log("there is no settings folder to open");
        return;
    }
    ShellExecuteW(nullptr, L"open", g_configDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// The editor ships in the mod folder. A plugin loaded from mods_native has no mod folder at all, so fall back to the
// game folder's copies before giving up.
std::wstring FindEditor()
{
    std::wstring candidates[5];
    int count = 0;
    if (!g_modDir.empty()) {
        candidates[count++] = g_modDir + L"FHB_WallPen_Editor.exe";
        candidates[count++] = g_modDir + L"WallPen_Editor.exe";
    }
    const wchar_t* gameDir = g_api->GetGameDir();
    if (gameDir && *gameDir) {
        candidates[count++] = std::wstring(gameDir) + L"mods\\FBI HRT Ballistics\\FHB_WallPen_Editor.exe";
        candidates[count++] = std::wstring(gameDir) + L"mods\\FBI HRT Ballistics\\WallPen_Editor.exe";
        candidates[count++] = std::wstring(gameDir) + L"mods_upload\\FBI HRT Ballistics\\FHB_WallPen_Editor.exe";
    }
    for (int i = 0; i < count; ++i) {
        if (GetFileAttributesW(candidates[i].c_str()) != INVALID_FILE_ATTRIBUTES) {
            return candidates[i];
        }
    }
    return std::wstring();
}

void OpenEditor(const DK2ML_Option*, void*)
{
    const std::wstring exe = FindEditor();
    if (exe.empty()) {
        g_api->Log("the settings editor was not found next to the mod (looked for FHB_WallPen_Editor.exe)");
        return;
    }
    std::wstring arguments = L"--settings \"" + g_configDir + L"\"";
    if (!g_configFile.empty()) {
        arguments += L" --file \"" + g_configFile + L"\"";
    }
    const INT_PTR result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", exe.c_str(), arguments.c_str(), nullptr, SW_SHOWNORMAL));
    if (result <= 32) {
        g_api->Log("could not start %ls", exe.c_str());
    }
}

void AddOption(const DK2ML_Option& option)
{
    if (g_api->AddOption(&option) != DK2ML_OK) {
        g_api->Log("could not add the option \"%s\"", option.label ? option.label : "?");
    }
}

void WriteArmorSettingsIfMissing()
{
    if (g_configFile.empty()) {
        return;
    }
    wchar_t number[64]{};
    auto writeBool = [&](const wchar_t* section, const wchar_t* key, bool value) {
        WritePrivateProfileStringW(section, key, value ? L"1" : L"0", g_configFile.c_str());
    };
    auto writeFloat = [&](const wchar_t* section, const wchar_t* key, float value) {
        swprintf_s(number, L"%.4f", value);
        WritePrivateProfileStringW(section, key, number, g_configFile.c_str());
    };
    {
        wchar_t version[16]{};
        GetPrivateProfileStringW(L"ui", L"unarmored_coverage_default_version", L"", version, 16,
                                 g_configFile.c_str());
        if (wcscmp(version, L"3") != 0) {
            // Earlier releases used 10% and 30% as built-in unarmored coverage defaults.
            if (std::fabs(g_settings.armorUnarmoredCoveragePercent - 10.0f) < 0.001f ||
                std::fabs(g_settings.armorUnarmoredCoveragePercent - 30.0f) < 0.001f) {
                g_settings.armorUnarmoredCoveragePercent = 40.0f;
            }
            WritePrivateProfileStringW(L"ui", L"unarmored_coverage_default_version", L"3",
                                       g_configFile.c_str());
        }
    }
    writeFloat(L"general", L"bullet_damage_multiplier", g_settings.bulletDamageMultiplier);
    writeBool(L"armor", L"enabled", g_settings.armorEnabled);
    writeBool(L"armor", L"penetration_enabled", g_settings.armorPenetrationEnabled);
    writeBool(L"armor", L"blunt_damage", g_settings.armorBluntEnabled);
    writeBool(L"armor", L"helmet_enabled", g_settings.armorHelmetEnabled);
    writeBool(L"armor", L"use_protection_arc", g_settings.armorUseProtectionArc);
    writeBool(L"armor", L"use_dk2_coverage", g_settings.armorUseDk2Coverage);
    writeBool(L"armor", L"armor_damage_penalty", g_settings.armorDamagePenalty);
    writeFloat(L"armor", L"blunt_throughput", g_settings.armorBluntThroughput);
    if (g_settings.armorReferenceAuto) {
        WritePrivateProfileStringW(L"armor", L"armor_reference_max", L"auto", g_configFile.c_str());
    } else {
        writeFloat(L"armor", L"armor_reference_max", g_settings.armorReferenceMax);
    }
    if (g_settings.helmetReferenceAuto) {
        WritePrivateProfileStringW(L"armor", L"helmet_reference_max", L"auto", g_configFile.c_str());
    } else {
        writeFloat(L"armor", L"helmet_reference_max", g_settings.helmetReferenceMax);
    }
    writeBool(L"armor", L"armor_uses_surface_retention", g_settings.armorUsesSurfaceRetention);
    writeBool(L"armor", L"blunt_uses_surface_retention", g_settings.bluntUsesSurfaceRetention);
    writeFloat(L"armor", L"armor_ap_retention_percent", g_settings.armorApRetention * 100.0f);
    writeFloat(L"armor", L"shield_ap_retention_percent", g_settings.shieldApRetention * 100.0f);
    {
        const wchar_t* mode = g_settings.armorTestMode == 1 ? L"force_pen" :
                              (g_settings.armorTestMode == 2 ? L"force_blunt" : L"off");
        WritePrivateProfileStringW(L"armor", L"armor_test_mode", mode, g_configFile.c_str());
    }
    writeBool(L"penetration_source", L"use_ammo_armor_penetration", g_settings.armorUseAmmoAp);
    writeBool(L"penetration_source", L"fallback_to_caliber_ap", g_settings.armorFallbackCaliberAp);
    writeFloat(L"penetration_source", L"default_armor_ap", g_settings.armorDefaultAp);
    {
        const wchar_t* preset = g_settings.armorPreset == 0 ? L"vanilla" :
                                (g_settings.armorPreset == 2 ? L"hardcore" :
                                 (g_settings.armorPreset == 3 ? L"custom" : L"realistic"));
        WritePrivateProfileStringW(L"ui", L"penetration_preset", preset, g_configFile.c_str());
    }
    writeFloat(L"ui", L"blunt_scale_ui", g_settings.armorBluntScale);
    writeFloat(L"ui", L"helmet_blunt_scale", g_settings.helmetBluntScale);
    writeFloat(L"ui", L"reduction_max_ui", g_settings.armorReductionMax);
    writeBool(L"armor", L"limb_damage_enabled", g_settings.armorLimbDamageEnabled);
    writeFloat(L"armor", L"limb_damage_percent", g_settings.armorLimbDamagePercent);
    writeFloat(L"armor", L"unarmored_coverage_percent", g_settings.armorUnarmoredCoveragePercent);
    writeFloat(L"armor", L"custom_p0_percent", g_settings.armorCustomP0Percent);
    writeFloat(L"armor", L"custom_p5_percent", g_settings.armorCustomP5Percent);
    writeFloat(L"armor", L"custom_full_damage_advantage", g_settings.armorCustomFullAdvantage);
    WritePrivateProfileStringW(L"armor", L"limb_damage_multiplier", nullptr, g_configFile.c_str());
    WritePrivateProfileStringW(L"ui", L"armor_reference_mode",
                               g_settings.armorReferenceAuto ? L"auto" : L"manual", g_configFile.c_str());
    WritePrivateProfileStringW(L"ui", L"helmet_reference_mode",
                               g_settings.helmetReferenceAuto ? L"auto" : L"manual", g_configFile.c_str());
    writeBool(L"ui", L"debug_log", g_settings.armorDebugLog);
    writeBool(L"ui", L"log_verbose", g_settings.armorLogVerbose);
    writeBool(L"ui", L"log_to_file", g_settings.armorLogToFile);
    {
        wchar_t value[16]{};
        swprintf_s(value, L"%d", g_settings.deadBodyBlockMs);
        WritePrivateProfileStringW(L"general", L"dead_body_block_ms", value, g_configFile.c_str());
    }
}

void SaveArmorOptions(const DK2ML_Option*, void*)
{
    g_settings.armorReferenceAuto = g_uiArmorRefMode == 0;
    g_settings.helmetReferenceAuto = g_uiHelmetRefMode == 0;
    g_uiArmorCustomP0 = std::fmax(0.0f, std::fmin(100.0f, g_uiArmorCustomP0));
    g_uiArmorCustomP5 = std::fmax(0.0f, std::fmin(100.0f, g_uiArmorCustomP5));
    if (g_uiArmorCustomP5 < g_uiArmorCustomP0) {
        g_uiArmorCustomP5 = g_uiArmorCustomP0;
    }
    g_uiArmorReductionMaxPercent = std::fmax(0.0f, std::fmin(100.0f, g_uiArmorReductionMaxPercent));
    g_uiArmorCustomFullAdvantage = std::fmax(1.0f, std::fmin(15.0f, g_uiArmorCustomFullAdvantage));
    g_settings.armorCustomP0Percent = g_uiArmorCustomP0;
    g_settings.armorCustomP5Percent = g_uiArmorCustomP5;
    g_settings.armorReductionMax = g_uiArmorReductionMaxPercent / 100.0f;
    g_settings.armorCustomFullAdvantage = g_uiArmorCustomFullAdvantage;
    if (g_uiArmorApRetentionPercent < 0) g_uiArmorApRetentionPercent = 0;
    if (g_uiArmorApRetentionPercent > 100) g_uiArmorApRetentionPercent = 100;
    if (g_uiShieldApRetentionPercent < 0) g_uiShieldApRetentionPercent = 0;
    if (g_uiShieldApRetentionPercent > 100) g_uiShieldApRetentionPercent = 100;
    g_settings.armorApRetention = g_uiArmorApRetentionPercent / 100.0f;
    g_settings.shieldApRetention = g_uiShieldApRetentionPercent / 100.0f;
    if (g_settings.armorBluntThroughput < 0.0f) g_settings.armorBluntThroughput = 0.0f;
    if (g_settings.armorBluntThroughput > 0.30f) g_settings.armorBluntThroughput = 0.30f;
    if (g_settings.armorBluntScale < 0.0f) g_settings.armorBluntScale = 0.0f;
    if (g_settings.armorBluntScale > 3.0f) g_settings.armorBluntScale = 3.0f;
    if (g_settings.helmetBluntScale < 0.0f) g_settings.helmetBluntScale = 0.0f;
    if (g_settings.helmetBluntScale > 3.0f) g_settings.helmetBluntScale = 3.0f;
    if (g_settings.armorPreset < 0) g_settings.armorPreset = 0;
    if (g_settings.armorPreset > 3) g_settings.armorPreset = 3;
    if (g_settings.armorLimbDamagePercent < 0.0f) g_settings.armorLimbDamagePercent = 0.0f;
    if (g_settings.armorLimbDamagePercent > 100.0f) g_settings.armorLimbDamagePercent = 100.0f;
    if (g_settings.armorUnarmoredCoveragePercent < 0.0f) g_settings.armorUnarmoredCoveragePercent = 0.0f;
    if (g_settings.armorUnarmoredCoveragePercent > 100.0f) g_settings.armorUnarmoredCoveragePercent = 100.0f;
    if (!g_settings.armorEnabled) {
        pen::ResetArmorTransientState();
    }
    WriteArmorSettingsIfMissing();
}

void ResetArmorToDefaults(const DK2ML_Option*, void*)
{
    const cfg::Settings defaults;
    cfg::CopyArmorSettings(defaults, &g_settings);
    g_uiArmorRefMode = 0;
    g_uiHelmetRefMode = 0;
    SyncArmorUiFromSettings();
    WriteArmorSettingsIfMissing();
}

void ResetArmorSection(const DK2ML_Option*, void*)
{
    const cfg::Settings defaults;
    g_settings.armorPreset = defaults.armorPreset;
    g_settings.armorBluntScale = defaults.armorBluntScale;
    g_settings.helmetBluntScale = defaults.helmetBluntScale;
    g_settings.armorReductionMax = defaults.armorReductionMax;
    g_settings.armorLimbDamageEnabled = defaults.armorLimbDamageEnabled;
    g_settings.armorLimbDamagePercent = defaults.armorLimbDamagePercent;
    g_settings.armorUnarmoredCoveragePercent = defaults.armorUnarmoredCoveragePercent;
    g_settings.armorReferenceAuto = defaults.armorReferenceAuto;
    g_settings.helmetReferenceAuto = defaults.helmetReferenceAuto;
    g_settings.armorReferenceMax = defaults.armorReferenceMax;
    g_settings.helmetReferenceMax = defaults.helmetReferenceMax;
    g_settings.armorCustomP0Percent = defaults.armorCustomP0Percent;
    g_settings.armorCustomP5Percent = defaults.armorCustomP5Percent;
    g_settings.armorCustomFullAdvantage = defaults.armorCustomFullAdvantage;
    g_settings.armorApRetention = defaults.armorApRetention;
    g_settings.shieldApRetention = defaults.shieldApRetention;
    g_settings.armorDebugLog = defaults.armorDebugLog;
    g_settings.armorLogVerbose = defaults.armorLogVerbose;
    g_settings.armorLogToFile = defaults.armorLogToFile;
    g_uiArmorRefMode = g_settings.armorReferenceAuto ? 0 : 1;
    g_uiHelmetRefMode = g_settings.helmetReferenceAuto ? 0 : 1;
    SyncArmorUiFromSettings();
    WriteArmorSettingsIfMissing();
}

void ReloadArmorSettingsIfChanged()
{
    if (g_configFile.empty()) {
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(g_configFile.c_str(), GetFileExInfoStandard, &data)) {
        return;
    }
    if (!g_armorConfigTimeValid) {
        g_armorConfigTime = data.ftLastWriteTime;
        g_armorConfigTimeValid = true;
        return;
    }
    if (CompareFileTime(&data.ftLastWriteTime, &g_armorConfigTime) == 0) {
        return;
    }
    g_armorConfigTime = data.ftLastWriteTime;
    cfg::Settings parsed;
    if (!cfg::Load(g_configFile, &parsed)) {
        if (g_api) {
            g_api->Log("armor settings reload failed: %s", parsed.error.c_str());
        }
        return;
    }
    const bool wasEnabled = g_settings.armorEnabled;
    cfg::CopyArmorSettings(parsed, &g_settings);
    cfg::CopySoundSettings(parsed, &g_settings);
    g_settings.deadBodyBlockMs = parsed.deadBodyBlockMs;
    SyncSoundUiFromSettings();
    SyncArmorUiFromSettings();
    if (!g_settings.armorEnabled) {
        pen::ResetArmorTransientState();
    }
    if (wasEnabled != g_settings.armorEnabled && g_api) {
        g_api->Log("armor master switch: %s", g_settings.armorEnabled ? "on" : "off");
    }
    g_uiArmorRefMode = g_settings.armorReferenceAuto ? 0 : 1;
    g_uiHelmetRefMode = g_settings.helmetReferenceAuto ? 0 : 1;
}

void AddOptions()
{
    // No HEADER: the loader already shows the mod's name above its options, and a plain widget list is what the
    // reference mod ships too.
    DK2ML_Option penetrationHeader{};
    penetrationHeader.structSize = sizeof(DK2ML_Option);
    penetrationHeader.type = DK2ML_OPTION_HEADER;
    penetrationHeader.label = "Penetration";
    AddOption(penetrationHeader);

    DK2ML_Option enabled{};
    enabled.structSize = sizeof(DK2ML_Option);
    enabled.type = DK2ML_OPTION_BOOL;
    enabled.label = "Wall penetration";
    enabled.tooltip = "Lets bullets cross registered surfaces (takes effect at once; the file keeps the choice)";
    enabled.value = &g_uiEnabled;
    enabled.onChange = SaveOptions;
    AddOption(enabled);

    static const char* const bulletDamageChoices[] = {"X1", "X1.5", "X1.75", "X2", "X2.5", "X3"};
    DK2ML_Option bulletDamage{};
    bulletDamage.structSize = sizeof(DK2ML_Option);
    bulletDamage.type = DK2ML_OPTION_CHOICE;
    bulletDamage.label = "Bullet damage multiplier";
    bulletDamage.tooltip = "Overall bullet damage balance multiplier (default X1.75)";
    bulletDamage.value = &g_uiBulletDamageChoice;
    bulletDamage.choices = bulletDamageChoices;
    bulletDamage.choiceCount = 6;
    bulletDamage.onChange = SaveOptions;
    AddOption(bulletDamage);

    DK2ML_Option debug{};
    debug.structSize = sizeof(DK2ML_Option);
    debug.type = DK2ML_OPTION_BOOL;
    debug.label = "Log penetration details";
    debug.tooltip = "Writes every crossed surface to dk2ml.log (for troubleshooting only)";
    debug.value = &g_uiDebug;
    debug.onChange = SaveOptions;
    AddOption(debug);

    DK2ML_Option ricochet{};
    ricochet.structSize = sizeof(DK2ML_Option);
    ricochet.type = DK2ML_OPTION_BOOL;
    ricochet.label = "Enable ricochet";
    ricochet.tooltip = "Deflected bullets bounce off surfaces and deal ricochet damage";
    ricochet.value = &g_uiRicochet;
    ricochet.onChange = SaveOptions;
    AddOption(ricochet);

    DK2ML_Option ricochetTracer{};
    ricochetTracer.structSize = sizeof(DK2ML_Option);
    ricochetTracer.type = DK2ML_OPTION_BOOL;
    ricochetTracer.label = "Show ricochet tracer";
    ricochetTracer.tooltip = "Draw the source weapon's native tracer along the reflected bullet path";
    ricochetTracer.value = &g_uiRicochetTracer;
    ricochetTracer.onChange = SaveOptions;
    AddOption(ricochetTracer);

    DK2ML_Option wallBreachArea{};
    wallBreachArea.structSize = sizeof(DK2ML_Option);
    wallBreachArea.type = DK2ML_OPTION_BOOL;
    wallBreachArea.label = "Enable wall breaching";
    wallBreachArea.tooltip = "Accumulate hits in a local wall region and breach when progress is full. Off disables FHB wall breaching completely";
    wallBreachArea.value = &g_uiWallBreachArea;
    wallBreachArea.onChange = SaveOptions;
    AddOption(wallBreachArea);

    static const char* const wallBreakModeChoices[] = {"Realistic", "Destruction"};
    DK2ML_Option wallBreakMode{};
    wallBreakMode.structSize = sizeof(DK2ML_Option);
    wallBreakMode.type = DK2ML_OPTION_CHOICE;
    wallBreakMode.label = "Wall breach shot table";
    wallBreakMode.tooltip = "Realistic (default) uses the per-caliber Wall breach hits values. Destruction needs about half (rounded up). AP and non-AP rounds of the same class use the same count.";
    wallBreakMode.value = &g_uiWallBreachMode;
    wallBreakMode.choices = wallBreakModeChoices;
    wallBreakMode.choiceCount = 2;
    wallBreakMode.onChange = SaveOptions;
    AddOption(wallBreakMode);

    DK2ML_Option friendlyHeader{};
    friendlyHeader.structSize = sizeof(DK2ML_Option);
    friendlyHeader.type = DK2ML_OPTION_HEADER;
    friendlyHeader.label = "Friendly fire";
    AddOption(friendlyHeader);

    DK2ML_Option friendly{};
    friendly.structSize = sizeof(DK2ML_Option);
    friendly.type = DK2ML_OPTION_BOOL;
    friendly.label = "Friendly fire (teammates)";
    friendly.tooltip = "Bullets also hit teammates on the shooter's side, with the damage the shot has left";
    friendly.value = &g_uiFriendlyFire;
    friendly.onChange = SaveOptions;
    AddOption(friendly);

    DK2ML_Option civilians{};
    civilians.structSize = sizeof(DK2ML_Option);
    civilians.type = DK2ML_OPTION_BOOL;
    civilians.label = "Friendly fire hits hostages/civilians";
    civilians.tooltip = "Friendly fire also damages hostages, civilians and rescued people";
    civilians.value = &g_uiFriendlyCivilians;
    civilians.onChange = SaveOptions;
    AddOption(civilians);

    DK2ML_Option hvt{};
    hvt.structSize = sizeof(DK2ML_Option);
    hvt.type = DK2ML_OPTION_BOOL;
    hvt.label = "Friendly fire hits enemy HVTs";
    hvt.tooltip = "Apply FHB friendly-fire damage to enemy HVT VIPs (standing targets; crouched/surrendered targets obey stance rules)";
    hvt.value = &g_uiFriendlyHvt;
    hvt.onChange = SaveOptions;
    AddOption(hvt);

    DK2ML_Option friendlyDistance{};
    friendlyDistance.structSize = sizeof(DK2ML_Option);
    friendlyDistance.type = DK2ML_OPTION_FLOAT;
    friendlyDistance.label = "Friendly fire safety distance (m)";
    friendlyDistance.tooltip = "Teammates within this distance of the shooter cannot be hit by friendly fire";
    friendlyDistance.value = &g_uiFriendlyDistance;
    friendlyDistance.min = 0.0f;
    friendlyDistance.max = 2.5f;
    friendlyDistance.format = "%.2f m";
    friendlyDistance.onChange = SaveOptions;
    AddOption(friendlyDistance);

    DK2ML_Option soundHeader{};
    soundHeader.structSize = sizeof(DK2ML_Option);
    soundHeader.type = DK2ML_OPTION_HEADER;
    soundHeader.label = "Sound";
    AddOption(soundHeader);

    DK2ML_Option soundEnabled{};
    soundEnabled.structSize = sizeof(DK2ML_Option);
    soundEnabled.type = DK2ML_OPTION_BOOL;
    soundEnabled.label = "Enable FHB sound effects";
    soundEnabled.tooltip = "Play FHB material hits, armor blocks, ricochets and near-miss whiz sounds";
    soundEnabled.value = &g_uiSoundEnabled;
    soundEnabled.onChange = SaveOptions;
    AddOption(soundEnabled);

    DK2ML_Option soundRange{};
    soundRange.structSize = sizeof(DK2ML_Option);
    soundRange.type = DK2ML_OPTION_INT;
    soundRange.label = "Friendly hearing range (m)";
    soundRange.tooltip = "Normal FHB sound range from a living friendly trooper (15-120 m, default 30 m); enemy hit feedback has its own range and fade start below";
    soundRange.value = &g_uiFriendlyRange;
    soundRange.min = 15.0f;
    soundRange.max = 120.0f;
    soundRange.format = "%d m";
    soundRange.onChange = SaveOptions;
    AddOption(soundRange);

    auto addSoundFloat = [](const char* label, const char* tooltip, float* value, float low, float high,
                            const char* format) {
        DK2ML_Option option{};
        option.structSize = sizeof(DK2ML_Option);
        option.type = DK2ML_OPTION_FLOAT;
        option.label = label;
        option.tooltip = tooltip;
        option.value = value;
        option.min = low;
        option.max = high;
        option.format = format;
        option.onChange = SaveOptions;
        AddOption(option);
    };
    addSoundFloat("Friendly fade start (m)",
                  "Normal FHB sounds start fading at this distance from the nearest living friendly (default 3 m)",
                  &g_uiFriendlyFadeStart, 0.0f, 50.0f, "%.1f m");
    addSoundFloat("Enemy hit range (m)",
                  "Enemy armor/flesh hit feedback fades to zero at this distance from the nearest living friendly (default 22 m)",
                  &g_uiEnemyHitRange, 1.0f, 100.0f, "%.1f m");
    addSoundFloat("Enemy hit fade start (m)",
                  "Enemy hit feedback stays at full volume until this distance, then fades to zero at Enemy hit range (default 8 m)",
                  &g_uiEnemyHitFadeStart, 0.0f, 100.0f, "%.1f m");
    addSoundFloat("Hit sound volume (x)",
                  "Impact volume multiplier for all friendly and enemy armor/flesh hit sounds (default 1.00x)",
                  &g_uiHitVolume, 0.0f, 2.0f, "%.2fx");
    DK2ML_Option hitSoundDelay{};
    hitSoundDelay.structSize = sizeof(DK2ML_Option);
    hitSoundDelay.type = DK2ML_OPTION_INT;
    hitSoundDelay.label = "Hit sound delay (ms)";
    hitSoundDelay.tooltip = "Delay armor/flesh hit feedback so the gunshot starts first (default 25 ms; 0 disables)";
    hitSoundDelay.value = &g_uiHitSoundDelayMs;
    hitSoundDelay.min = 0.0f;
    hitSoundDelay.max = 250.0f;
    hitSoundDelay.format = "%d ms";
    hitSoundDelay.onChange = SaveOptions;
    AddOption(hitSoundDelay);
    addSoundFloat("Friendly hit fade start (m)",
                  "Friendly/squad hit feedback stays at full volume until this distance, then fades to zero at Friendly hearing range (default 8 m)",
                  &g_uiHitFadeStart, 0.0f, 50.0f, "%.1f m");
    addSoundFloat("Armor hit volume (x)", "Volume multiplier for body-armor block hit sounds (default 1.00x)",
                  &g_uiArmorVolume, 0.0f, 2.0f, "%.2fx");
    addSoundFloat("Flesh hit volume (x)", "Volume multiplier for flesh hit sounds (default 1.00x)",
                  &g_uiHumanVolume, 0.0f, 2.0f, "%.2fx");
    addSoundFloat("Post-human material volume (x)",
                  "Volume multiplier for wall/object impacts after the same bullet already crossed a human body (default 0.25x)",
                  &g_uiPostHumanMaterialVolume, 0.0f, 1.0f, "%.2fx");
    addSoundFloat("Material impact volume (x)", "Base volume multiplier for wall/wood/metal impacts (default 0.90x)",
                  &g_uiMaterialVolume, 0.0f, 2.0f, "%.2fx");
    addSoundFloat("Near-miss radius (m)", "How close a bullet path must pass a friendly to trigger the whiz (default 1.2 m)",
                  &g_uiNearMissRadius, 0.1f, 10.0f, "%.1f m");
    addSoundFloat("Near-miss volume (x)",
                  "Volume multiplier for near-miss whiz/crack sounds (default 1.00x)",
                  &g_uiNearMissVolume, 0.0f, 2.0f, "%.2fx");
    DK2ML_Option nearMissDelay{};
    nearMissDelay.structSize = sizeof(DK2ML_Option);
    nearMissDelay.type = DK2ML_OPTION_INT;
    nearMissDelay.label = "Near-miss delay (ms)";
    nearMissDelay.tooltip = "Small delay before playing near-miss flyby sounds (default 10 ms; 0 disables)";
    nearMissDelay.value = &g_uiNearMissDelayMs;
    nearMissDelay.min = 0.0f;
    nearMissDelay.max = 250.0f;
    nearMissDelay.format = "%d ms";
    nearMissDelay.onChange = SaveOptions;
    AddOption(nearMissDelay);

    DK2ML_Option cameraAttenuation{};
    cameraAttenuation.structSize = sizeof(DK2ML_Option);
    cameraAttenuation.type = DK2ML_OPTION_BOOL;
    cameraAttenuation.label = "Camera volume attenuation";
    cameraAttenuation.tooltip = "Master switch: lower FHB sounds toward the edges of the camera view; hit and near-miss sounds have their own opt-outs";
    cameraAttenuation.value = &g_uiCameraAttenuation;
    cameraAttenuation.onChange = SaveOptions;
    AddOption(cameraAttenuation);
    DK2ML_Option hitCameraAttenuation{};
    hitCameraAttenuation.structSize = sizeof(DK2ML_Option);
    hitCameraAttenuation.type = DK2ML_OPTION_BOOL;
    hitCameraAttenuation.label = "Hit sounds follow camera attenuation";
    hitCameraAttenuation.tooltip = "Apply camera-view attenuation to armor/flesh hit feedback; off keeps its hit-range fade at full volume";
    hitCameraAttenuation.value = &g_uiHitCameraAttenuation;
    hitCameraAttenuation.onChange = SaveOptions;
    AddOption(hitCameraAttenuation);
    DK2ML_Option nearMissCameraAttenuation{};
    nearMissCameraAttenuation.structSize = sizeof(DK2ML_Option);
    nearMissCameraAttenuation.type = DK2ML_OPTION_BOOL;
    nearMissCameraAttenuation.label = "Near-miss sounds follow camera attenuation";
    nearMissCameraAttenuation.tooltip = "Apply camera-view attenuation to near-miss whiz/crack feedback; off keeps its friendly-range fade at full volume";
    nearMissCameraAttenuation.value = &g_uiNearMissCameraAttenuation;
    nearMissCameraAttenuation.onChange = SaveOptions;
    AddOption(nearMissCameraAttenuation);
    addSoundFloat("Camera volume floor (x)",
                  "Lowest camera-attenuation multiplier for sounds that follow camera attenuation (default 0.35x)",
                  &g_uiCameraMinVolume, 0.0f, 1.0f, "%.2fx");

    DK2ML_Option aiHeader{};
    aiHeader.structSize = sizeof(DK2ML_Option);
    aiHeader.type = DK2ML_OPTION_HEADER;
    aiHeader.label = "AI reactions";
    AddOption(aiHeader);

    DK2ML_Option cover{}; 
    cover.structSize = sizeof(DK2ML_Option);
    cover.type = DK2ML_OPTION_BOOL;
    cover.label = "Enable new AI reactions";
    cover.tooltip = "Master switch for cover return fire, suppression, crouch and door ambush";
    cover.value = &g_uiAiCover;
    cover.onChange = SaveOptions;
    AddOption(cover);

    DK2ML_Option coverChance{};
    coverChance.structSize = sizeof(DK2ML_Option);
    coverChance.type = DK2ML_OPTION_INT;
    coverChance.label = "Cover reaction chance (%)";
    coverChance.value = &g_uiAiChance;
    coverChance.min = 0.0f;
    coverChance.max = 100.0f;
    coverChance.format = "%d%%";
    coverChance.onChange = SaveOptions;
    AddOption(coverChance);

    DK2ML_Option coverDelay{};
    coverDelay.structSize = sizeof(DK2ML_Option);
    coverDelay.type = DK2ML_OPTION_INT;
    coverDelay.label = "Cover reaction delay (ms)";
    coverDelay.value = &g_uiAiDelay;
    coverDelay.min = 200.0f;
    coverDelay.max = 3000.0f;
    coverDelay.format = "%d ms";
    coverDelay.onChange = SaveOptions;
    AddOption(coverDelay);

    DK2ML_Option coverRange{};
    coverRange.structSize = sizeof(DK2ML_Option);
    coverRange.type = DK2ML_OPTION_INT;
    coverRange.label = "Cover reaction range (m)";
    coverRange.value = &g_uiAiRange;
    coverRange.min = 15.0f;
    coverRange.max = 60.0f;
    coverRange.format = "%d m";
    coverRange.onChange = SaveOptions;
    AddOption(coverRange);

    DK2ML_Option memory{};
    memory.structSize = sizeof(DK2ML_Option);
    memory.type = DK2ML_OPTION_INT;
    memory.label = "Last position memory (ms)";
    memory.tooltip = "Stop blind fire after this long without a new sound";
    memory.value = &g_uiAiMemory;
    memory.min = 500.0f;
    memory.max = 10000.0f;
    memory.format = "%d ms";
    memory.onChange = SaveOptions;
    AddOption(memory);

    DK2ML_Option layers{};
    layers.structSize = sizeof(DK2ML_Option);
    layers.type = DK2ML_OPTION_INT;
    layers.label = "Max cover layers";
    layers.tooltip = "Do not react if the shot crossed more than this many surfaces";
    layers.value = &g_uiAiLayers;
    layers.min = 1.0f;
    layers.max = 4.0f;
    layers.format = "%d";
    layers.onChange = SaveOptions;
    AddOption(layers);

    DK2ML_Option suppressOpen{};
    suppressOpen.structSize = sizeof(DK2ML_Option);
    suppressOpen.type = DK2ML_OPTION_BOOL;
    suppressOpen.label = "Suppress without cover";
    suppressOpen.tooltip = "Near misses with no penetrated surface (for example through smoke) can trigger return fire";
    suppressOpen.value = &g_uiAiSuppressOpen;
    suppressOpen.onChange = SaveOptions;
    AddOption(suppressOpen);

    DK2ML_Option doorChance{};
    doorChance.structSize = sizeof(DK2ML_Option);
    doorChance.type = DK2ML_OPTION_INT;
    doorChance.label = "Door ambush chance (%)";
    doorChance.tooltip = "Chance a guard near a closed door fires through it at a heard trooper";
    doorChance.value = &g_uiAiDoorChance;
    doorChance.min = 0.0f;
    doorChance.max = 100.0f;
    doorChance.format = "%d%%";
    doorChance.onChange = SaveOptions;
    AddOption(doorChance);

    DK2ML_Option doorRadius{};
    doorRadius.structSize = sizeof(DK2ML_Option);
    doorRadius.type = DK2ML_OPTION_INT;
    doorRadius.label = "Door ambush radius (m)";
    doorRadius.value = &g_uiAiDoorRadius;
    doorRadius.min = 2.0f;
    doorRadius.max = 12.0f;
    doorRadius.format = "%d m";
    doorRadius.onChange = SaveOptions;
    AddOption(doorRadius);

    DK2ML_Option armorHeader{};
    armorHeader.structSize = sizeof(DK2ML_Option);
    armorHeader.type = DK2ML_OPTION_HEADER;
    armorHeader.label = "Armor penetration";
    AddOption(armorHeader);

    DK2ML_Option armorEnabled{};
    armorEnabled.structSize = sizeof(DK2ML_Option);
    armorEnabled.type = DK2ML_OPTION_BOOL;
    armorEnabled.label = "Enable armor penetration";
    armorEnabled.tooltip = "Master switch for armor penetration, shield protection, blunt damage and limb damage fallback";
    armorEnabled.value = &g_settings.armorEnabled;
    armorEnabled.onChange = SaveArmorOptions;
    AddOption(armorEnabled);

    DK2ML_Option armorPenetrationEnabled{};
    armorPenetrationEnabled.structSize = sizeof(DK2ML_Option);
    armorPenetrationEnabled.type = DK2ML_OPTION_BOOL;
    armorPenetrationEnabled.label = "Enable penetration roll";
    armorPenetrationEnabled.tooltip = "When off, blocked armor never converts to penetration";
    armorPenetrationEnabled.value = &g_settings.armorPenetrationEnabled;
    armorPenetrationEnabled.onChange = SaveArmorOptions;
    AddOption(armorPenetrationEnabled);

    DK2ML_Option armorBluntEnabled{};
    armorBluntEnabled.structSize = sizeof(DK2ML_Option);
    armorBluntEnabled.type = DK2ML_OPTION_BOOL;
    armorBluntEnabled.label = "Enable blunt damage";
    armorBluntEnabled.tooltip = "Blocked hits still deal blunt-through-armor damage";
    armorBluntEnabled.value = &g_settings.armorBluntEnabled;
    armorBluntEnabled.onChange = SaveArmorOptions;
    AddOption(armorBluntEnabled);

    DK2ML_Option armorHelmetEnabled{};
    armorHelmetEnabled.structSize = sizeof(DK2ML_Option);
    armorHelmetEnabled.type = DK2ML_OPTION_BOOL;
    armorHelmetEnabled.label = "Enable helmet protection";
    armorHelmetEnabled.tooltip = "Use the helmet's 360-degree ProtectionArc";
    armorHelmetEnabled.value = &g_settings.armorHelmetEnabled;
    armorHelmetEnabled.onChange = SaveArmorOptions;
    AddOption(armorHelmetEnabled);

    DK2ML_Option armorPenalty{};
    armorPenalty.structSize = sizeof(DK2ML_Option);
    armorPenalty.type = DK2ML_OPTION_BOOL;
    armorPenalty.label = "Apply armor damage penalty";
    armorPenalty.tooltip = "Reduce damage when penetration is lower than the armour level";
    armorPenalty.value = &g_settings.armorDamagePenalty;
    armorPenalty.onChange = SaveArmorOptions;
    AddOption(armorPenalty);

    static const char* const armorPresetChoices[] = {"vanilla", "realistic", "hardcore", "custom"};
    DK2ML_Option armorPreset{};
    armorPreset.structSize = sizeof(DK2ML_Option);
    armorPreset.type = DK2ML_OPTION_CHOICE;
    armorPreset.label = "Armor penetration preset";
    armorPreset.value = &g_settings.armorPreset;
    armorPreset.choices = armorPresetChoices;
    armorPreset.choiceCount = 4;
    armorPreset.onChange = SaveArmorOptions;
    AddOption(armorPreset);

    DK2ML_Option retentionHeader{};
    retentionHeader.structSize = sizeof(DK2ML_Option);
    retentionHeader.type = DK2ML_OPTION_HEADER;
    retentionHeader.label = "AP retention (all presets)";
    AddOption(retentionHeader);

    DK2ML_Option armorRetention{};
    armorRetention.structSize = sizeof(DK2ML_Option);
    armorRetention.type = DK2ML_OPTION_INT;
    armorRetention.label = "Body armor / helmet AP retention (%)";
    armorRetention.tooltip =
        "Whole percentage of armor penetration kept after penetrating body armor or a helmet (100 = no AP loss, default 95%)";
    armorRetention.value = &g_uiArmorApRetentionPercent;
    armorRetention.min = 0.0f;
    armorRetention.max = 100.0f;
    armorRetention.format = "%d%%";
    armorRetention.onChange = SaveArmorOptions;
    AddOption(armorRetention);

    DK2ML_Option shieldRetention{};
    shieldRetention.structSize = sizeof(DK2ML_Option);
    shieldRetention.type = DK2ML_OPTION_INT;
    shieldRetention.label = "Shield AP retention (%)";
    shieldRetention.tooltip =
        "Whole percentage of armor penetration kept after penetrating a shield (100 = no AP loss, default 90%)";
    shieldRetention.value = &g_uiShieldApRetentionPercent;
    shieldRetention.min = 0.0f;
    shieldRetention.max = 100.0f;
    shieldRetention.format = "%d%%";
    shieldRetention.onChange = SaveArmorOptions;
    AddOption(shieldRetention);

    DK2ML_Option customArmorHeader{};
    customArmorHeader.structSize = sizeof(DK2ML_Option);
    customArmorHeader.type = DK2ML_OPTION_HEADER;
    customArmorHeader.label = "Custom armor tuning (active with preset = custom)";
    AddOption(customArmorHeader);

    DK2ML_Option customP0{};
    customP0.structSize = sizeof(DK2ML_Option);
    customP0.type = DK2ML_OPTION_FLOAT;
    customP0.label = "Custom same-tier penetration (%)";
    customP0.tooltip = "Custom penetration chance when AP equals the armor threshold; below-armor falloff remains fixed";
    customP0.value = &g_uiArmorCustomP0;
    customP0.min = 0.0f;
    customP0.max = 100.0f;
    customP0.format = "%.0f%%";
    customP0.onChange = SaveArmorOptions;
    AddOption(customP0);

    DK2ML_Option customP5{};
    customP5.structSize = sizeof(DK2ML_Option);
    customP5.type = DK2ML_OPTION_FLOAT;
    customP5.label = "Custom +5 penetration (%)";
    customP5.tooltip = "+5 AP penetration chance; values below same-tier are clamped up, +10 stays 100%";
    customP5.value = &g_uiArmorCustomP5;
    customP5.min = 0.0f;
    customP5.max = 100.0f;
    customP5.format = "%.0f%%";
    customP5.onChange = SaveArmorOptions;
    AddOption(customP5);

    DK2ML_Option customReduction{};
    customReduction.structSize = sizeof(DK2ML_Option);
    customReduction.type = DK2ML_OPTION_FLOAT;
    customReduction.label = "Custom armor damage reduction (%)";
    customReduction.tooltip = "Damage reduction at parity for Custom; falls linearly to 0% at the full-damage AP advantage";
    customReduction.value = &g_uiArmorReductionMaxPercent;
    customReduction.min = 0.0f;
    customReduction.max = 100.0f;
    customReduction.format = "%.0f%%";
    customReduction.onChange = SaveArmorOptions;
    AddOption(customReduction);

    DK2ML_Option customFullAdvantage{};
    customFullAdvantage.structSize = sizeof(DK2ML_Option);
    customFullAdvantage.type = DK2ML_OPTION_FLOAT;
    customFullAdvantage.label = "Custom full-damage AP advantage";
    customFullAdvantage.tooltip = "AP above armor at which Custom armor damage reduction reaches 0% (1-15, default 5)";
    customFullAdvantage.value = &g_uiArmorCustomFullAdvantage;
    customFullAdvantage.min = 1.0f;
    customFullAdvantage.max = 15.0f;
    customFullAdvantage.format = "%.1f";
    customFullAdvantage.onChange = SaveArmorOptions;
    AddOption(customFullAdvantage);

    DK2ML_Option armorUseAmmo{};
    armorUseAmmo.structSize = sizeof(DK2ML_Option);
    armorUseAmmo.type = DK2ML_OPTION_BOOL;
    armorUseAmmo.label = "Use ammo armor penetration";
    armorUseAmmo.tooltip = "Read ArmorPenetration from the ammunition; fall back to caliber armor_ap when absent";
    armorUseAmmo.value = &g_settings.armorUseAmmoAp;
    armorUseAmmo.onChange = SaveArmorOptions;
    AddOption(armorUseAmmo);

    DK2ML_Option armorBluntThroughput{};
    armorBluntThroughput.structSize = sizeof(DK2ML_Option);
    armorBluntThroughput.type = DK2ML_OPTION_FLOAT;
    armorBluntThroughput.label = "Blunt throughput";
    armorBluntThroughput.tooltip = "Damage fraction passed through armour on a blocked hit (0-0.30)";
    armorBluntThroughput.value = &g_settings.armorBluntThroughput;
    armorBluntThroughput.min = 0.0f;
    armorBluntThroughput.max = 0.30f;
    armorBluntThroughput.format = "%.3f";
    armorBluntThroughput.onChange = SaveArmorOptions;
    AddOption(armorBluntThroughput);

    DK2ML_Option armorBluntScale{};
    armorBluntScale.structSize = sizeof(DK2ML_Option);
    armorBluntScale.type = DK2ML_OPTION_FLOAT;
    armorBluntScale.label = "Blunt damage scale";
    armorBluntScale.tooltip = "User multiplier for torso blunt damage";
    armorBluntScale.value = &g_settings.armorBluntScale;
    armorBluntScale.min = 0.0f;
    armorBluntScale.max = 3.0f;
    armorBluntScale.format = "%.2f";
    armorBluntScale.onChange = SaveArmorOptions;
    AddOption(armorBluntScale);

    DK2ML_Option armorLimbEnabled{};
    armorLimbEnabled.structSize = sizeof(DK2ML_Option);
    armorLimbEnabled.type = DK2ML_OPTION_BOOL;
    armorLimbEnabled.label = "Enable limb damage";
    armorLimbEnabled.tooltip = "Non-critical hits that do not reach armour are treated as limb hits";
    armorLimbEnabled.value = &g_settings.armorLimbDamageEnabled;
    armorLimbEnabled.onChange = SaveArmorOptions;
    AddOption(armorLimbEnabled);

    DK2ML_Option armorLimbPercent{};
    armorLimbPercent.structSize = sizeof(DK2ML_Option);
    armorLimbPercent.type = DK2ML_OPTION_FLOAT;
    armorLimbPercent.label = "Limb damage percent";
    armorLimbPercent.tooltip = "Damage percentage for non-critical hits that do not reach armour (default 60%)";
    armorLimbPercent.value = &g_settings.armorLimbDamagePercent;
    armorLimbPercent.min = 0.0f;
    armorLimbPercent.max = 100.0f;
    armorLimbPercent.format = "%.0f%%";
    armorLimbPercent.onChange = SaveArmorOptions;
    AddOption(armorLimbPercent);

    DK2ML_Option armorUnarmoredCoverage{};
    armorUnarmoredCoverage.structSize = sizeof(DK2ML_Option);
    armorUnarmoredCoverage.type = DK2ML_OPTION_FLOAT;
    armorUnarmoredCoverage.label = "Unarmored coverage percent";
    armorUnarmoredCoverage.tooltip = "Unarmored targets: chance that a non-critical hit uses the limb fallback (default 40%)";
    armorUnarmoredCoverage.value = &g_settings.armorUnarmoredCoveragePercent;
    armorUnarmoredCoverage.min = 0.0f;
    armorUnarmoredCoverage.max = 100.0f;
    armorUnarmoredCoverage.format = "%.0f%%";
    armorUnarmoredCoverage.onChange = SaveArmorOptions;
    AddOption(armorUnarmoredCoverage);

    static const char* const armorModeChoices[] = {"auto", "manual"};
    DK2ML_Option armorRefMode{};
    armorRefMode.structSize = sizeof(DK2ML_Option);
    armorRefMode.type = DK2ML_OPTION_CHOICE;
    armorRefMode.label = "Armor reference max mode";
    armorRefMode.value = &g_uiArmorRefMode;
    armorRefMode.choices = armorModeChoices;
    armorRefMode.choiceCount = 2;
    armorRefMode.onChange = SaveArmorOptions;
    AddOption(armorRefMode);

    DK2ML_Option helmetRefMode{};
    helmetRefMode.structSize = sizeof(DK2ML_Option);
    helmetRefMode.type = DK2ML_OPTION_CHOICE;
    helmetRefMode.label = "Helmet reference max mode";
    helmetRefMode.value = &g_uiHelmetRefMode;
    helmetRefMode.choices = armorModeChoices;
    helmetRefMode.choiceCount = 2;
    helmetRefMode.onChange = SaveArmorOptions;
    AddOption(helmetRefMode);

    DK2ML_Option armorDebugLog{};
    armorDebugLog.structSize = sizeof(DK2ML_Option);
    armorDebugLog.type = DK2ML_OPTION_BOOL;
    armorDebugLog.label = "Log armor decisions";
    armorDebugLog.tooltip = "Write thr, pen, p, roll, base and final damage to dk2ml.log";
    armorDebugLog.value = &g_settings.armorDebugLog;
    armorDebugLog.onChange = SaveArmorOptions;
    AddOption(armorDebugLog);

    DK2ML_Option editor{};
    editor.structSize = sizeof(DK2ML_Option);
    editor.type = DK2ML_OPTION_BUTTON;
    editor.label = "Open the settings editor";
    editor.tooltip = "Chances per caliber and material, surfaces, attenuation, breakage";
    editor.onChange = OpenEditor;
    AddOption(editor);

    DK2ML_Option resetArmor{};
    resetArmor.structSize = sizeof(DK2ML_Option);
    resetArmor.type = DK2ML_OPTION_BUTTON;
    resetArmor.label = "Reset armor settings to default";
    resetArmor.onChange = ResetArmorToDefaults;
    AddOption(resetArmor);

    DK2ML_Option resetArmorSection{};
    resetArmorSection.structSize = sizeof(DK2ML_Option);
    resetArmorSection.type = DK2ML_OPTION_BUTTON;
    resetArmorSection.label = "Reset armor UI/log section";
    resetArmorSection.onChange = ResetArmorSection;
    AddOption(resetArmorSection);

    DK2ML_Option folder{};
    folder.structSize = sizeof(DK2ML_Option);
    folder.type = DK2ML_OPTION_BUTTON;
    folder.label = "Open settings folder";
    folder.onChange = OpenSettingsFolder;
    AddOption(folder);
}

void ResolvePaths(const DK2ML_PluginInfo* info)
{
    g_modDir = (info && info->modDir) ? info->modDir : L"";
    pen::g_soundModRoot = g_modDir;
    const wchar_t* dir = g_api->GetConfigDir();
    if (dir && *dir) {
        g_configDir = dir;
    }
    if (!g_configDir.empty()) {
        g_configFile = g_configDir + L"penetration.ini";
    }
}

std::string ReadTextFile(const std::wstring& path)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    return file ? std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()) : std::string();
}

uint64_t DefaultsHash()
{
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < kDefaultIniSize; ++i) {
        hash ^= kDefaultIni[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string StoredDefaultsHash(const std::string& text)
{
    const std::string key = "defaults_hash=";
    size_t at = text.find(key);
    if (at == std::string::npos) {
        return std::string();
    }
    at += key.size();
    size_t end = text.find_first_of("\r\n", at);
    return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

void BackupAndResetDefaults()
{
    if (g_configFile.empty()) {
        return;
    }
    const std::filesystem::path file(g_configFile);
    const std::filesystem::path backupDir = file.parent_path() / L"backups";
    std::error_code ec;
    std::filesystem::create_directories(backupDir, ec);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[96]{};
    swprintf_s(name, L"penetration-%04d%02d%02d-%02d%02d%02d.ini", now.wYear, now.wMonth, now.wDay, now.wHour,
               now.wMinute, now.wSecond);
    const std::filesystem::path backup = backupDir / name;
    CopyFileW(file.c_str(), backup.c_str(), FALSE);
    FILE* out = _wfopen(g_configFile.c_str(), L"wb");
    if (out) {
        fwrite(kDefaultIni, 1, static_cast<size_t>(kDefaultIniSize), out);
        fclose(out);
    }
    g_api->Log("defaults changed: backed up user config to %ls and restored defaults", backup.c_str());
}

bool LoadSettings()
{
    g_settings = cfg::Settings{};
    bool exists =
        !g_configFile.empty() && GetFileAttributesW(g_configFile.c_str()) != INVALID_FILE_ATTRIBUTES;
    const uint64_t currentHash = DefaultsHash();
    if (exists) {
        const std::string text = ReadTextFile(g_configFile);
        const std::string stored = StoredDefaultsHash(text);
        if (!stored.empty() && stored != std::to_string(currentHash)) {
            BackupAndResetDefaults();
        }
    }
    if (exists) {
        if (!cfg::Load(g_configFile, &g_settings)) {
            g_api->Log("cannot read %ls", g_configFile.c_str());
            return false;
        }
    } else {
        // First start, or the settings file was deleted: write the defaults the DLL carries and use them, so the mod
        // never starts with no rules at all.
        bool written = false;
        if (!g_configFile.empty()) {
            FILE* file = _wfopen(g_configFile.c_str(), L"wb");
            if (file) {
                const size_t size = static_cast<size_t>(kDefaultIniSize);
                written = fwrite(kDefaultIni, 1, size, file) == size;
                fclose(file);
            }
        }
        const std::string defaults(reinterpret_cast<const char*>(kDefaultIni),
                                   static_cast<size_t>(kDefaultIniSize));
        if (!cfg::Parse(defaults, &g_settings)) {
            g_api->Log("the shipped defaults are malformed: %s", g_settings.error.c_str());
            return false;
        }
        g_api->Log(written ? "created %ls from the shipped defaults"
                           : "no settings folder: using the shipped defaults in memory",
                   g_configFile.empty() ? L"?" : g_configFile.c_str());
    }
    if (!g_settings.error.empty()) {
        g_api->Log("%ls: %s", g_configFile.empty() ? L"defaults" : g_configFile.c_str(), g_settings.error.c_str());
        return false;
    }
    if (!g_configFile.empty()) {
        const std::wstring hash = std::to_wstring(DefaultsHash());
        WritePrivateProfileStringW(L"general", L"defaults_hash", hash.c_str(), g_configFile.c_str());
    }
    return true;
}

void OnMapLoaded(const DK2ML_Event*, void*)
{
    pen::ResetAllState();
    pen::ReplayOnMapLoaded();
}

void OnGuiLoaded(const DK2ML_Event*, void*)
{
    // GUI_LOADED fires again when the game restarts itself in place (the Mods menu's restart option). Nothing of the
    // previous run of that GUI is valid any more.
    pen::ResetAllState();
    if (g_api) {
        g_api->Log("game GUI reloaded: bullet state reset");
    }
}

void OnFrame(const DK2ML_Event* event, void*)
{
    ReloadArmorSettingsIfChanged();
    if (event) {
        pen::OnGameFrame();
    }
    if (!event) {
        return;
    }
    const bool replaying = g_api && dk2ml::IsReplaying(g_api);
    if (event->newState != g::StateRunning.Get() && !replaying) {
        return;
    }
    if (replaying) {
        pen::ClearPendingBulletEffects();
        static std::atomic<long> replayLog{0};
        if (replayLog.fetch_add(1) == 0 && g_api) {
            g_api->Log("replaying: FHB frame FX path active (state=%lld)", static_cast<long long>(event->newState));
        }
    } else {
        pen::RunPendingBulletEffects();
    }
    pen::SpawnPendingFx();
    pen::FlushDelayedHitSounds();
    pen::FlushDelayedNearMissSounds();
    if (replaying) {
        pen::ReplayTick();
    }
}

cfg::Settings* PluginSettings()
{
    return &g_settings;
}

} // namespace

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo* info)
{
    if (!api || api->apiVersion < 1) {
        return 1;
    }
    g_api = api;
    pen::g_api = api;
    ::SetPenSettings(PluginSettings());
    ::SetPenWallPenCompat(PluginSettings()->compatWallPen);

    LARGE_INTEGER tick{};
    QueryPerformanceCounter(&tick);
    pen::g_seed = static_cast<uint32_t>(tick.LowPart) ^ static_cast<uint32_t>(GetCurrentProcessId());

    if (!dk2ml::ResolveAll(api)) {
        return 2; // every missing name was logged by ResolveAll
    }
    if (!g::ValidateLayouts(api)) {
        return 3;
    }
    if (g_api && !g::HumanTryShootingFirearm.Resolved()) {
        g_api->Log("AI reactions disabled: AI::Human_TryShootingFirearm is missing in this game build");
    }
    if (!g::EntityTemplate_physicalParams.Resolved() || !g::PhysicalParams_collisionFlags.Resolved()) {
        g_api->Log("open-door bullet blocking disabled: authored door collision fields are missing in this game build");
    }

    ResolvePaths(info);
    if (!LoadSettings()) {
        return 4;
    }
    WriteArmorSettingsIfMissing();

    g_uiEnabled = g_settings.enabled;
    g_uiBulletDamageChoice = BulletDamageChoiceFromValue(g_settings.bulletDamageMultiplier);
    g_uiDebug = g_settings.debug;
    g_uiRicochet = g_settings.ricochet;
    g_uiRicochetTracer = g_settings.ricochetTracer;
    g_uiWallBreachArea = g_settings.breakWalls && g_settings.wallBreachArea;
    g_uiWallBreachMode = g_settings.wallBreakMode == 1 ? 1 : 0;
    g_uiFriendlyFire = g_settings.friendlyFire;
    g_uiFriendlyCivilians = g_settings.friendlyFireCivilians;
    g_uiFriendlyHvt = g_settings.friendlyFireHvt;
    g_uiFriendlyDistance = g_settings.friendlyMinDistance;
    SyncSoundUiFromSettings();
    g_uiAiCover = g_settings.aiCoverReaction;
    g_uiAiChance = g_settings.aiCoverChance;
    g_uiAiDelay = g_settings.aiCoverDelayMs;
    g_uiAiRange = g_settings.aiCoverRange;
    g_uiAiMemory = g_settings.aiTargetMemoryMs;
    g_uiAiLayers = g_settings.aiMaxLayers;
    g_uiAiSuppressOpen = g_settings.aiSuppressOpenAir;
    g_uiAiDoorChance = g_settings.aiDoorChance;
    g_uiAiDoorRadius = g_settings.aiDoorRadius;
    g_uiAiSupport = g_settings.aiSupportChance;
    g_uiAiSupportRadius = g_settings.aiSupportRadius;
    g_uiArmorRefMode = g_settings.armorReferenceAuto ? 0 : 1;
    g_uiHelmetRefMode = g_settings.helmetReferenceAuto ? 0 : 1;
    SyncArmorUiFromSettings();

    if (g_settings.safeMode) {
        api->Log("SAFE MODE: no hooks, no options and no events are installed; nothing can change how the game runs");
        return 0;
    }

    const bool replayData = dk2ml::AddReplayData(api, "lry.fhb.soundfx", pen::ReplaySave, pen::ReplayLoad);
    api->Log("replay sound/FX recording: %s", replayData ? "on" : "unavailable (loader lacks API 3 replay data)");

    // Triview Assault ships its own native DLL and replaces the aiming/firing path. When it is in the process, keep
    // this plugin to surface penetration only: no human hit-flag changes and no client damage hook, so the two do not
    // fight over the same shot.
    bool triview = false;
    if (g_settings.compatTriview) {
        triview = GetModuleHandleA("dk2_triview.dll") != nullptr;
        if (triview) {
            g_settings.humanMode = 0;
            g_settings.shieldBlocks = false;
            g_settings.friendlyFire = false;
            g_uiFriendlyFire = false;
            api->Log("Triview Assault detected: compatibility mode (surface penetration only)");
        }
    }

    bool hooks = true;
    bool armorHookReady = false;
    if (g_settings.hookBullet) {
        hooks = dk2ml::Hook(api, g::Fire, pen::FirePre, pen::FirePost) &&
                dk2ml::Hook(api, g::Raycast, pen::RayPre, pen::RayPost);
        // The game's own bullet filter decides whether a teammate can be hit at all. Friendly fire needs this hook:
        // after the filter rejects a same-side body, it keeps it, and the game applies the damage as for any other hit.
        if (hooks && !dk2ml::Hook(api, g::BulletFilter, pen::BulletFilterPre)) {
            api->Log("could not hook the bullet filter; friendly fire is unavailable");
        }
    }
    if (hooks && g_settings.hookDamage) {
        hooks = dk2ml::Hook(api, g::TakeDamage, pen::DamagePre);
        // The client damage path is where the game walks a shot through the people it hit; a shield carrier must
        // also protect whoever stands behind it. In Triview compatibility mode only install the read-only sound
        // callback: it reads the existing damage/hit-position and never changes Triview's damage or shot flow.
        if (hooks && g::ClientTakeDamage.Resolved()) {
            const bool clientHook = triview
                ? dk2ml::Hook(api, g::ClientTakeDamage, pen::ClientHitSoundPre)
                : dk2ml::Hook(api, g::ClientTakeDamage, pen::ClientDamagePre);
            if (!clientHook) {
                api->Log(triview ? "could not hook the client damage path for Triview hit sounds"
                                  : "could not hook the client damage path; shield carriers will not cover the target behind");
            }
        }
    if (hooks && g_settings.armorEnabled) {
        if (!g::EntityTakeDamage.Resolved() ||
            !dk2ml::Hook(api, g::EntityTakeDamage, pen::EntityDamagePre)) {
            api->Log("armor penetration module: Entity_Server::TakeDamage is unavailable; native armor stays unchanged");
        } else {
            armorHookReady = true;
        }
        if (!g::ArmorTakeDamage.Resolved() ||
            !dk2ml::Hook(api, g::ArmorTakeDamage, pen::ArmorDamagePre, pen::ArmorDamagePost)) {
            armorHookReady = false;
            api->Log("armor penetration module: Armor::TakeDamage hook failed; native armor stays unchanged");
        }
    }
    }
    bool arrestHookReady = false;
    if (g::CmdQueueArrest.Resolved()) {
        arrestHookReady = dk2ml::Hook(api, g::CmdQueueArrest, pen::QueueArrestPre);
        if (!arrestHookReady) {
            api->Log("could not hook Human_Server::CmdQueueArrest; arrest will not interrupt stun");
        }
    } else {
        api->Log("arrest during stun unavailable: Human_Server::CmdQueueArrest is missing in this game build");
    }
    api->Log("arrest during stun: %s", arrestHookReady ? "on" : "off");
    if (hooks && g::EmitAudible.Resolved() &&
        !dk2ml::Hook(api, g::EmitAudible, pen::DoorSoundPre, pen::DoorSoundPost)) {
        api->Log("could not hook AI::EmitAudible; door ambushes are unavailable");
    }
    if (hooks && g::EmitAudibleForOthers.Resolved() &&
        !dk2ml::Hook(api, g::EmitAudibleForOthers, pen::DoorSoundPre, pen::DoorSoundPost)) {
        api->Log("could not hook AI::EmitAudibleForOthers; some door sounds are unavailable");
    }
    if (hooks && g::BrainThink.Resolved() &&
        !dk2ml::Hook(api, g::BrainThink, pen::BrainThinkPre)) {
        api->Log("could not hook AI::BrainNPC::Think; cover reactions are unavailable");
    }
    bool soundCameraHooks = g::RenderGame.Resolved() && g::CameraComputeFrustumPoints.Resolved();
    if (soundCameraHooks) {
        if (!dk2ml::Hook(api, g::RenderGame, pen::SoundCameraPre)) {
            soundCameraHooks = false;
            api->Log("could not hook GameRenderer::RenderGame; camera volume attenuation is unavailable");
        }
    } else {
        api->Log("sound camera attenuation unavailable: RenderGame=%d frustum=%d",
                 g::RenderGame.Resolved() ? 1 : 0, g::CameraComputeFrustumPoints.Resolved() ? 1 : 0);
    }
    if (hooks && g::ProcessCmdDoorShotgun.Resolved()) {
        if (dk2ml::Hook(api, g::ProcessCmdDoorShotgun, pen::DoorShotgunPre, pen::DoorShotgunPost)) {
            api->Log("breacher-door protection: per-shot hook on");
        } else {
            api->Log("could not hook Human_Server::ProcessCmdDoorShotgun; breacher-door protection is unavailable");
        }
    }
    if (!hooks) {
        api->Log("could not install a game callback");
        return 5;
    }
    api->Log("callbacks: bullet=%d damage=%d options=%d effects=%d", g_settings.hookBullet ? 1 : 0,
             g_settings.hookDamage ? 1 : 0, g_settings.options ? 1 : 0, g_settings.effects ? 1 : 0);
    if (g_settings.friendlyFire) {
        const bool filter = g::Human_humanType.Resolved() && g::Entity_health.Resolved();
        api->Log("friendly fire: on (bullet filter %s)", filter ? "ready" : "missing a symbol");
        if (!filter) {
            api->Log("friendly fire: the body fields are missing in this build; teammates stay unhittable");
        }
    } else {
        api->Log("friendly fire: off");
    }

    // Hit feedback is queued for a short delay and flushed from the frame event, so the frame callback is needed
    // even when visual penetration effects are disabled. In safe mode this code is never reached.
    if (!dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame)) {
        api->Log("could not subscribe to the frame event (penetration effects and delayed hit sounds need it)");
        return 6;
    }
    if (!dk2ml::On(api, DK2ML_EVENT_MAP_LOADED, OnMapLoaded) ||
        !dk2ml::On(api, DK2ML_EVENT_GUI_LOADED, OnGuiLoaded)) {
        api->Log("could not subscribe to the map and GUI events");
        return 6;
    }
    if (g_settings.effects && (!g::ParticleTemplate.Resolved() || !g::SpawnParticles.Resolved() ||
                               !g::g_pRenderer.Resolved() || !g::g_pObjectLibrary.Resolved())) {
        api->Log("penetration effects are unavailable in this game build (particle symbols missing)");
    }
    if (g_settings.effects && g::SpawnParticles.Resolved()) {
        const bool fxHook = dk2ml::Hook(api, g::SpawnParticles, pen::SpawnFxPre);
        api->Log("native hit-particle suppression: %s", fxHook ? "on" : "hook failed");
    }
    if (g_settings.effects && g::CreateParticles.Resolved() && g::SetTracersTransform.Resolved() &&
        g::GameRenderer_particlesPool.Resolved() && g::EqpFirearmTemplate_tracerName.Resolved()) {
        api->Log("ricochet tracer: native CreateParticles/SetTracersTransform + source-weapon tracerTemplate available");
    } else if (g_settings.effects) {
        api->Log("ricochet tracer unavailable: CreateParticles=%d SetTracersTransform=%d pool=%d tracerTemplateField=%d",
                 g::CreateParticles.Resolved() ? 1 : 0, g::SetTracersTransform.Resolved() ? 1 : 0,
                 g::GameRenderer_particlesPool.Resolved() ? 1 : 0,
                 g::EqpFirearmTemplate_tracerName.Resolved() ? 1 : 0);
    }
    const bool coverAttackCheck = g::EqpFirearm_ChooseAttackType.Resolved() &&
                                  g::EqpFirearmTemplate_attackTypesBlindfire.Resolved() &&
                                  g::Human_m_buffs.Resolved() && g::DoctrineEffects_skills.Resolved();
    api->Log("cover reaction: blind-fire attack-type precheck %s",
             coverAttackCheck ? "on" : "unavailable (native cover shots will be skipped safely)");

    if (g_settings.options) {
        AddOptions();
    } else {
        api->Log("settings screen disabled by penetration.ini (options=0)");
    }
    api->Log("settings: %ls", g_configFile.empty() ? L"(no settings folder)" : g_configFile.c_str());
    api->Log("ricochet settings: enabled=%d angle=%d damage=%d damage_fraction=%.2f penetration_fraction=%.2f "
             "crit_chance=%.2f jitter_deg=%.2f",
             g_settings.ricochet ? 1 : 0, g_settings.ricochetAngle, g_settings.ricochetDamage ? 1 : 0,
             g_settings.ricochetDamageFraction, g_settings.ricochetPenetrationFraction,
             g_settings.ricochetCritChance, g_settings.ricochetAngleJitterDeg);
    if (g_settings.debug) {
        // A quick proof that the ammo rules resolve the way the editor shows them.
        const char* probes[] = {"556FMJM855_M4",
                                "762FMJM80_M240B_HRT",
                                "12GAFosterTypeSlug_M870_HRT",
                                "919FMJM882_Mp5ASMG_HRT",
                                "50FMJM1022LR_M82A1",
                                "300WMFMJMk248Mod1_M24_HRT",
                                "HRT_NeedlePrick_Taser",
                                nullptr};
        for (int i = 0; probes[i]; ++i) {
            const int caliber = g_settings.CaliberForAmmo(probes[i]);
            api->Log("ammo probe %s -> %s", probes[i], g_settings.calibers[caliber].name.c_str());
        }
    }
    bulletfx::LoadSummary bulletRuleSummary;
    if (const wchar_t* gameDir = api->GetGameDir()) {
        LARGE_INTEGER scanStart{}, scanEnd{}, scanFrequency{};
        QueryPerformanceFrequency(&scanFrequency);
        QueryPerformanceCounter(&scanStart);
        pen::LoadEquipmentSoundRadii(gameDir);
        pen::LoadArmorReferenceMaxima(gameDir);
        bulletRuleSummary = bulletfx::LoadRules(gameDir);
        QueryPerformanceCounter(&scanEnd);
        const double scanMs = scanFrequency.QuadPart > 0
            ? static_cast<double>(scanEnd.QuadPart - scanStart.QuadPart) * 1000.0 /
                  static_cast<double>(scanFrequency.QuadPart)
            : 0.0;
        api->Log("equipment XML scan: %.1f ms", scanMs);
    }
    api->Log("bullet effects: %d ammo rule(s), %d phase(s), %d effect(s) from %d XML document(s); scanned %d XML file(s), %d duplicate definition(s), %d error(s)",
             bulletRuleSummary.rules, bulletRuleSummary.phases, bulletRuleSummary.effects, bulletRuleSummary.documents,
             bulletRuleSummary.filesScanned, bulletRuleSummary.duplicates, bulletRuleSummary.errors);
    api->Log("bullet effect commands: stun=%d burn=%d knockback=%d surrender=%d surrenderCmd=%d vip=%d arrest=%d suppression=%d threshold=%d damageHook=%d",
             g::CmdStun.Resolved() ? 1 : 0, g::CmdBurn.Resolved() ? 1 : 0, g::CmdKnockback.Resolved() ? 1 : 0,
             g::CmdQueueSurrender.Resolved() ? 1 : 0, g::HumanCmdSurrender.Resolved() ? 1 : 0,
             g::CmdSelfEnableVIPControl.Resolved() ? 1 : 0, g::CmdQueueArrest.Resolved() ? 1 : 0,
             g::Human_suppressionAmount.Resolved() ? 1 : 0, g::SuppressedThresholdStart.Resolved() ? 1 : 0,
             g_settings.hookDamage ? 1 : 0);
    if (!g_settings.hookDamage) {
        api->Log("bullet effects disabled: penetration.ini hook_damage=0 (the hit hook is required)");
    }
    for (size_t i = 0; i < bulletRuleSummary.messages.size() && i < 12; ++i) {
        api->Log("bullet effects: %s", bulletRuleSummary.messages[i].c_str());
    }
    if (bulletRuleSummary.messages.size() > 12) {
        api->Log("bullet effects: %d more message(s) suppressed",
                 static_cast<int>(bulletRuleSummary.messages.size() - 12));
    }
    if (g_settings.armorEnabled) {
        if (g_settings.debug || g_settings.armorDebugLog) {
            api->Log("armor reference max: auto torso=%.1f helmet=%.1f, effective torso=%.1f helmet=%.1f",
                     pen::AutoArmorReferenceMax, pen::AutoHelmetReferenceMax, pen::ArmorReferenceMax(false),
                     pen::ArmorReferenceMax(true));
        }
        api->Log("armor module active: entityHook=%d autoRef torso=%.1f helmet=%.1f debugLog=%d",
                 armorHookReady ? 1 : 0, pen::AutoArmorReferenceMax, pen::AutoHelmetReferenceMax,
                 g_settings.armorDebugLog ? 1 : 0);
        pen::RunArmorAcceptanceTests();
    }
    if (g_settings.sounds.enabled) {
        api->Log("sounds: enabled=1 hash=%d idValid=%d direct=%d queued=%d registerPath=%d wall=%s wood=%s metal=%s fence=%s "
                 "thickmetal=%s armorsteel=%s human=%s armor=%s ricochet=%s near_miss_whiz=%s near_miss_crack=%s radius=%.2f distant_sound_distance=%.1f "
                 "friendly_range=%.2f friendly_fade_start=%.2f near_miss_friendly_only=%d near_miss_random=%d material_volume=%.2f material_full=%.1f "
                 "material_fade=%.1f material_min=%.2f camera=%d camera_inner=%.2f camera_outer=%.2f camera_min=%.2f camera_hook=%d",
                 g::HashedStringCtor.Resolved() ? 1 : 0, g::SoundIDValid.Resolved() ? 1 : 0,
                 g::SoundPlay.Resolved() ? 1 : 0, g::SoundQueuePlay.Resolved() ? 1 : 0,
                 g::CreateSoundEntry.Resolved() ? 1 : 0,
                 g_settings.sounds.wall.c_str(), g_settings.sounds.wood.c_str(), g_settings.sounds.metal.c_str(),
                 g_settings.sounds.fence.c_str(), g_settings.sounds.thickmetal.c_str(),
                 g_settings.sounds.armorsteel.c_str(), g_settings.sounds.human.c_str(),
                 g_settings.sounds.armor.c_str(), g_settings.sounds.ricochet.c_str(),
                 g_settings.sounds.nearMissWhiz.c_str(), g_settings.sounds.nearMissCrack.c_str(),
                 g_settings.sounds.nearMissRadius, g_settings.sounds.distantSoundDistance,
                 g_settings.sounds.friendlyRange, g_settings.sounds.friendlyFadeStart,
                 g_settings.sounds.nearMissFriendlyOnly ? 1 : 0,
                 g_settings.sounds.nearMissRandom ? 1 : 0,
                 g_settings.sounds.materialVolume, g_settings.sounds.materialFullDistance,
                 g_settings.sounds.materialFadeDistance, g_settings.sounds.materialMinVolume,
                 g_settings.sounds.cameraAttenuation ? 1 : 0, g_settings.sounds.cameraInnerRatio,
                 g_settings.sounds.cameraOuterRatio, g_settings.sounds.cameraMinVolume, soundCameraHooks ? 1 : 0);
    }
    api->Log("ready: %d caliber group(s), %d surface rule(s), up to %d obstacle(s), attenuation wall %.0f%% wood "
             "%.0f%% metal %.0f%% fence %.0f%% human %.0f%%, effects %d",
             static_cast<int>(g_settings.calibers.size()), static_cast<int>(g_settings.surfaces.size()),
             g_settings.maxObstacles, g_settings.AttenuationAt(cfg::MAT_WALL, 0) * 100.0f,
             g_settings.AttenuationAt(cfg::MAT_WOOD, 0) * 100.0f, g_settings.AttenuationAt(cfg::MAT_METAL, 0) * 100.0f,
             g_settings.AttenuationAt(cfg::MAT_FENCE, 0) * 100.0f, g_settings.AttenuationAt(cfg::MAT_HUMAN, 0) * 100.0f,
             g_settings.effects ? 1 : 0);
    api->Log("dead body blocking: %s, %d ms after death", g_settings.deadBodyBlockMs > 0 ? "on" : "off",
             g_settings.deadBodyBlockMs);
    api->Log("wall breaching: %s, shot table: %s, hole radius %.2f m",
             g_settings.breakWalls && g_settings.wallBreachArea ? "enabled" : "disabled",
             g_settings.wallBreakMode == 1 ? "destruction" : "realistic",
             static_cast<float>(g_settings.wallBreakRadiusCm) * 0.01f);
    return 0;
}
