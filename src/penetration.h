// penetration.h - what happens to a bullet when it meets a registered surface.
//
// The game asks the collision world for the hits along a bullet's path; the first blocking hit normally ends the
// shot. This plugin post-processes that answer: when the blocker is a registered surface and the caliber's chance
// succeeds, it traces onwards from just past the surface, merges the hits behind it, and hands the longer list back.
// Damage that lands behind a crossed surface is scaled down by the attenuation of what was crossed.
//
// Entity binding: a surface is any entity template name in [surfaces], so a material can be bound to walls, doors,
// vehicles, crates or anything else the game builds an entity for - not only walls and doors.
//
// Human pass-through uses the game's own overpenetration flag on the ammo template (a shot with it pierces the first
// human it hits). The chance is rolled per shot in the firearm hook and the flag is restored straight after the shot,
// so the plugin never leaves changed game state behind (R14).
#pragma once

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <unordered_map>
#include <vector>

#include "config.h"
#include "game.h"
#include "bullet_effects.h"

namespace pen {

enum { MAX_SHOTS = 16, MAX_HITS = 128, MAX_RECORD = 48, MAX_FRIENDLY = 8 };

inline thread_local int g_probing = 0;

inline const bulletfx::Rule* BulletRuleForAmmo(void* ammo)
{
    if (!ammo) {
        return nullptr;
    }
    const char* name = g::AmmoName(ammo);
    return name ? bulletfx::FindRule(name) : nullptr;
}

// A rule's armorPenetration replaces the ammo template's AP before FHB applies surface/armor attenuation. Keep every
// FHB AP consumer on this helper so the override also affects the armor module, not only the native Damage field.
inline float AmmoApForRule(void* ammo, float distance)
{
    const bulletfx::Rule* rule = BulletRuleForAmmo(ammo);
    if (rule && rule->hasArmorPenetration) {
        return rule->armorPenetration;
    }
    return g::AmmoApAt(ammo, distance);
}

struct EquipmentSound {
    float normal = -1.0f;
    float placing = -1.0f;
};
inline std::unordered_map<std::string, EquipmentSound> g_equipmentSounds;
inline std::wstring g_soundRoot;
inline std::wstring g_soundModRoot;

inline std::string ReadEquipmentText(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return {};
    }
    const std::streamoff end = file.tellg();
    if (end <= 0) {
        return {};
    }
    std::string text(static_cast<size_t>(end), '\0');
    file.seekg(0, std::ios::beg);
    file.read(&text[0], static_cast<std::streamsize>(text.size()));
    return text;
}

inline bool IsXmlNameChar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

inline bool IsXmlNameStart(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

inline float EquipmentAttributeInRange(const std::string& text, size_t begin, size_t end, const char* name)
{
    const std::string token = std::string(name) + "=\"";
    size_t at = begin;
    while ((at = text.find(token, at)) != std::string::npos && at < end) {
        const size_t numberStart = at + token.size();
        size_t numberEnd = numberStart;
        while (numberEnd < end && ((text[numberEnd] >= '0' && text[numberEnd] <= '9') || text[numberEnd] == '.')) {
            ++numberEnd;
        }
        // The old regex was [0-9.]+ immediately followed by a quote; e.g. "100 " did not match.
        if (numberEnd > numberStart && numberEnd < end && text[numberEnd] == '"') {
            return static_cast<float>(strtod(text.c_str() + numberStart, nullptr));
        }
        at = numberStart;
    }
    return -1.0f;
}

// Linear tag scanner replacing a backtracking std::regex over every equipment XML. Most files contain no
// audibleSoundRadius at all and are skipped after one substring scan; the remaining ones are scanned once.
inline void LoadEquipmentSoundFile(const std::filesystem::path& path)
{
    const std::string text = ReadEquipmentText(path);
    if (text.empty() || text.find("audibleSoundRadius") == std::string::npos) {
        return;
    }
    size_t pos = 0;
    while ((pos = text.find('<', pos)) != std::string::npos) {
        if (pos + 1 >= text.size() || !IsXmlNameStart(text[pos + 1])) {
            ++pos;
            continue;
        }
        const size_t openEnd = text.find('>', pos + 1);
        if (openEnd == std::string::npos) {
            return;
        }
        size_t nameEnd = pos + 1;
        while (nameEnd < openEnd && IsXmlNameChar(text[nameEnd])) {
            ++nameEnd;
        }
        // The old element regex required a name="..." attribute on the opening tag.
        size_t nameAt = text.find("name=\"", pos + 1);
        if (nameAt == std::string::npos || nameAt >= openEnd ||
            (nameAt > 0 && IsXmlNameChar(text[nameAt - 1]))) {
            pos = openEnd + 1;
            continue;
        }
        const size_t valueStart = nameAt + 6;
        const size_t valueEnd = text.find('"', valueStart);
        if (valueEnd == std::string::npos || valueEnd >= openEnd || valueEnd == valueStart) {
            pos = openEnd + 1;
            continue;
        }
        const std::string tagName = text.substr(pos + 1, nameEnd - pos - 1);
        const std::string closing = "</" + tagName + ">";
        const size_t close = text.find(closing, openEnd + 1);
        if (close == std::string::npos) {
            pos = openEnd + 1;
            continue;
        }
        // The regex matched the whole element, so nested named elements were not separate candidates.
        EquipmentSound sound;
        sound.normal = EquipmentAttributeInRange(text, openEnd + 1, close, "audibleSoundRadius");
        sound.placing = EquipmentAttributeInRange(text, openEnd + 1, close, "audibleSoundRadiusForPlacing");
        if (sound.normal > 0.0f || sound.placing > 0.0f) {
            g_equipmentSounds[text.substr(valueStart, valueEnd - valueStart)] = sound;
        }
        pos = close + closing.size();
    }
}

inline void LoadEquipmentSoundRadii(const wchar_t* gameDir)
{
    g_equipmentSounds.clear();
    g_soundRoot = gameDir ? gameDir : L"";
    if (!gameDir || !*gameDir) {
        return;
    }
    const std::filesystem::path game(gameDir);
    LoadEquipmentSoundFile(game / L"data/equipment/various.xml");
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(game / L"data/equipment", ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == L".xml") {
            LoadEquipmentSoundFile(entry.path());
        }
    }
    std::filesystem::path roots[] = {
        game / L"mods", game / L"mods_upload", game.parent_path().parent_path() / L"workshop/content/1239080"};
    for (const auto& root : roots) {
        for (const auto& mod : std::filesystem::directory_iterator(root, ec)) {
            if (!mod.is_directory(ec)) {
                continue;
            }
            for (const auto& file : std::filesystem::directory_iterator(mod.path() / L"equipment", ec)) {
                if (file.is_regular_file(ec) && file.path().extension() == L".xml") {
                    LoadEquipmentSoundFile(file.path());
                }
            }
        }
    }
}

inline const EquipmentSound* EquipmentSoundFor(const char* name)
{
    if (!name) {
        return nullptr;
    }
    auto it = g_equipmentSounds.find(name);
    return it == g_equipmentSounds.end() ? nullptr : &it->second;
}

// Wall Penetrating owns the enemy AI reaction path. When both plugins are loaded, skip FHB processing for
// enemy AI shots so only WallPen's AI reactions run.
inline bool g_compatWallPen = true;
inline bool g_wallPenOwnsAi = false;
inline std::atomic<long> g_wallPenSkipped{0};

inline bool WallPenLoaded()
{
    static int state = -1;
    if (state < 0) {
        state = GetModuleHandleA("WallPen113.dll") != nullptr ? 1 : 0;
    }
    return state == 1;
}

struct AttenEntry {
    void* entity;
    float x, y, z;
    float factor;     // damage kept for this hit
    float critFactor; // product of the penetration chances crossed
    float apFactor;   // armor penetration kept for this hit
};

struct Shot {
    bool active = false;
    bool bullet = false;
    bool ai = false; // enemy AI shot; WallPen keeps its own AI/penetration path when present
    // Fired inside Human_Server::ProcessCmdDoorShotgun, i.e. by the native breacher-shotgun door command. Tagging
    // the actual shot keeps this protection independent of reload length and of the action's End callback.
    bool breacherDoorShot = false;
    // First enemy hit after at least one surface was crossed: source for the Dev cover-reaction prototype.
    void* hitEnemy = nullptr;
    g::Vec3 hitEnemyPos{};
    bool coverQueued = false;
    bool suppressionQueued = false;
    bool supportQueued = false;
    float coverEndDistance = 0.0f;
    float critAttenuation = 1.0f;
    struct PendingVip {
        void* entity;
        g::Vec3 position;
        float distance;
    };
    PendingVip pendingVips[4];
    int pendingVipCount = 0;
    // Human hits inserted after Apply (enemy HVT synthetic path); resolved with the normal human roll afterwards.
    void* postHumanVips[8] = {};
    int postHumanVipCount = 0;
    // Human bodies passed by this shot in Apply, and the AP factor those passed bodies kept.
    int humanBodiesPassed = 0;
    float humanApKept = 1.0f;
    int caliber = 0;
    int humanRoll = -1; // -1: no opinion; 0: blocked; 1: the game pierced the first human
    bool passedHumanForSound = false; // earlier ray pass(es) of this shot went through a human body
    void* ammo = nullptr;
    bool hasRangeLimit = false;
    float rangeLimit = 0.0f; // maximum bullet travel from the muzzle, in meters
    void* tracerTemplate = nullptr; // source weapon's tracerTemplate resolved to a ParticleSystem_Template
    const char* tracerTemplateName = nullptr; // stable template name, saved in replay events instead of its pointer
    bool overpenSaved = false;
    unsigned char overpenOld = 0;
    // The shot's own ray: every later bullet query of this shot starts where the first one did.
    bool hasMuzzle = false;
    g::Vec3 muzzle{};
    g::Vec3 direction{};
    uint32_t ignore = 0;
    int obstacles = 0;
    int crossed = 0; // surfaces crossed so far, used to pick the attenuation layer
    float attenuation = 1.0f;
    float penetrationAttenuation = 1.0f;
    AttenEntry behind[MAX_RECORD];
    int behindCount = 0;
    // Friendly fire: the shooter is resolved from the firearm, and bodies of its own group are found with a second,
    // unfiltered trace because the game's bullet filter removes them from the ray. Damage is settled after the shot.
    void* owner = nullptr;
    uint32_t ownerId = 0;
    uint32_t group = 0;
    int team = -1;
    bool ownerKnown = false;
    bool primaryRay = false;
    bool scanned = false;
    struct Friendly {
        void* entity;
        g::Vec3 position;
        float distance;
        float factor;
        float health; // health when found, so a body the game damaged itself is not hit twice
    };
    Friendly friends[MAX_FRIENDLY];
    int friendCount = 0;
    // Damage kept at a distance along the path: a body in front of a crossed surface keeps more than one behind it.
    struct DamageStep {
        float distance;
        float factor;
    };
    DamageStep steps[MAX_RECORD];
    int stepCount = 0;
    // Shield and body-armour layers resolve at damage time, after the ray has already been traced. Record what each
    // penetrated layer kept so later hits on the same bullet can consume the residual; a blocked layer stops them.
    struct ArmorPass {
        void* entity;
        float x, y, z;
        float dx, dy, dz; // incoming bullet direction of this pass, to keep shotgun pellets on separate rays apart
        float damageKept;
        float penetrationKept;
        bool stopped;
    };
    ArmorPass armorPasses[MAX_RECORD];
    int armorPassCount = 0;
    // Humans already given a BulletEffectRules timeline by this shot. A shotgun or a pass-through body must not queue
    // the same hit-triggered stages more than once for the same target.
    struct RuleTarget {
        void* target;
        uint32_t id;
    };
    RuleTarget ruleTargets[16];
    int ruleTargetCount = 0;
};

struct Trace {
    void* world = nullptr;
    g::RaycastParams params{};
    g::RaycastResult* out = nullptr;
    int capacity = 0;
    Shot* shot = nullptr;
};

inline const DK2ML_API* g_api = nullptr;
inline cfg::Settings* g_config = nullptr;
inline void SetSettings(cfg::Settings* settings) { g_config = settings; }

// --- replay of FHB sound and particle outputs -------------------------------------------------------------
// The game replays recorded orders; it does not rerun the plugin's shot/damage simulation. dk2ml's replay data lets
// us save the resolved FHB outputs (sound ids, particle spawns and ricochet tracers) with the mission game time and
// play them back at the same time. GameCommon::m_gameTime is the cookbook's clock for both live play and replay.
enum ReplayEventType : uint8_t { ReplayEventFx = 1, ReplayEventTracer = 2, ReplayEventSound = 3 };

struct ReplayEvent {
    int32_t timeMs = 0;
    uint8_t type = 0;
    uint8_t fxKind = 0; // Fx: index into the six resolved particle templates (native or FHB single-burst)
    g::Vec3 position{};
    g::Vec3 direction{}; // Tracer: displacement vector from start to the reflected hit (direction + length)
    g::Matrix3 rotation{};
    float volume = 1.0f;
    uint8_t ignoreCamera = 0;
    std::string id; // Sound id or tracer ParticleSystem_Template name
};

constexpr uint8_t kReplayMagic[4] = {'F', 'H', 'B', 'R'};
constexpr uint16_t kReplayVersion = 1;
constexpr uint32_t kReplayHeaderSize = 16;
inline std::vector<uint8_t> g_replayRecord; // live mission, in record order
inline uint32_t g_replayRecordCount = 0;
inline uint32_t g_replayRecordDropped = 0;
inline std::vector<ReplayEvent> g_replayEvents; // loaded replay, sorted by time
inline size_t g_replayCursor = 0;
inline int32_t g_replayLastMs = -1;
inline bool g_replayPendingStart = false;
inline bool g_replayEmptyLogged = false;
inline bool g_replayFirstEventLogged = false;
inline std::atomic<long> g_replayPlayed{0};

inline bool ReplayIsReplaying()
{
    return g_api && dk2ml::IsReplaying(g_api);
}

inline int32_t ReplayGameTimeMs()
{
    if (!g::g_pGameClient.Resolved() || !g::GameCommon_gameTime.Resolved()) {
        return -1;
    }
    void* client = *g::g_pGameClient;
    if (!client) {
        return -1;
    }
    return dk2ml::At<int32_t>(client, g::GameCommon_gameTime.Offset());
}

inline bool ReplayCanAppend(size_t bytes)
{
    return kReplayHeaderSize + g_replayRecord.size() + bytes <= DK2ML_REPLAY_MAX_DATA;
}

template <typename T>
inline void ReplayAppendPod(std::vector<uint8_t>& out, const T& value)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}

template <typename T>
inline void ReplayAppendPod(const T& value)
{
    ReplayAppendPod(g_replayRecord, value);
}

inline void ReplayAppendString(const std::string& value)
{
    uint16_t length = static_cast<uint16_t>(value.size() > 0xFFFFu ? 0xFFFFu : value.size());
    ReplayAppendPod(length);
    g_replayRecord.insert(g_replayRecord.end(), value.data(), value.data() + length);
}

inline bool ReplayReadString(dk2ml::ByteReader& reader, std::string* out)
{
    uint16_t length = 0;
    if (!reader.Get(&length) || length > 1024) {
        return false;
    }
    out->resize(length);
    return length == 0 || reader.Bytes(&(*out)[0], length);
}

inline int32_t ReplayEventTimeNow()
{
    if (ReplayIsReplaying()) {
        return -1;
    }
    return ReplayGameTimeMs();
}

inline void ReplayNoteDropped()
{
    if (g_replayRecordDropped++ == 0 && g_api) {
        g_api->Log("replay: FHB sound/FX log reached the 1 MiB loader limit; later events are not recorded");
    }
}

inline void ReplayRecordFx(uint8_t templateKind, const g::Vec3& position, const g::Matrix3& rotation)
{
    const int32_t now = ReplayEventTimeNow();
    if (now < 0 || templateKind >= 6) {
        return;
    }
    const size_t bytes = 4 + 1 + 1 + sizeof(g::Vec3) + sizeof(g::Matrix3);
    if (!ReplayCanAppend(bytes)) {
        ReplayNoteDropped();
        return;
    }
    ReplayAppendPod(now);
    uint8_t type = ReplayEventFx;
    ReplayAppendPod(type);
    ReplayAppendPod(templateKind);
    ReplayAppendPod(position);
    ReplayAppendPod(rotation);
    ++g_replayRecordCount;
}

inline void ReplayRecordTracer(const char* name, const g::Vec3& start, const g::Vec3& direction)
{
    const int32_t now = ReplayEventTimeNow();
    if (now < 0 || !name || !*name) {
        return;
    }
    const size_t length = std::strlen(name);
    if (length > 1024) {
        return;
    }
    const size_t bytes = 4 + 1 + 2 + length + sizeof(g::Vec3) + sizeof(g::Vec3);
    if (!ReplayCanAppend(bytes)) {
        ReplayNoteDropped();
        return;
    }
    ReplayAppendPod(now);
    uint8_t type = ReplayEventTracer;
    ReplayAppendPod(type);
    ReplayAppendString(name);
    ReplayAppendPod(start);
    ReplayAppendPod(direction);
    ++g_replayRecordCount;
}

inline void ReplayRecordSound(const std::string& id, const g::Vec3& position, float volume, bool ignoreCamera)
{
    const int32_t now = ReplayEventTimeNow();
    if (now < 0 || id.empty() || id.size() > 1024) {
        return;
    }
    const size_t bytes = 4 + 1 + 2 + id.size() + sizeof(g::Vec3) + 4 + 1;
    if (!ReplayCanAppend(bytes)) {
        ReplayNoteDropped();
        return;
    }
    ReplayAppendPod(now);
    uint8_t type = ReplayEventSound;
    ReplayAppendPod(type);
    ReplayAppendString(id);
    ReplayAppendPod(position);
    ReplayAppendPod(volume);
    uint8_t ignored = ignoreCamera ? 1 : 0;
    ReplayAppendPod(ignored);
    ++g_replayRecordCount;
}

// Called by the loader after it wrote the mission's replay file. Only the current mission recording is saved.
inline void ReplaySave(DK2ML_ReplayWriter* out, void*)
{
    if (!g_api || !out) {
        return;
    }
    std::vector<uint8_t> packet;
    packet.reserve(kReplayHeaderSize + g_replayRecord.size());
    packet.insert(packet.end(), kReplayMagic, kReplayMagic + sizeof(kReplayMagic));
    ReplayAppendPod(packet, kReplayVersion);
    uint16_t reserved16 = 0;
    ReplayAppendPod(packet, reserved16);
    uint32_t count = g_replayRecordCount;
    // Write all four header fields explicitly below (kept simple and independent of struct padding).
    ReplayAppendPod(packet, count);
    uint32_t reserved32 = 0;
    ReplayAppendPod(packet, reserved32);
    packet.insert(packet.end(), g_replayRecord.begin(), g_replayRecord.end());
    const DK2ML_Status status = g_api->ReplayWrite(out, packet.data(), packet.size());
    if (status == DK2ML_OK) {
        g_api->Log("replay: saved FHB sound/FX log: %u events, %llu bytes, %u dropped", g_replayRecordCount,
                   static_cast<unsigned long long>(packet.size()), g_replayRecordDropped);
    } else {
        g_api->Log("replay: could not save FHB sound/FX log (status=%d)", static_cast<int>(status));
    }
}

// Called by the loader when a replay starts (also on restart and skip). The bytes can be from another player,
// so all counts and lengths are validated through ByteReader before anything is kept.
inline void ReplayLoad(const void* data, size_t size, void*)
{
    g_replayEvents.clear();
    g_replayCursor = 0;
    g_replayLastMs = -1;
    g_replayPendingStart = true;
    g_replayEmptyLogged = false;
    g_replayFirstEventLogged = false;
    g_replayPlayed.store(0);
    if (!g_api) {
        return;
    }
    auto fail = [&](const char* why) {
        g_replayEvents.clear();
        g_api->Log("replay: ignoring invalid FHB sound/FX data (%s, %llu bytes)", why,
                   static_cast<unsigned long long>(size));
    };
    if (!data || size < kReplayHeaderSize) {
        g_api->Log("replay: this replay has no FHB sound/FX data (older replay or recording was unavailable)");
        g_replayEmptyLogged = true;
        return;
    }
    dk2ml::ByteReader reader{data, size};
    uint8_t magic[4]{};
    if (!reader.Bytes(magic, sizeof(magic))) {
        fail("header");
        return;
    }
    for (int i = 0; i < 4; ++i) {
        if (magic[i] != kReplayMagic[i]) {
            fail("wrong magic");
            return;
        }
    }
    uint16_t version = 0;
    uint16_t reserved16 = 0;
    uint32_t count = 0;
    uint32_t reserved32 = 0;
    if (!reader.Get(&version) || !reader.Get(&reserved16) || !reader.Get(&count) || !reader.Get(&reserved32)) {
        fail("short header");
        return;
    }
    if (version != kReplayVersion) {
        fail("unknown version");
        return;
    }
    if (count > size / 5 + 1 || count > 200000u) {
        fail("bad count");
        return;
    }
    g_replayEvents.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        ReplayEvent event;
        uint8_t type = 0;
        if (!reader.Get(&event.timeMs) || !reader.Get(&type)) {
            fail("truncated event");
            return;
        }
        event.type = type;
        if (type == ReplayEventFx) {
            if (!reader.Get(&event.fxKind) || event.fxKind >= 6 || !reader.Bytes(&event.position, sizeof(g::Vec3)) ||
                !reader.Bytes(&event.rotation, sizeof(g::Matrix3))) {
                fail("bad FX event");
                return;
            }
        } else if (type == ReplayEventTracer) {
            if (!ReplayReadString(reader, &event.id) || !reader.Bytes(&event.position, sizeof(g::Vec3)) ||
                !reader.Bytes(&event.direction, sizeof(g::Vec3)) || event.id.empty()) {
                fail("bad tracer event");
                return;
            }
        } else if (type == ReplayEventSound) {
            if (!ReplayReadString(reader, &event.id) || !reader.Bytes(&event.position, sizeof(g::Vec3)) ||
                !reader.Get(&event.volume) || !reader.Get(&event.ignoreCamera) || event.ignoreCamera > 1 ||
                event.id.empty()) {
                fail("bad sound event");
                return;
            }
        } else {
            fail("unknown event type");
            return;
        }
        g_replayEvents.push_back(std::move(event));
    }
    std::stable_sort(g_replayEvents.begin(), g_replayEvents.end(),
                     [](const ReplayEvent& a, const ReplayEvent& b) { return a.timeMs < b.timeMs; });
    if (g_api) {
        g_api->Log("replay: loaded FHB sound/FX log: %u events, %llu bytes, time %d..%d ms", count,
                   static_cast<unsigned long long>(size), g_replayEvents.empty() ? 0 : g_replayEvents.front().timeMs,
                   g_replayEvents.empty() ? 0 : g_replayEvents.back().timeMs);
    }
}

// MAP_LOADED: the live mission starts with a fresh recording log. Replay playback keeps its separately loaded list;
// the cursor restarts in case MAP_LOADED fires just after the replay load callback.
inline void ReplayOnMapLoaded()
{
    g_replayRecord.clear();
    g_replayRecordCount = 0;
    g_replayRecordDropped = 0;
    g_replayCursor = 0;
    g_replayLastMs = -1;
    g_replayPendingStart = true;
    g_replayEmptyLogged = false;
    g_replayFirstEventLogged = false;
    g_replayPlayed.store(0);
}

struct SoundIdCacheEntry {
    std::string token;
    std::string id;
};
inline std::vector<SoundIdCacheEntry> g_soundIdCache;
inline int g_soundWarningCount = 0;

inline void LogSoundOnce(const std::string& message)
{
    if (!g_api || g_soundWarningCount >= 12) {
        return;
    }
    ++g_soundWarningCount;
    g_api->Log("sound: %s", message.c_str());
}

inline bool EndsWithSoundExtension(const std::string& token)
{
    const size_t dot = token.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }
    const std::string ext = token.substr(dot);
    return cfg::Settings::EqualsIgnoreCase(ext.c_str(), ".wav") ||
           cfg::Settings::EqualsIgnoreCase(ext.c_str(), ".ogg");
}

// Resolves a configured token to a sound-library ID. A library ID is used directly; a path is checked against the
// game directory and registered through SoundManager::CreateSoundEntry under a stable synthetic ID.
inline std::string ResolveSoundToken(const std::string& rawToken)
{
    const std::string token = cfg::Trim(rawToken);
    if (token.empty()) {
        return std::string();
    }
    for (const SoundIdCacheEntry& entry : g_soundIdCache) {
        if (entry.token == token) {
            return entry.id;
        }
    }
    auto remember = [&](const std::string& id) -> std::string {
        g_soundIdCache.push_back(SoundIdCacheEntry{token, id});
        return id;
    };
    if (!g::HashedStringCtor.Resolved() || !g::SoundIDValid.Resolved() ||
        (!g::SoundPlay.Resolved() && !g::SoundQueuePlay.Resolved())) {
        return remember(std::string());
    }
    const bool modRelative = token.rfind("mod:", 0) == 0;
    const bool looksLikePath = token.find('/') != std::string::npos || token.find('\\') != std::string::npos ||
                               EndsWithSoundExtension(token) || modRelative;
    std::string id;
    if (looksLikePath) {
        std::string registerPath = token;
        std::filesystem::path file(token);
        std::error_code ec;
        if (modRelative) {
            if (g_soundModRoot.empty()) {
                LogSoundOnce("mod-relative sound path used before the mod directory is known: " + token);
                return remember(std::string());
            }
            std::string relative = token.substr(4);
            while (!relative.empty() && (relative[0] == '/' || relative[0] == '\\')) {
                relative.erase(relative.begin());
            }
            file = std::filesystem::path(g_soundModRoot) / std::filesystem::path(relative);
            registerPath = file.string();
        } else if (!file.is_absolute()) {
            file = std::filesystem::path(g_soundRoot) / file;
        }
        if (registerPath.size() > 120) {
            LogSoundOnce("path is too long for the game's sound table (max 120 characters): " + token);
            return remember(std::string());
        }
        if (g_soundRoot.empty() || !std::filesystem::is_regular_file(file, ec)) {
            LogSoundOnce("file not found: " + token);
            return remember(std::string());
        }
        uint32_t hash = 2166136261u;
        for (unsigned char c : registerPath) {
            hash ^= c;
            hash *= 16777619u;
        }
        char name[32] = {};
        snprintf(name, sizeof(name), "fhb_%08x", hash);
        id = name;
        if (!g::CreateSoundEntry.Resolved()) {
            LogSoundOnce("runtime sound registration is unavailable for path: " + token);
            return remember(std::string());
        }
        if (!g::CreateSoundEntry(id.c_str(), registerPath.c_str(), 2 /* VOLUME_GAME */, false, false, true)) {
            LogSoundOnce("could not register sound path: " + token);
            return remember(std::string());
        }
    } else {
        id = token;
    }
    struct alignas(8) HashString {
        const char* text;
        uint32_t hash;
        uint32_t pad;
    } hashed{};
    g::HashedStringCtor(&hashed, id.c_str(), false);
    if (!g::SoundIDValid(&hashed)) {
        LogSoundOnce("no such game sound ID: " + token);
        return remember(std::string());
    }
    return remember(id);
}

inline void* g_soundCamera = nullptr;

struct SoundViewMetrics {
    bool valid = false;
    g::Vec3 center{};
    float halfX = 0.0f;
    float halfZ = 0.0f;
};

// Captured from GameRenderer::RenderGame(..., Camera const&): argument 0 is the renderer (`this`), argument 2 is
// the active camera. The camera's world-space frustum corners are read on demand, so no private Camera offsets are
// assumed (important across game updates).
inline int SoundCameraPre(DK2ML_Regs* regs, void*)
{
    void* camera = dk2ml::Arg<void*>(regs, 2);
    if (camera) {
        g_soundCamera = camera;
        if (g_api) {
            static std::atomic<long> captures{0};
            if (captures.fetch_add(1) < 4) {
                g_api->Log("sound camera captured: %p", camera);
            }
        }
    }
    return DK2ML_CALL_ORIGINAL;
}

inline bool ReadSoundView(SoundViewMetrics* out)
{
    if (!out || !g_soundCamera || !g::CameraComputeFrustumPoints.Resolved()) {
        return false;
    }
    g::Vec3 points[8] = {};
    g::CameraComputeFrustumPoints(g_soundCamera, points);
    float minX = points[0].x, maxX = points[0].x;
    float minZ = points[0].z, maxZ = points[0].z;
    for (int i = 0; i < 8; ++i) {
        if (!std::isfinite(points[i].x) || !std::isfinite(points[i].z)) {
            return false;
        }
        if (points[i].x < minX) minX = points[i].x;
        if (points[i].x > maxX) maxX = points[i].x;
        if (points[i].z < minZ) minZ = points[i].z;
        if (points[i].z > maxZ) maxZ = points[i].z;
    }
    const float halfX = (maxX - minX) * 0.5f;
    const float halfZ = (maxZ - minZ) * 0.5f;
    if (!(halfX > 0.01f) || !(halfZ > 0.01f)) {
        return false;
    }
    out->valid = true;
    out->center = g::Vec3{(minX + maxX) * 0.5f, 0.0f, (minZ + maxZ) * 0.5f};
    out->halfX = halfX;
    out->halfZ = halfZ;
    return true;
}

inline float CameraVolumeGain(const g::Vec3& position, bool ignoreAttenuation = false)
{
    if (ignoreAttenuation || !g_config || !g_config->sounds.cameraAttenuation) {
        return 1.0f;
    }
    SoundViewMetrics view;
    if (!ReadSoundView(&view)) {
        if (g_api) {
            static std::atomic<long> unavailable{0};
            if (unavailable.fetch_add(1) < 8) {
                g_api->Log("camera gain unavailable: camera=%p frustum=%d", g_soundCamera,
                           g::CameraComputeFrustumPoints.Resolved() ? 1 : 0);
            }
        }
        return 1.0f; // no camera capture yet / unsupported build: preserve the old volume behaviour
    }
    const float nx = (position.x - view.center.x) / view.halfX;
    const float nz = (position.z - view.center.z) / view.halfZ;
    const float ratio = std::sqrt(nx * nx + nz * nz);
    const float inner = g_config->sounds.cameraInnerRatio;
    const float outer = g_config->sounds.cameraOuterRatio;
    float t = 0.0f;
    if (outer <= inner) {
        t = ratio >= outer ? 1.0f : 0.0f;
    } else {
        t = (ratio - inner) / (outer - inner);
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
    }
    t = t * t * (3.0f - 2.0f * t); // smoothstep from full volume to cameraMinVolume
    const float minimum = std::fmax(0.0f, std::fmin(2.0f, g_config->sounds.cameraMinVolume));
    const float gain = 1.0f + (minimum - 1.0f) * t;
    if (g_api) {
        static std::atomic<long> logs{0};
        if (logs.fetch_add(1) < 12) {
            g_api->Log("camera gain: pos=(%.1f,%.1f) center=(%.1f,%.1f) half=(%.1f,%.1f) ratio=%.2f gain=%.2f",
                       position.x, position.z, view.center.x, view.center.z, view.halfX, view.halfZ, ratio, gain);
        }
    }
    return gain;
}

inline bool PlaySoundById(const std::string& id, const g::Vec3& position, float volume = 1.0f,
                          bool ignoreCamera = false)
{
    if (id.empty() || !g::HashedStringCtor.Resolved() ||
        (!g::SoundPlay.Resolved() && !g::SoundQueuePlay.Resolved())) {
        return false;
    }
    ReplayRecordSound(id, position, volume, ignoreCamera);
    struct alignas(8) HashString {
        const char* text;
        uint32_t hash;
        uint32_t pad;
    } hashed{};
    g::HashedStringCtor(&hashed, id.c_str(), false);
    if (g::SoundPlay.Resolved()) {
        // sPlaybackOptions: delay=0, loop=false, effects on, volume=1, pitch=1, no time offset/effect.
        alignas(8) unsigned char options[32] = {};
        const float finalVolume = volume * (ignoreCamera ? 1.0f : CameraVolumeGain(position));
        *reinterpret_cast<float*>(options + 8) = finalVolume;
        *reinterpret_cast<float*>(options + 12) = 1.0f;
        const uint32_t played = g::SoundPlay(&hashed, 0, 0, options, &position);
        if (g_api) {
            static std::atomic<long> playLogs{0};
            if (playLogs.fetch_add(1) < 24) {
                g_api->Log("sound play: %s volume=%.3f pos=(%.1f,%.1f,%.1f) result=%u", id.c_str(),
                           finalVolume, position.x, position.y, position.z, played);
            }
        }
        return true;
    }
    // Fallback only: QueuePlay serialises when the game already has a queued sound.
    g::SoundQueuePlay(&hashed, 0, &position, false);
    return true;
}

// Returns the 3D distance to the nearest living player-side GOODGUY, or -1 when that state is unavailable.
inline float NearestFriendlyDistance(const g::Vec3& position)
{
    if (!g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() || !g::Human_humanType.Resolved() ||
        !g::Entity_health.Resolved()) {
        return -1.0f;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return -1.0f;
    }
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = reinterpret_cast<g::GameNode*>(head->next);
    int visited = 0;
    float best2 = 1.0e20f;
    bool found = false;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<g::GameNode*>(node->next);
        if (!human || g::Human_humanType(human) != 0 || !(g::Entity_health(human) > 0.0f)) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float dx = p.x - position.x;
        const float dy = p.y - position.y;
        const float dz = p.z - position.z;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best2) {
            best2 = d2;
            found = true;
        }
    }
    return found ? std::sqrt(best2) : -1.0f;
}

inline bool IsSoundNearFriendly(const g::Vec3& position, float range)
{
    if (!(range > 0.0f)) {
        return true; // 0 disables the gate.
    }
    const float distance = NearestFriendlyDistance(position);
    return distance < 0.0f || distance <= range; // missing state must never suppress otherwise valid audio.
}

inline bool UseDistantSoundFor(const g::Vec3& position)
{
    if (!g_config || !(g_config->sounds.distantSoundDistance > 0.0f)) {
        return false;
    }
    const float distance = NearestFriendlyDistance(position);
    return distance >= 0.0f && distance > g_config->sounds.distantSoundDistance;
}

inline const std::string& SelectDistantSound(const std::string& nearGroup, const std::string& distantGroup,
                                             bool useDistant)
{
    return useDistant && !distantGroup.empty() ? distantGroup : nearGroup;
}

inline float FriendlyRangeGain(const g::Vec3& position)
{
    if (!g_config) {
        return 1.0f;
    }
    const float range = g_config->sounds.friendlyRange;
    if (!(range > 0.0f)) {
        return 1.0f; // 0 disables the friendly-range fade
    }
    const float distance = NearestFriendlyDistance(position);
    if (distance < 0.0f || distance <= g_config->sounds.friendlyFadeStart) {
        return 1.0f;
    }
    if (distance >= range) {
        return 0.0f;
    }
    float start = g_config->sounds.friendlyFadeStart;
    if (start < 0.0f) start = 0.0f;
    if (start > range) start = range;
    const float t = (distance - start) / (range - start);
    const float smooth = t * t * (3.0f - 2.0f * t);
    const float gain = 1.0f - smooth;
    if (g_api) {
        static std::atomic<long> logs{0};
        if (logs.fetch_add(1) < 12) {
            g_api->Log("friendly range fade: distance=%.2f start=%.2f range=%.2f gain=%.2f", distance, start, range,
                       gain);
        }
    }
    return gain;
}

// Hit feedback keeps its punch farther out. Enemy hits use their own wider range (default 22 m).
inline float HitRangeGain(const g::Vec3& position, bool enemyHit = false)
{
    if (!g_config) {
        return 1.0f;
    }
    const cfg::SoundSettings& s = g_config->sounds;
    const float range = enemyHit ? s.enemyHitRange : s.friendlyRange;
    if (!(range > 0.0f)) {
        return 1.0f;
    }
    const float distance = NearestFriendlyDistance(position);
    const float hitStart = enemyHit ? s.enemyHitFadeStart : s.hitFadeStart;
    if (distance < 0.0f || distance <= hitStart) {
        return 1.0f;
    }
    if (distance >= range) {
        return 0.0f;
    }
    float start = hitStart;
    if (start < 0.0f) start = 0.0f;
    if (start > range) start = range;
    if (!(range > start)) {
        return 1.0f;
    }
    const float t = (distance - start) / (range - start);
    const float smooth = t * t * (3.0f - 2.0f * t);
    return 1.0f - smooth;
}

inline float MaterialVolumeAt(const g::Vec3& position)
{
    if (!g_config) {
        return 1.0f;
    }
    const cfg::SoundSettings& s = g_config->sounds;
    const float base = std::fmax(0.0f, std::fmin(2.0f, s.materialVolume));
    const float minimum = std::fmax(0.0f, std::fmin(2.0f, s.materialMinVolume));
    if (!(s.materialFadeDistance > 0.0f)) {
        return base;
    }
    const float distance = NearestFriendlyDistance(position);
    if (distance < 0.0f || distance <= s.materialFullDistance) {
        return base;
    }
    const float t = (distance - s.materialFullDistance) / s.materialFadeDistance;
    if (t >= 1.0f) {
        return minimum;
    }
    return base + (minimum - base) * t;
}

inline uint32_t NextRandom();

inline void PlaySoundEvent(const std::string& configured, const g::Vec3& position, float volume = 1.0f,
                           bool randomChoice = false, bool ignoreCamera = false, float rangeGainOverride = -1.0f)
{
    if (!g_config || !g_config->sounds.enabled || configured.empty()) {
        return;
    }
    // Beyond friendly_range this reaches zero smoothly; the playback request is still issued with gain zero.
    volume *= rangeGainOverride >= 0.0f ? rangeGainOverride : FriendlyRangeGain(position);
    if (randomChoice) {
        std::vector<std::string> tokens;
        size_t start = 0;
        while (start <= configured.size()) {
            const size_t comma = configured.find(',', start);
            std::string token =
                cfg::Trim(configured.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!token.empty()) {
                tokens.push_back(token);
            }
            if (comma == std::string::npos) {
                break;
            }
            start = comma + 1;
        }
        if (!tokens.empty()) {
            const size_t pick = static_cast<size_t>(NextRandom() % static_cast<uint32_t>(tokens.size()));
            PlaySoundById(ResolveSoundToken(tokens[pick]), position, volume, ignoreCamera);
        }
        return;
    }
    size_t start = 0;
    while (start <= configured.size()) {
        const size_t comma = configured.find(',', start);
        const std::string token =
            cfg::Trim(configured.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!token.empty()) {
            PlaySoundById(ResolveSoundToken(token), position, volume, ignoreCamera);
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
}

inline void PlayMaterialSound(int material, const g::Vec3& position, bool afterHuman = false)
{
    if (!g_config || !g_config->sounds.enabled) {
        return;
    }
    const cfg::SoundSettings& s = g_config->sounds;
    float volume = MaterialVolumeAt(position);
    if (afterHuman) {
        const float scale = std::fmax(0.0f, std::fmin(2.0f, s.postHumanMaterialVolume));
        volume *= scale;
        if (g_api) {
            static std::atomic<long> logs{0};
            if (logs.fetch_add(1) < 16) {
                g_api->Log("post-human material sound: material=%d scale=%.2f final=%.3f", material, scale, volume);
            }
        }
    }
    const bool distant = UseDistantSoundFor(position);
    switch (material) {
    case cfg::MAT_WALL:
        PlaySoundEvent(SelectDistantSound(s.wall, s.wallDistant, distant), position, volume);
        break;
    case cfg::MAT_WOOD:
        PlaySoundEvent(SelectDistantSound(s.wood, s.woodDistant, distant), position, volume);
        break;
    case cfg::MAT_METAL:
        PlaySoundEvent(SelectDistantSound(s.metal, s.metalDistant, distant), position, volume);
        break;
    case cfg::MAT_FENCE:
        PlaySoundEvent(SelectDistantSound(s.fence, s.fenceDistant, distant), position, volume);
        break;
    case cfg::MAT_THICKMETAL:
        PlaySoundEvent(SelectDistantSound(s.thickmetal, s.thickmetalDistant, distant), position, volume);
        break;
    case cfg::MAT_ARMORSTEEL:
        PlaySoundEvent(SelectDistantSound(s.armorsteel, s.armorsteelDistant, distant), position, volume);
        break;
    case cfg::MAT_PLASTIC:
        PlaySoundEvent(SelectDistantSound(s.plastic, s.plasticDistant, distant), position, volume);
        break;
    case cfg::MAT_SOIL:
        PlaySoundEvent(SelectDistantSound(s.soil, s.soilDistant, distant), position, volume);
        break;
    case cfg::MAT_GLASS:
        PlaySoundEvent(SelectDistantSound(s.glass, s.glassDistant, distant), position, volume);
        break;
    case cfg::MAT_NONE:
        // Unclassified blocking props have no ballistic material; use soil exclusively as their impact sound.
        PlaySoundEvent(SelectDistantSound(s.soil, s.soilDistant, distant), position, volume);
        break;
    default: break;
    }
}

inline void PlayHumanSound(bool armourBlocked, const g::Vec3& position, bool enemyHit = false)
{
    if (!g_config || !g_config->sounds.enabled) {
        return;
    }
    const cfg::SoundSettings& s = g_config->sounds;
    float volume = armourBlocked ? s.armorVolume : s.humanVolume;
    volume *= std::fmax(0.0f, std::fmin(2.0f, s.hitVolume));
    const bool distant = UseDistantSoundFor(position);
    const std::string& selected =
        armourBlocked ? SelectDistantSound(s.armor, s.armorDistant, distant)
                      : SelectDistantSound(s.human, s.humanDistant, distant);
    // Hit feedback can opt out of camera attenuation while keeping its hit-specific range fade.
    PlaySoundEvent(selected, position, volume, false, !g_config->sounds.hitCameraAttenuation,
                   HitRangeGain(position, enemyHit));
}

struct DelayedHitSound {
    bool armourBlocked = false;
    bool enemyHit = false;
    g::Vec3 position{};
    unsigned long long dueMs = 0;
};
inline DelayedHitSound g_delayedHitSounds[64];
inline int g_delayedHitSoundCount = 0;

inline void QueueHumanSound(bool armourBlocked, const g::Vec3& position, bool enemyHit = false)
{
    if (!g_config) {
        return;
    }
    const int delay = g_config->sounds.hitSoundDelayMs;
    if (delay <= 0) {
        PlayHumanSound(armourBlocked, position, enemyHit);
        return;
    }
    if (g_delayedHitSoundCount >= 64) {
        const DelayedHitSound oldest = g_delayedHitSounds[0];
        PlayHumanSound(oldest.armourBlocked, oldest.position, oldest.enemyHit);
        for (int i = 1; i < g_delayedHitSoundCount; ++i) {
            g_delayedHitSounds[i - 1] = g_delayedHitSounds[i];
        }
        --g_delayedHitSoundCount;
    }
    DelayedHitSound& entry = g_delayedHitSounds[g_delayedHitSoundCount++];
    entry.armourBlocked = armourBlocked;
    entry.enemyHit = enemyHit;
    entry.position = position;
    entry.dueMs = GetTickCount64() + static_cast<unsigned long long>(delay);
    if (g_api) {
        static std::atomic<long> logs{0};
        if (logs.fetch_add(1) < 16) {
            g_api->Log("hit sound scheduled: %s%s delay=%dms", armourBlocked ? "armor" : "flesh",
                       enemyHit ? " ENEMY" : "", delay);
        }
    }
}

inline void FlushDelayedHitSounds()
{
    if (g_delayedHitSoundCount <= 0) {
        return;
    }
    const unsigned long long now = GetTickCount64();
    int kept = 0;
    for (int i = 0; i < g_delayedHitSoundCount; ++i) {
        const DelayedHitSound entry = g_delayedHitSounds[i];
        if (entry.dueMs <= now) {
            PlayHumanSound(entry.armourBlocked, entry.position, entry.enemyHit);
        } else {
            g_delayedHitSounds[kept++] = entry;
        }
    }
    g_delayedHitSoundCount = kept;
}

struct DelayedNearMissSound {
    std::string sound;
    g::Vec3 position{};
    float volume = 1.0f;
    bool randomChoice = false;
    unsigned long long dueMs = 0;
};
inline DelayedNearMissSound g_delayedNearMissSounds[64];
inline int g_delayedNearMissSoundCount = 0;

inline void QueueNearMissSound(const std::string& sound, const g::Vec3& position, float volume,
                               bool randomChoice, int delayOverride = -1)
{
    if (!g_config) {
        return;
    }
    const int delay = delayOverride >= 0 ? delayOverride : g_config->sounds.nearMissDelayMs;
    if (delay <= 0) {
        PlaySoundEvent(sound, position, volume, randomChoice, !g_config->sounds.nearMissCameraAttenuation);
        return;
    }
    if (g_delayedNearMissSoundCount >= 64) {
        const DelayedNearMissSound oldest = g_delayedNearMissSounds[0];
        PlaySoundEvent(oldest.sound, oldest.position, oldest.volume, oldest.randomChoice,
                       !g_config->sounds.nearMissCameraAttenuation);
        for (int i = 1; i < g_delayedNearMissSoundCount; ++i) {
            g_delayedNearMissSounds[i - 1] = g_delayedNearMissSounds[i];
        }
        --g_delayedNearMissSoundCount;
    }
    DelayedNearMissSound& entry = g_delayedNearMissSounds[g_delayedNearMissSoundCount++];
    entry.sound = sound;
    entry.position = position;
    entry.volume = volume;
    entry.randomChoice = randomChoice;
    entry.dueMs = GetTickCount64() + static_cast<unsigned long long>(delay);
}

inline void FlushDelayedNearMissSounds()
{
    if (g_delayedNearMissSoundCount <= 0) {
        return;
    }
    const unsigned long long now = GetTickCount64();
    int kept = 0;
    for (int i = 0; i < g_delayedNearMissSoundCount; ++i) {
        const DelayedNearMissSound entry = g_delayedNearMissSounds[i];
        if (entry.dueMs <= now) {
            PlaySoundEvent(entry.sound, entry.position, entry.volume, entry.randomChoice,
                           !g_config->sounds.nearMissCameraAttenuation);
        } else {
            g_delayedNearMissSounds[kept++] = entry;
        }
    }
    g_delayedNearMissSoundCount = kept;
}

inline bool TraceHasHumanBefore(const Trace& trace, int before)
{
    if (!g_config) {
        return false;
    }
    if (before > trace.capacity) {
        before = trace.capacity;
    }
    for (int i = 0; i < before; ++i) {
        if (!trace.out[i].entity) {
            continue;
        }
        const char* name = g::TemplateName(trace.out[i].entity);
        if (name && g_config->SurfaceMaterial(name) == cfg::MAT_HUMAN) {
            return true;
        }
    }
    return false;
}

inline uint32_t g_seed = 0;
inline std::atomic<uint32_t> g_rng{0};
inline std::atomic<long> g_passed{0};
inline std::atomic<long> g_checks{0};
inline std::atomic<long> g_rayLog{0};
inline std::atomic<long> g_filterLog{0};
inline std::atomic<long> g_ricochets{0};
// A shield carrier just blocked a round: remember where and when, so the client damage path can zero the damage that
// the same round would deal to whoever stands behind that point. Keep several entries because one shot can contain
// multiple pellets and several shots can hit different points on the same shield.
struct ShieldHit {
    unsigned long long at = 0;
    g::Vec3 point{};
    void* carrier = nullptr;
    void* owner = nullptr;
    int level = -1;
};
inline ShieldHit g_shieldHits[8];
inline std::atomic<unsigned> g_shieldHitSeq{0};
inline unsigned long long GameNow();

inline void RecordShieldHit(void* carrier, const g::Vec3& point, void* owner, int level)
{
    const unsigned seq = g_shieldHitSeq.fetch_add(1);
    g_shieldHits[seq % 8] = ShieldHit{GameNow(), point, carrier, owner, level};
}

struct CoverReaction {
    void* enemy = nullptr;
    void* shooter = nullptr;
    g::Vec3 targetPos{};
    unsigned long long due = 0;
    unsigned long long nextShot = 0;
    unsigned long long targetExpire = 0;
    int shotsLeft = 0;
    int attempts = 0;
    int gapMs = 180;
    int kind = 0; // 0 = counterfire, 1 = crouch, 2 = standing up
    unsigned long long duckUntil = 0;
    unsigned long long standUntil = 0;
    bool movementStopped = false;
    bool firearmTargetReady = false;
    bool fired = false;
    g::FirearmTarget firearmTarget{};
};
inline CoverReaction g_coverReactions[8];
inline std::atomic<long> g_aiCoverShots{0};

struct GameNode {
    void* head;
    void* next;
    void* prev;
    void* owner;
};
// One line each, without needing debug: the first time every stage runs. A hang that stops before one of these tells
// where the game stopped.
inline std::atomic<long> g_seenFire{0};
inline std::atomic<long> g_seenRay{0};
inline std::atomic<long> g_seenVipPath{0};
inline std::atomic<long> g_seenVipBounce{0};
inline std::atomic<long> g_seenBreacherSkip{0};
inline std::atomic<long> g_seenCross{0};
inline std::atomic<long> g_seenDamage{0};
inline std::atomic<long> g_seenBody{0};
inline std::atomic<long> g_bodies{0};
inline std::atomic<long> g_deadBodySeenLogs{0};
inline std::atomic<long> g_deadBodyHitLogs{0};
inline std::atomic<long> g_deadBodyRollLogs{0};
inline std::atomic<long> g_deadBodyExpireLogs{0};
inline std::atomic<long> g_humanRollLogs{0};
inline std::atomic<long> g_humanStopLogs{0};
inline std::atomic<long> g_seenPass{0};
inline std::atomic<long> g_seenFriendly{0};
inline std::atomic<long> g_filterFriendly{0};
inline std::atomic<long> g_filterClose{0};
inline std::atomic<long> g_friendlyDamage{0};
inline std::atomic<long> g_noShooter{0};
inline std::atomic<long> g_breaks{0};
inline std::atomic<long> g_rayCount{0};

// --- accumulated damage on one wall or door ---
enum { MAX_DAMAGE_TRACK = 64 };
struct DamageTrack {
    void* entity;
    float shots;
};
inline DamageTrack g_damage[MAX_DAMAGE_TRACK];
inline int g_damageCount = 0;

// Area-based wall breaching (wall_breach_area): hits are grouped by wall entity, caliber and a small region on
// the wall. Reaching wall_break for that caliber fires one wall-only breach instead of destroying on every hit.
enum { MAX_WALL_BREACH_REGIONS = 128 };
struct WallBreachRegion {
    void* entity = nullptr;
    uint32_t entityId = 0;
    int caliber = -1; // most recent caliber that contributed to this region
    g::Vec3 center{};
    g::Vec3 normal{};
    int hits = 0;
    // Normalised breach progress: each hit adds 1 / that caliber's wall_break, and mixed calibers sum together.
    float progress = 0.0f;
    unsigned long long lastHitMs = 0;
};
inline WallBreachRegion g_wallBreach[MAX_WALL_BREACH_REGIONS];
inline int g_wallBreachCount = 0;
inline std::atomic<long> g_wallBreachBursts{0};
inline std::atomic<long> g_wallBreachDropped{0};

inline void ResetDamageTracking()
{
    g_damageCount = 0;
    g_wallBreachCount = 0;
}

inline void ResetWallBreachTracking()
{
    g_wallBreachCount = 0;
}

inline DamageTrack* TrackFor(void* entity)
{
    for (int i = 0; i < g_damageCount; ++i) {
        if (g_damage[i].entity == entity) {
            return &g_damage[i];
        }
    }
    if (g_damageCount >= MAX_DAMAGE_TRACK) {
        int weakest = 0;
        for (int i = 1; i < g_damageCount; ++i) {
            if (g_damage[i].shots < g_damage[weakest].shots) {
                weakest = i;
            }
        }
        g_damage[weakest].entity = entity;
        g_damage[weakest].shots = 0.0f;
        return &g_damage[weakest];
    }
    g_damage[g_damageCount].entity = entity;
    g_damage[g_damageCount].shots = 0.0f;
    return &g_damage[g_damageCount++];
}

// Whether the entity is a Wall_Server, found through its own type list. Only a wall may be sent to the wall damage
// path; anything else would be the wrong kind of object.
inline bool IsWallEntity(void* entity)
{
    if (!entity || !g::Wall_typeList.Resolved()) {
        return false;
    }
    void* list = g::Wall_typeList.Address();
    if (!list) {
        return false;
    }
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = reinterpret_cast<g::GameNode*>(head->next);
    for (int guard = 0; node && node != head && guard < 8192; ++guard) {
        if (node->owner == entity) {
            return true;
        }
        node = reinterpret_cast<g::GameNode*>(node->next);
    }
    return false;
}

// Breaks the surface through the game's own damage path: an explosive hit is what walls and doors break on. A wall is
// sent to Wall_Server, which records a local breach and rebuilds the wall (the breaching charge uses 999 damage); any
// other surface goes to the generic entity damage entry.
inline void BreakSurface(void* entity, const g::RaycastResult& hit)
{
    if (!g_config->breakAction) {
        return;
    }
    unsigned char damage[104] = {};
    const bool wall = IsWallEntity(entity);
    if (wall) {
        dk2ml::At<float>(damage, g::Damage_damage.Offset()) = static_cast<float>(g_config->wallBreakDamage);
        dk2ml::At<int32_t>(damage, g::Damage_type.Offset()) = g_config->wallBreakType;
        dk2ml::At<float>(damage, g::Damage_force.Offset()) = static_cast<float>(g_config->wallBreakForce);
        if (g::Damage_radius.Resolved()) {
            dk2ml::At<float>(damage, g::Damage_radius.Offset()) =
                static_cast<float>(g_config->wallBreakRadiusCm) * 0.01f;
        }
        dk2ml::At<g::Vec3>(damage, g::Damage_fromPos.Offset()) = hit.position;
        dk2ml::At<g::Vec3>(damage, g::Damage_fromDir.Offset()) = hit.normal;
    } else {
        dk2ml::At<float>(damage, g::Damage_damage.Offset()) = 100000.0f;
        dk2ml::At<int32_t>(damage, g::Damage_type.Offset()) = static_cast<int32_t>(g::DamageExplosive.Get());
    }
    dk2ml::At<g::Vec3>(damage, g::Damage_hitPos.Offset()) = hit.position;
    if (wall && g_config->wallBreakPath == 1 && g::WallTakeDamage.Resolved()) {
        g::WallTakeDamage(entity, damage);
    } else if (g::EntityTakeDamage.Resolved()) {
        g::EntityTakeDamage(entity, damage);
    }
    if (wall && g_breaks.load() <= 12 && g_api) {
        g_api->Log("break: wall breach at %.2f, %.2f, %.2f (damage %d type %d force %d path %d)", hit.position.x,
                   hit.position.y, hit.position.z, g_config->wallBreakDamage, g_config->wallBreakType,
                   g_config->wallBreakForce, g_config->wallBreakPath);
    }
}

// Wall-only explosive damage for area-based breaching. Unlike DamageArea_Server::Trigger this deliberately
// never touches Human_Server: only Wall_Server::TakeDamage receives the crafted DAMAGE_EXPLOSIVE hit.
inline bool BreakWallOnly(void* wall, const g::Vec3& hitPosition, const g::Vec3& fromPosition,
                          const g::Vec3& fromDirection, unsigned char* breachDamage = nullptr)
{
    const bool directWall = g::WallTakeDamage.Resolved();
    if (!g_config || !g_config->breakAction || !wall || (!directWall && !g::EntityTakeDamage.Resolved())) {
        return false;
    }
    unsigned char damage[104] = {};
    dk2ml::At<float>(damage, g::Damage_damage.Offset()) = static_cast<float>(g_config->wallBreakDamage);
    dk2ml::At<int32_t>(damage, g::Damage_type.Offset()) = g_config->wallBreakType;
    dk2ml::At<float>(damage, g::Damage_force.Offset()) = static_cast<float>(g_config->wallBreakForce);
    if (g::Damage_radius.Resolved()) {
        dk2ml::At<float>(damage, g::Damage_radius.Offset()) =
            static_cast<float>(g_config->wallBreakRadiusCm) * 0.01f;
    }
    dk2ml::At<g::Vec3>(damage, g::Damage_hitPos.Offset()) = hitPosition;
    dk2ml::At<g::Vec3>(damage, g::Damage_fromPos.Offset()) = fromPosition;
    dk2ml::At<g::Vec3>(damage, g::Damage_fromDir.Offset()) = fromDirection;
    if (breachDamage) {
        std::memcpy(breachDamage, damage, sizeof damage);
    }
    if (directWall) {
        g::WallTakeDamage(wall, damage);
    } else {
        g::EntityTakeDamage(wall, damage);
    }
    return true;
}

constexpr int kMaxWallEdgeSnapshot = 512;
constexpr float kWallEdgeMirrorSearchRadius = 1.5f;
constexpr int kMaxWallEdgeMirrorPairs = 1024;

// The extra visible piece is a real runtime WallBrokenEdge and the old debris cleanup would treat its open side as
// unsupported. Track each original/copy pair so cleanup judges only the original and removes both together.
struct WallEdgeMirrorPair {
    void* original = nullptr;
    void* copy = nullptr;
    bool originalSeen = false;
    bool copySeen = false;
};
inline WallEdgeMirrorPair g_wallEdgeMirrorPairs[kMaxWallEdgeMirrorPairs];
inline int g_wallEdgeMirrorPairCount = 0;

inline WallEdgeMirrorPair* FindWallEdgeMirrorPairByOriginal(void* entity)
{
    for (int i = 0; i < g_wallEdgeMirrorPairCount; ++i) {
        if (g_wallEdgeMirrorPairs[i].original == entity) {
            return &g_wallEdgeMirrorPairs[i];
        }
    }
    return nullptr;
}

inline WallEdgeMirrorPair* FindWallEdgeMirrorPairByCopy(void* entity)
{
    for (int i = 0; i < g_wallEdgeMirrorPairCount; ++i) {
        if (g_wallEdgeMirrorPairs[i].copy == entity) {
            return &g_wallEdgeMirrorPairs[i];
        }
    }
    return nullptr;
}

inline bool RegisterWallEdgeMirrorPair(void* original, void* copy)
{
    if (!original || !copy || original == copy) {
        return false;
    }
    if (WallEdgeMirrorPair* existing = FindWallEdgeMirrorPairByOriginal(original)) {
        existing->copy = copy;
        return true;
    }
    if (FindWallEdgeMirrorPairByCopy(original) || FindWallEdgeMirrorPairByCopy(copy)) {
        return false;
    }
    if (g_wallEdgeMirrorPairCount >= kMaxWallEdgeMirrorPairs) {
        return false;
    }
    WallEdgeMirrorPair& pair = g_wallEdgeMirrorPairs[g_wallEdgeMirrorPairCount++];
    pair = WallEdgeMirrorPair{};
    pair.original = original;
    pair.copy = copy;
    return true;
}

// The wall that produced each runtime WallBrokenEdge. This is exact (recorded from the damaged Wall_Server), not
// inferred from a ray, so cleanup cannot cross into a neighbouring or opposite wall.
constexpr int kMaxWallEdgeSources = 2048;
struct WallEdgeSource {
    void* entity = nullptr;
    void* wall = nullptr;
    bool used = false;
};
inline WallEdgeSource g_wallEdgeSources[kMaxWallEdgeSources];
inline int g_wallEdgeSourceCount = 0;

inline WallEdgeSource* FindWallEdgeSource(void* entity)
{
    for (int i = 0; i < g_wallEdgeSourceCount; ++i) {
        if (g_wallEdgeSources[i].entity == entity) {
            return &g_wallEdgeSources[i];
        }
    }
    return nullptr;
}

inline void RememberWallEdgeSource(void* entity, void* wall)
{
    if (!entity || !wall) {
        return;
    }
    if (WallEdgeSource* existing = FindWallEdgeSource(entity)) {
        existing->wall = wall;
        return;
    }
    if (g_wallEdgeSourceCount >= kMaxWallEdgeSources) {
        return;
    }
    WallEdgeSource& source = g_wallEdgeSources[g_wallEdgeSourceCount++];
    source = WallEdgeSource{};
    source.entity = entity;
    source.wall = wall;
}

inline bool IsWallEdgeTemplate(void* entity)
{
    const char* name = g::TemplateName(entity);
    return name && std::strncmp(name, "WallBrokenEdge", 14) == 0;
}

inline bool IsRuntimeWallEdge(void* entity)
{
    return entity && IsWallEdgeTemplate(entity) && g::Entity_createdAfterLoadTime.Resolved() &&
           g::Entity_createdAfterLoadTime(entity);
}

// Runtime wall-edge pieces near one damage point. Map-editor pieces are excluded, while the extra back-facing
// copies created below are runtime pieces and therefore appear in the next snapshot normally.
inline int CollectWallEdgesNear(const g::Vec3& center, float radius, void** out, int capacity)
{
    if (!g::BasicEntity_typeList.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_createdAfterLoadTime.Resolved()) {
        return -1;
    }
    const float r2 = radius * radius;
    int count = 0;
    void* list = g::BasicEntity_typeList.Address();
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = head ? reinterpret_cast<g::GameNode*>(head->next) : nullptr;
    for (int guard = 0; node && node != head && guard < 8192; ++guard) {
        g::GameNode* next = reinterpret_cast<g::GameNode*>(node->next);
        void* entity = node->owner;
        node = next;
        if (!entity || !IsRuntimeWallEdge(entity)) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(entity);
        const float dx = p.x - center.x;
        const float dy = p.y - center.y;
        const float dz = p.z - center.z;
        if (dx * dx + dy * dy + dz * dz > r2) {
            continue;
        }
        if (count >= capacity) {
            return -1;
        }
        out[count++] = entity;
    }
    return count;
}

inline bool ContainsWallEdge(void** items, int count, void* entity)
{
    for (int i = 0; i < count; ++i) {
        if (items[i] == entity) {
            return true;
        }
    }
    return false;
}

// The model is one-sided. Check whether this exact position already has a copy rotated 180 degrees around the
// vertical axis. If not, AddOppositeWallEdge creates one through the game's own runtime-entity entry.
inline bool HasOppositeWallEdge(void* source)
{
    if (!source || !g::BasicEntity_typeList.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_left.Resolved()) {
        return true;
    }
    const g::Vec3 p = g::Entity_origin(source);
    const g::Vec3 left = g::Entity_left(source);
    void* list = g::BasicEntity_typeList.Address();
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = head ? reinterpret_cast<g::GameNode*>(head->next) : nullptr;
    for (int guard = 0; node && node != head && guard < 8192; ++guard) {
        g::GameNode* next = reinterpret_cast<g::GameNode*>(node->next);
        void* candidate = node->owner;
        node = next;
        if (!candidate || candidate == source || !IsWallEdgeTemplate(candidate)) {
            continue;
        }
        const g::Vec3 q = g::Entity_origin(candidate);
        const float dx = q.x - p.x;
        const float dy = q.y - p.y;
        const float dz = q.z - p.z;
        if (dx * dx + dy * dy + dz * dz > 0.05f * 0.05f) {
            continue;
        }
        const g::Vec3 other = g::Entity_left(candidate);
        if (other.x * left.x + other.y * left.y + other.z * left.z < -0.75f) {
            return true;
        }
    }
    return false;
}

inline bool AddOppositeWallEdge(void* source)
{
    if (!source || !g::g_pGameServer.Resolved() || !g::GameServer_CreateRuntimeEntity.Resolved() ||
        !g::Entity_Init.Resolved() || !g::Entity_SetTransform.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_left.Resolved() || !g::Entity_up.Resolved() || !g::Entity_forward.Resolved() ||
        FindWallEdgeMirrorPairByCopy(source)) {
        return false;
    }
    WallEdgeMirrorPair* existingPair = FindWallEdgeMirrorPairByOriginal(source);
    if (!existingPair && g_wallEdgeMirrorPairCount >= kMaxWallEdgeMirrorPairs) {
        return false;
    }
    void* server = *g::g_pGameServer;
    const char* name = g::TemplateName(source);
    if (!server || !name) {
        return false;
    }
    void* entity = g::GameServer_CreateRuntimeEntity(server, name, nullptr);
    if (!entity) {
        return false;
    }
    g::Entity_Init(entity);
    const g::Vec3 origin = g::Entity_origin(source);
    const g::Vec3 left = g::Entity_left(source);
    const g::Vec3 up = g::Entity_up(source);
    const g::Vec3 forward = g::Entity_forward(source);
    const float scale = g::Entity_scale.Resolved() ? g::Entity_scale(source) : 1.0f;
    g::Matrix3 rotation{};
    // SetTransform reads the basis vectors from the matrix columns.
    rotation.m[0] = -left.x;
    rotation.m[3] = -left.y;
    rotation.m[6] = -left.z;
    rotation.m[1] = up.x;
    rotation.m[4] = up.y;
    rotation.m[7] = up.z;
    rotation.m[2] = -forward.x;
    rotation.m[5] = -forward.y;
    rotation.m[8] = -forward.z;
    g::Entity_SetTransform(entity, &origin, &rotation, scale);
    return RegisterWallEdgeMirrorPair(source, entity);
}

inline void MirrorNewWallEdges(void* sourceWall, const g::Vec3& hitPosition, void** before, int beforeCount,
                               int* newCount, int* mirroredCount, int* pairedCount)
{
    if (beforeCount < 0 || !g::GameServer_CreateRuntimeEntity.Resolved()) {
        return;
    }
    void* after[kMaxWallEdgeSnapshot] = {};
    const int afterCount = CollectWallEdgesNear(hitPosition, kWallEdgeMirrorSearchRadius, after, kMaxWallEdgeSnapshot);
    if (afterCount < 0) {
        return;
    }
    for (int i = 0; i < afterCount; ++i) {
        void* edge = after[i];
        if (ContainsWallEdge(before, beforeCount, edge)) {
            continue;
        }
        if (FindWallEdgeMirrorPairByCopy(edge)) {
            continue;
        }
        RememberWallEdgeSource(edge, sourceWall);
        ++*newCount;
        if (HasOppositeWallEdge(edge)) {
            ++*pairedCount;
            continue;
        }
        if (AddOppositeWallEdge(edge)) {
            ++*mirroredCount;
        }
    }
}

// Every wall hit that can spawn WallBrokenEdge pieces uses this wrapper so any new piece gets its opposite-facing copy.
inline bool BreakWallAndMirrorEdges(void* wall, const g::Vec3& hitPosition, const g::Vec3& fromPosition,
                                    const g::Vec3& fromDirection, unsigned char* breachDamage, int* newCount,
                                    int* mirroredCount, int* pairedCount)
{
    void* edgesBefore[kMaxWallEdgeSnapshot] = {};
    const int edgesBeforeCount =
        CollectWallEdgesNear(hitPosition, kWallEdgeMirrorSearchRadius, edgesBefore, kMaxWallEdgeSnapshot);
    if (!BreakWallOnly(wall, hitPosition, fromPosition, fromDirection, breachDamage)) {
        return false;
    }
    MirrorNewWallEdges(wall, hitPosition, edgesBefore, edgesBeforeCount, newCount, mirroredCount, pairedCount);
    return true;
}

constexpr int kMaxWallDebrisTargets = 256;
constexpr float kWallEdgeLeafTolerance = 0.08f;

// A wall-edge cap is current while the wall's own tree still has an endpoint at its break point. The break point is the
// cap's origin moved back by half the wall width along the cap's local +X (the direction native code offsets the cap
// into the hole). This uses real wall geometry rather than a ray or a distance guess.
inline bool WallTreeHasEndpointNear(const g::WallNode* node, int depth, const g::Vec3& origin, const g::Vec3& left,
                                    const g::Vec3& forward, float scale, float targetX, float targetZ,
                                    float tolerance2)
{
    if (!node || depth > 512) {
        return false;
    }
    int childCount = node->numChildren;
    if (childCount < 0) {
        childCount = 0;
    }
    if (childCount > 5) {
        childCount = 5;
    }
    // A wall tree can be rooted at one endpoint: that root has one child, not a parent. Both leaf endpoints and
    // single-child root endpoints are real wall ends/cut boundaries.
    const bool endpoint = (depth == 0) ? (childCount <= 1) : (childCount == 0);
    if (endpoint) {
        const float worldX = origin.x + (left.x * node->p.x + forward.x * node->p.z) * scale;
        const float worldZ = origin.z + (left.z * node->p.x + forward.z * node->p.z) * scale;
        const float dx = worldX - targetX;
        const float dz = worldZ - targetZ;
        if (dx * dx + dz * dz <= tolerance2) {
            return true;
        }
    }
    for (int i = 0; i < childCount; ++i) {
        if (WallTreeHasEndpointNear(node->children[i], depth + 1, origin, left, forward, scale, targetX, targetZ,
                                    tolerance2)) {
            return true;
        }
    }
    return false;
}

inline bool WallDebrisStillAtEndpoint(void* debris, void* sourceWall, float wallWidth)
{
    if (!g::Wall_tree.Resolved() || !g::Entity_origin.Resolved() || !g::Entity_left.Resolved() ||
        !g::Entity_forward.Resolved()) {
        return true;
    }
    void* tree = g::Wall_tree(sourceWall);
    if (!tree) {
        return false;
    }
    const g::WallNodeList* roots = reinterpret_cast<const g::WallNodeList*>(tree);
    if (!roots->roots || roots->count <= 0) {
        return false;
    }
    const g::Vec3 debrisOrigin = g::Entity_origin(debris);
    const g::Vec3 debrisLeft = g::Entity_left(debris);
    const float leftLength = std::sqrt(debrisLeft.x * debrisLeft.x + debrisLeft.z * debrisLeft.z);
    if (leftLength <= 0.0001f) {
        return true;
    }
    const float halfWidth = wallWidth * 0.5f;
    const float targetX = debrisOrigin.x - debrisLeft.x / leftLength * halfWidth;
    const float targetZ = debrisOrigin.z - debrisLeft.z / leftLength * halfWidth;
    const g::Vec3 origin = g::Entity_origin(sourceWall);
    const g::Vec3 left = g::Entity_left(sourceWall);
    const g::Vec3 forward = g::Entity_forward(sourceWall);
    float scale = g::Entity_scale.Resolved() ? g::Entity_scale(sourceWall) : 1.0f;
    if (!std::isfinite(scale) || scale <= 0.0001f) {
        scale = 1.0f;
    }
    const float tolerance2 = kWallEdgeLeafTolerance * kWallEdgeLeafTolerance;
    const int rootCount = std::min(roots->count, 512);
    for (int i = 0; i < rootCount; ++i) {
        if (WallTreeHasEndpointNear(roots->roots[i], 0, origin, left, forward, scale, targetX, targetZ, tolerance2)) {
            return true;
        }
    }
    return false;
}

constexpr float kWallBreakCapSearchMargin = 0.15f;

inline bool HasWallEdgeCapNear(const g::Vec3& capOrigin, const g::Vec3& localX)
{
    if (!g::BasicEntity_typeList.Resolved() || !g::Entity_origin.Resolved() || !g::Entity_left.Resolved()) {
        return true;
    }
    const float radius2 = 0.08f * 0.08f;
    void* list = g::BasicEntity_typeList.Address();
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = head ? reinterpret_cast<g::GameNode*>(head->next) : nullptr;
    for (int guard = 0; node && node != head && guard < 8192; ++guard) {
        g::GameNode* next = reinterpret_cast<g::GameNode*>(node->next);
        void* entity = node->owner;
        node = next;
        if (!entity || !IsWallEdgeTemplate(entity)) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(entity);
        const float dx = p.x - capOrigin.x;
        const float dy = p.y - capOrigin.y;
        const float dz = p.z - capOrigin.z;
        if (dx * dx + dy * dy + dz * dz > radius2) {
            continue;
        }
        const g::Vec3 left = g::Entity_left(entity);
        if (left.x * localX.x + left.y * localX.y + left.z * localX.z > 0.75f) {
            return true;
        }
    }
    return false;
}

inline void* CreateWallEdgeCap(void* wall, const g::Vec3& capOrigin, const g::Vec3& localX, const g::Vec3& up)
{
    if (!g::g_pGameServer.Resolved() || !g::GameServer_CreateRuntimeEntity.Resolved() ||
        !g::Entity_Init.Resolved() || !g::Entity_SetTransform.Resolved() || !g::Entity_forward.Resolved()) {
        return nullptr;
    }
    const char* name = g::WallBreakTemplateName(wall);
    void* server = *g::g_pGameServer;
    if (!server || !name) {
        return nullptr;
    }
    // Match the native cap basis: local X is the break direction into the hole, local Y is up, local Z = X x Y.
    g::Vec3 forward{localX.y * up.z - localX.z * up.y, localX.z * up.x - localX.x * up.z,
                    localX.x * up.y - localX.y * up.x};
    const float forwardLength = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (forwardLength <= 0.0001f) {
        return nullptr;
    }
    forward.x /= forwardLength;
    forward.y = 0.0f;
    forward.z /= forwardLength;
    void* entity = g::GameServer_CreateRuntimeEntity(server, name, nullptr);
    if (!entity) {
        return nullptr;
    }
    g::Entity_Init(entity);
    float scale = g::Entity_scale.Resolved() ? g::Entity_scale(entity) : 1.0f;
    if (!std::isfinite(scale) || scale <= 0.0001f) {
        scale = 1.0f;
    }
    g::Matrix3 rotation{};
    rotation.m[0] = localX.x;
    rotation.m[3] = localX.y;
    rotation.m[6] = localX.z;
    rotation.m[1] = up.x;
    rotation.m[4] = up.y;
    rotation.m[7] = up.z;
    rotation.m[2] = forward.x;
    rotation.m[5] = forward.y;
    rotation.m[8] = forward.z;
    g::Entity_SetTransform(entity, &capOrigin, &rotation, scale);
    RememberWallEdgeSource(entity, wall);
    return entity;
}

struct WallBreakCapContext {
    void* wall = nullptr;
    g::Vec3 origin{};
    g::Vec3 left{};
    g::Vec3 forward{};
    g::Vec3 up{};
    g::Vec3 center{};
    float scale = 1.0f;
    float halfWidth = 0.0f;
    float maxDistance2 = 0.0f;
};

inline int EnsureWallTreeBreakCaps(const g::WallNode* node, int depth, const WallBreakCapContext& ctx)
{
    if (!node || depth > 512) {
        return 0;
    }
    int childCount = node->numChildren;
    if (childCount < 0) {
        childCount = 0;
    }
    if (childCount > 5) {
        childCount = 5;
    }
    // An endpoint is a leaf (parent, no children), or a root with one child (the root itself is one end of the
    // polyline). A root with no children has no usable direction and cannot be extended.
    const g::WallNode* interior = nullptr;
    if (depth == 0) {
        if (childCount == 1) {
            interior = node->children[0];
        }
    } else if (childCount == 0) {
        interior = node->parent;
    }
    int created = 0;
    if (interior) {
        const float endpointX = ctx.origin.x + (ctx.left.x * node->p.x + ctx.forward.x * node->p.z) * ctx.scale;
        const float endpointZ = ctx.origin.z + (ctx.left.z * node->p.x + ctx.forward.z * node->p.z) * ctx.scale;
        const float dx = endpointX - ctx.center.x;
        const float dz = endpointZ - ctx.center.z;
        if (dx * dx + dz * dz <= ctx.maxDistance2) {
            const float localDx = node->p.x - interior->p.x;
            const float localDz = node->p.z - interior->p.z;
            g::Vec3 localX{ctx.left.x * localDx + ctx.forward.x * localDz, 0.0f,
                           ctx.left.z * localDx + ctx.forward.z * localDz};
            const float length = std::sqrt(localX.x * localX.x + localX.z * localX.z);
            if (length > 0.0001f) {
                localX.x /= length;
                localX.z /= length;
                const float toCenterX = ctx.center.x - endpointX;
                const float toCenterZ = ctx.center.z - endpointZ;
                const float toCenterLength = std::sqrt(toCenterX * toCenterX + toCenterZ * toCenterZ);
                if (toCenterLength <= 0.0001f ||
                    (localX.x * toCenterX + localX.z * toCenterZ) / toCenterLength >= 0.35f) {
                    const g::Vec3 capOrigin{endpointX + localX.x * ctx.halfWidth, ctx.origin.y,
                                            endpointZ + localX.z * ctx.halfWidth};
                    if (!HasWallEdgeCapNear(capOrigin, localX)) {
                        void* cap = CreateWallEdgeCap(ctx.wall, capOrigin, localX, ctx.up);
                        if (cap) {
                            if (!HasOppositeWallEdge(cap)) {
                                AddOppositeWallEdge(cap);
                            }
                            ++created;
                        }
                    }
                }
            }
        }
    }
    for (int i = 0; i < childCount; ++i) {
        created += EnsureWallTreeBreakCaps(node->children[i], depth + 1, ctx);
    }
    return created;
}

inline int EnsureWallBreakEdges(void* wall, const g::Vec3& breachCenter, float breachRadius)
{
    if (!wall || !IsWallEntity(wall) || !g::Wall_tree.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_left.Resolved() || !g::Entity_forward.Resolved() || !g::Entity_pTemplate.Resolved()) {
        return 0;
    }
    void* tree = g::Wall_tree(wall);
    if (!tree) {
        return 0;
    }
    const g::WallNodeList* roots = reinterpret_cast<const g::WallNodeList*>(tree);
    if (!roots->roots || roots->count <= 0) {
        return 0;
    }
    void* wallTemplate = g::Entity_pTemplate(wall);
    if (!wallTemplate || !g::WallBreakTemplateName(wall)) {
        return 0;
    }
    const float wallWidth = g::WallTemplate_width.Resolved()
                                ? g::WallTemplate_width(wallTemplate)
                                : dk2ml::At<float>(wallTemplate, 0x100);
    if (!std::isfinite(wallWidth) || wallWidth <= 0.0001f) {
        return 0;
    }
    WallBreakCapContext ctx;
    ctx.wall = wall;
    ctx.origin = g::Entity_origin(wall);
    ctx.left = g::Entity_left(wall);
    ctx.forward = g::Entity_forward(wall);
    ctx.up = g::Entity_up.Resolved() ? g::Entity_up(wall) : g::Vec3{0.0f, 1.0f, 0.0f};
    ctx.center = breachCenter;
    ctx.scale = g::Entity_scale.Resolved() ? g::Entity_scale(wall) : 1.0f;
    if (!std::isfinite(ctx.scale) || ctx.scale <= 0.0001f) {
        ctx.scale = 1.0f;
    }
    ctx.halfWidth = wallWidth * 0.5f;
    const float reach = breachRadius + kWallBreakCapSearchMargin;
    ctx.maxDistance2 = reach * reach;
    int created = 0;
    const int rootCount = std::min(roots->count, 512);
    for (int i = 0; i < rootCount; ++i) {
        created += EnsureWallTreeBreakCaps(roots->roots[i], 0, ctx);
    }
    return created;
}

inline bool AddWallDebrisTarget(void* entity, void** targets, int* targetCount)
{
    if (!entity) {
        return false;
    }
    for (int i = 0; i < *targetCount; ++i) {
        if (targets[i] == entity) {
            return true;
        }
    }
    if (*targetCount >= kMaxWallDebrisTargets) {
        return false;
    }
    targets[(*targetCount)++] = entity;
    return true;
}

inline bool IsCleanupWallTarget(void* wall, void** wallTargets, int wallTargetCount)
{
    if (!wall) {
        return false;
    }
    for (int i = 0; i < wallTargetCount; ++i) {
        if (wallTargets[i] == wall) {
            return true;
        }
    }
    return false;
}

inline void CleanupUnsupportedWallDebris(const unsigned char* damage, const g::Vec3& breachCenter, float breachRadius,
                                         void** wallTargets, int wallTargetCount, int* checked, int* unsupported,
                                         int* damaged)
{
    *checked = 0;
    *unsupported = 0;
    *damaged = 0;
    if (!g_config || !g_config->breakAction || !g::BasicEntity_typeList.Resolved() ||
        !g::Entity_origin.Resolved() || !g::Entity_createdAfterLoadTime.Resolved() ||
        !g::EntityTakeDamage.Resolved() || !damage) {
        return;
    }
    for (int i = 0; i < g_wallEdgeMirrorPairCount; ++i) {
        g_wallEdgeMirrorPairs[i].originalSeen = false;
        g_wallEdgeMirrorPairs[i].copySeen = false;
    }
    for (int i = 0; i < g_wallEdgeSourceCount; ++i) {
        g_wallEdgeSources[i].used = false;
    }
    const float breachRadius2 = breachRadius * breachRadius;
    void* targets[kMaxWallDebrisTargets] = {};
    int targetCount = 0;
    void* list = g::BasicEntity_typeList.Address();
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = head ? reinterpret_cast<g::GameNode*>(head->next) : nullptr;
    for (int guard = 0; node && node != head && guard < 8192; ++guard) {
        g::GameNode* next = reinterpret_cast<g::GameNode*>(node->next);
        void* entity = node->owner;
        node = next;
        if (!entity || !IsRuntimeWallEdge(entity)) {
            continue;
        }
        ++*checked;
        if (WallEdgeSource* source = FindWallEdgeSource(entity)) {
            source->used = true;
        }
        if (WallEdgeMirrorPair* copyPair = FindWallEdgeMirrorPairByCopy(entity)) {
            // The copy exists only to show the back face; its original owns the cleanup decision.
            copyPair->copySeen = true;
            continue;
        }
        WallEdgeMirrorPair* originalPair = FindWallEdgeMirrorPairByOriginal(entity);
        if (originalPair) {
            originalPair->originalSeen = true;
        }
        // Only pieces inside this breach are candidates for cleanup. A cap at the opposite, still-valid boundary can
        // have an origin just outside the new breach circle; it must not be touched merely because the hole reached
        // closer to it. Horizontal distance is used because the hit position is at chest height while the piece origin
        // is at floor height.
        const g::Vec3 piecePosition = g::Entity_origin(entity);
        const float pieceDx = piecePosition.x - breachCenter.x;
        const float pieceDz = piecePosition.z - breachCenter.z;
        const bool inBreach = pieceDx * pieceDx + pieceDz * pieceDz <= breachRadius2;
        if (!inBreach) {
            continue;
        }
        WallEdgeSource* source = FindWallEdgeSource(entity);
        if (!source || !source->wall ||
            !IsCleanupWallTarget(source->wall, wallTargets, wallTargetCount)) {
            continue;
        }
        bool stillAtCurrentLeaf = true;
        if (!IsWallEntity(source->wall)) {
            stillAtCurrentLeaf = false;
        } else {
            void* wallTemplate = g::Entity_pTemplate.Resolved() ? g::Entity_pTemplate(source->wall) : nullptr;
            if (!wallTemplate) {
                // Preserve when the wall geometry cannot be inspected.
                continue;
            }
            const float wallWidth = g::WallTemplate_width.Resolved()
                                        ? g::WallTemplate_width(wallTemplate)
                                        : dk2ml::At<float>(wallTemplate, 0x100);
            if (!std::isfinite(wallWidth) || wallWidth <= 0.0001f) {
                continue;
            }
            stillAtCurrentLeaf = WallDebrisStillAtEndpoint(entity, source->wall, wallWidth);
        }
        if (stillAtCurrentLeaf) {
            continue;
        }
        ++*unsupported;
        if (AddWallDebrisTarget(entity, targets, &targetCount) && originalPair && originalPair->copy) {
            // The visible back-face copy belongs to this original and must leave with it.
            AddWallDebrisTarget(originalPair->copy, targets, &targetCount);
        }
    }
    int keptPairs = 0;
    for (int i = 0; i < g_wallEdgeMirrorPairCount; ++i) {
        WallEdgeMirrorPair& pair = g_wallEdgeMirrorPairs[i];
        bool keep = pair.copySeen && pair.originalSeen;
        if (pair.copySeen && !pair.originalSeen) {
            // The original is gone (for example destroyed by the game). Do not leave an orphaned back-face copy.
            if (AddWallDebrisTarget(pair.copy, targets, &targetCount)) {
                ++*unsupported;
                keep = false;
            } else {
                // The target list is full; keep the pair so the next cleanup can retry instead of orphaning the copy.
                keep = true;
            }
        }
        if (keep && keptPairs != i) {
            g_wallEdgeMirrorPairs[keptPairs] = pair;
        }
        if (keep) {
            ++keptPairs;
        }
    }
    g_wallEdgeMirrorPairCount = keptPairs;
    int keptSources = 0;
    for (int i = 0; i < g_wallEdgeSourceCount; ++i) {
        if (!g_wallEdgeSources[i].used) {
            continue;
        }
        if (keptSources != i) {
            g_wallEdgeSources[keptSources] = g_wallEdgeSources[i];
        }
        ++keptSources;
    }
    g_wallEdgeSourceCount = keptSources;
    for (int i = 0; i < targetCount; ++i) {
        g::EntityTakeDamage(targets[i], damage);
        ++*damaged;
    }
}

inline void RemoveWallBreachRegionsNear(const g::Vec3& center, float radius)
{
    const float r2 = radius * radius;
    int kept = 0;
    for (int i = 0; i < g_wallBreachCount; ++i) {
        const g::Vec3 d{g_wallBreach[i].center.x - center.x, g_wallBreach[i].center.y - center.y,
                        g_wallBreach[i].center.z - center.z};
        if (d.x * d.x + d.y * d.y + d.z * d.z <= r2) {
            continue;
        }
        if (kept != i) {
            g_wallBreach[kept] = g_wallBreach[i];
        }
        ++kept;
    }
    g_wallBreachCount = kept;
}

inline void TriggerWallBreachBurst(const WallBreachRegion& fired, void* collisionWorld,
                                   const g::RaycastParams& rayParams)
{
    if (!g_config || !fired.entity) {
        return;
    }
    const float blastRadius = static_cast<float>(std::max(5, std::min(500, g_config->wallBreachRadiusCm))) * 0.01f;
    const float regionRadius =
        static_cast<float>(std::max(5, std::min(500, g_config->wallBreachRegionCm))) * 0.01f;
    void* targets[64] = {};
    int targetCount = 0;
    if (IsWallEntity(fired.entity)) {
        targets[targetCount++] = fired.entity;
    }
    // The triggering wall is always included. Adjacent wall entities are selected by their origin distance; the
    // native Wall_Server damage then decides and cuts the actual hole around the supplied hit point.
    if (g::Wall_typeList.Resolved() && g::Entity_origin.Resolved()) {
        void* list = g::Wall_typeList.Address();
        g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
        g::GameNode* node = head ? reinterpret_cast<g::GameNode*>(head->next) : nullptr;
        for (int guard = 0; node && node != head && guard < 8192 && targetCount < 64; ++guard) {
            void* wall = node->owner;
            node = reinterpret_cast<g::GameNode*>(node->next);
            if (!wall || wall == fired.entity) {
                continue;
            }
            bool duplicate = false;
            for (int i = 0; i < targetCount; ++i) {
                duplicate = duplicate || targets[i] == wall;
            }
            if (duplicate) {
                continue;
            }
            const g::Vec3 p = g::Entity_origin(wall);
            const float dx = p.x - fired.center.x;
            const float dy = p.y - fired.center.y;
            const float dz = p.z - fired.center.z;
            if (dx * dx + dy * dy + dz * dz <= blastRadius * blastRadius) {
                targets[targetCount++] = wall;
            }
        }
    }
    int applied = 0;
    int filledWallEdges = 0;
    unsigned char triggerWallDamage[104] = {};
    bool triggerWallDamaged = false;
    int newWallEdges = 0;
    int mirroredWallEdges = 0;
    int pairedWallEdges = 0;
    for (int i = 0; i < targetCount; ++i) {
        void* wall = targets[i];
        if (!IsWallEntity(wall)) {
            continue;
        }
        g::Vec3 hitPos = fired.center;
        g::Vec3 fromDir = fired.normal;
        if (wall != fired.entity) {
            const g::Vec3 p = g::Entity_origin(wall);
            hitPos = p;
            g::Vec3 d{fired.center.x - p.x, fired.center.y - p.y, fired.center.z - p.z};
            const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (len > 0.001f) {
                fromDir = g::Vec3{d.x / len, d.y / len, d.z / len};
            }
        }
        const bool triggerWall = wall == fired.entity;
        if (BreakWallAndMirrorEdges(wall, hitPos, fired.center, fromDir, triggerWall ? triggerWallDamage : nullptr,
                                    &newWallEdges, &mirroredWallEdges, &pairedWallEdges)) {
            if (triggerWall) {
                triggerWallDamaged = true;
            }
            filledWallEdges += EnsureWallBreakEdges(wall, hitPos, blastRadius);
            ++applied;
        }
    }
    int debrisChecked = 0;
    int debrisUnsupported = 0;
    int debrisDamaged = 0;
    if (triggerWallDamaged) {
        CleanupUnsupportedWallDebris(triggerWallDamage, fired.center, blastRadius, targets, targetCount,
                                     &debrisChecked, &debrisUnsupported, &debrisDamaged);
    }
    RemoveWallBreachRegionsNear(fired.center, blastRadius + regionRadius);
    const long burst = g_wallBreachBursts.fetch_add(1);
    if (g_api && burst < 16) {
        const char* name = g::TemplateName(fired.entity);
        g_api->Log("wall breach burst: %s at (%.2f, %.2f, %.2f), search %.2f m, %d wall(s), damage %d type %d force %d radius %.2f m, isWall %d wallFn %d entityFn %d radiusFn %d",
                   name ? name : "?", fired.center.x, fired.center.y, fired.center.z, blastRadius, applied,
                   g_config->wallBreakDamage, g_config->wallBreakType, g_config->wallBreakForce,
                   static_cast<float>(g_config->wallBreakRadiusCm) * 0.01f,
                   IsWallEntity(fired.entity) ? 1 : 0, g::WallTakeDamage.Resolved() ? 1 : 0,
                   g::EntityTakeDamage.Resolved() ? 1 : 0, g::Damage_radius.Resolved() ? 1 : 0);
        g_api->Log("wall edge mirror: %d new, %d mirrored, %d already paired, createFn %d initFn %d transformFn %d",
                   newWallEdges, mirroredWallEdges, pairedWallEdges,
                   g::GameServer_CreateRuntimeEntity.Resolved() ? 1 : 0, g::Entity_Init.Resolved() ? 1 : 0,
                   g::Entity_SetTransform.Resolved() ? 1 : 0);
        g_api->Log("wall edge fill: %d missing cap(s) added, breakNameFn %d",
                   filledWallEdges, g::WallTemplate_breakTemplate.Resolved() ? 1 : 0);
        g_api->Log("wall debris support: %d runtime checked, %d unsupported, %d blast-hit, world %d rayFn %d afterLoadFn %d leftFn %d",
                   debrisChecked, debrisUnsupported, debrisDamaged, collisionWorld ? 1 : 0,
                   g::Raycast.Resolved() ? 1 : 0, g::Entity_createdAfterLoadTime.Resolved() ? 1 : 0,
                   g::Entity_left.Resolved() ? 1 : 0);
    }
}

inline bool RecordWallBreachHit(void* entity, const g::Vec3& point, g::Vec3 hitNormal, int caliber, int threshold,
                                const char* surfaceName, void* collisionWorld, const g::RaycastParams& rayParams)
{
    if (!g_config || !entity || threshold <= 0) {
        return false;
    }
    const float regionRadius =
        static_cast<float>(std::max(5, std::min(500, g_config->wallBreachRegionCm))) * 0.01f;
    const float r2 = regionRadius * regionRadius;
    const float nl = std::sqrt(hitNormal.x * hitNormal.x + hitNormal.y * hitNormal.y + hitNormal.z * hitNormal.z);
    if (nl > 0.0001f) {
        hitNormal.x /= nl;
        hitNormal.y /= nl;
        hitNormal.z /= nl;
    }
    int best = -1;
    float bestD2 = r2;
    for (int i = 0; i < g_wallBreachCount; ++i) {
        WallBreachRegion& candidate = g_wallBreach[i];
        if (candidate.entity != entity) {
            continue;
        }
        const g::Vec3 d{point.x - candidate.center.x, point.y - candidate.center.y, point.z - candidate.center.z};
        // Compare along the wall plane so bullets entering from either face still populate the same region.
        const float along = d.x * candidate.normal.x + d.y * candidate.normal.y + d.z * candidate.normal.z;
        const g::Vec3 tangent{d.x - candidate.normal.x * along, d.y - candidate.normal.y * along,
                              d.z - candidate.normal.z * along};
        const float d2 = tangent.x * tangent.x + tangent.y * tangent.y + tangent.z * tangent.z;
        if (d2 <= bestD2) {
            best = i;
            bestD2 = d2;
        }
    }
    if (best < 0) {
        if (g_wallBreachCount < MAX_WALL_BREACH_REGIONS) {
            best = g_wallBreachCount++;
        } else {
            best = 0;
            for (int i = 1; i < g_wallBreachCount; ++i) {
                if (g_wallBreach[i].lastHitMs < g_wallBreach[best].lastHitMs) {
                    best = i;
                }
            }
            g_wallBreach[best] = WallBreachRegion{};
        }
        g_wallBreach[best].entity = entity;
        g_wallBreach[best].entityId = g::Entity_id.Resolved() ? g::Entity_id(entity) : 0;
        g_wallBreach[best].caliber = caliber;
        g_wallBreach[best].center = point;
        g_wallBreach[best].normal = hitNormal;
        g_wallBreach[best].hits = 1;
        g_wallBreach[best].progress = 1.0f / static_cast<float>(threshold);
    } else {
        WallBreachRegion& rec = g_wallBreach[best];
        const float oldHits = static_cast<float>(rec.hits);
        rec.center.x = (rec.center.x * oldHits + point.x) / (oldHits + 1.0f);
        rec.center.y = (rec.center.y * oldHits + point.y) / (oldHits + 1.0f);
        rec.center.z = (rec.center.z * oldHits + point.z) / (oldHits + 1.0f);
        rec.hits++;
        rec.progress += 1.0f / static_cast<float>(threshold);
        rec.caliber = caliber;
    }
    g_wallBreach[best].lastHitMs = GetTickCount64();
    if (g_wallBreach[best].progress + 0.00001f < 1.0f) {
        return false;
    }
    const WallBreachRegion fired = g_wallBreach[best];
    if (g_breaks.fetch_add(1) < 12 && g_api) {
        g_api->Log("wall breach: %s weighted progress %.2f/1.00 after %d hit(s) in a %.0f cm region (last %s, threshold %d)",
                   surfaceName ? surfaceName : "?", fired.progress, fired.hits, regionRadius * 100.0f,
                   g_config->calibers[caliber].name.c_str(), threshold);
    }
    TriggerWallBreachBurst(fired, collisionWorld, rayParams);
    return true;
}

inline std::atomic<long> g_traceLog{0};

// --- penetration effects: queued while the shot is simulated, spawned on the render side once per frame ---
enum { MAX_FX = 64 };
struct FxRequest {
    int kind; // 0 wall, 1 wood, 2 metal
    bool singleBurst;
    g::Vec3 position;
    g::Matrix3 rotation;
};
inline FxRequest g_fx[MAX_FX];
inline int g_fxCount = 0;
inline std::atomic<long> g_fxSpawned{0};
inline std::atomic<long> g_fxMissing{0};
inline thread_local bool g_ownFxSpawn = false;
enum { MAX_TRACERS = 64 };
struct TracerRequest {
    void* templ;
    const char* templName;
    g::Vec3 start;
    g::Vec3 direction;
};
inline TracerRequest g_tracers[MAX_TRACERS];
inline int g_tracerCount = 0;

inline g::Vec3 Cross(const g::Vec3& a, const g::Vec3& b)
{
    return g::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// A rotation basis whose +Z is `direction`, the layout the particle spawner expects.
inline bool Orientation(const g::Vec3& direction, g::Matrix3* out)
{
    const float length = sqrtf(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (!(length > 0.001f)) {
        return false;
    }
    const g::Vec3 z{direction.x / length, direction.y / length, direction.z / length};
    const g::Vec3 up = fabsf(z.y) > 0.9f ? g::Vec3{1.0f, 0.0f, 0.0f} : g::Vec3{0.0f, 1.0f, 0.0f};
    g::Vec3 x = Cross(up, z);
    const float xl = sqrtf(x.x * x.x + x.y * x.y + x.z * x.z);
    if (!(xl > 0.001f)) {
        return false;
    }
    x.x /= xl;
    x.y /= xl;
    x.z /= xl;
    const g::Vec3 y = Cross(z, x);
    out->m[0] = x.x;
    out->m[1] = y.x;
    out->m[2] = z.x;
    out->m[3] = x.y;
    out->m[4] = y.y;
    out->m[5] = z.y;
    out->m[6] = x.z;
    out->m[7] = y.z;
    out->m[8] = z.z;
    return true;
}

inline void PushFx(int material, const g::Vec3& position, const g::Vec3& direction, bool singleBurst = false)
{
    if (!g_config || !g_config->effects || g_fxCount >= MAX_FX) {
        return;
    }
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        return;
    }
    if (material == cfg::MAT_GLASS) {
        return; // glass is currently a reserved, no-effects material
    }
    FxRequest request{};
    // Thick metal and armor steel share the thin-metal spark effect instead of falling back to Hit_Wall.
    const bool sparkMetal = material == cfg::MAT_METAL || material == cfg::MAT_THICKMETAL ||
                            material == cfg::MAT_ARMORSTEEL;
    request.kind = material == cfg::MAT_WOOD ? 1 : (sparkMetal ? 2 : 0);
    request.singleBurst = singleBurst;
    request.position = position;
    if (!Orientation(direction, &request.rotation)) {
        return;
    }
    g_fx[g_fxCount++] = request;
}

inline void PushTracer(void* templ, const char* templName, const g::Vec3& start, const g::Vec3& direction)
{
    if (!templ || g_tracerCount >= MAX_TRACERS) {
        return;
    }
    g_tracers[g_tracerCount++] = TracerRequest{templ, templName, start, direction};
}

struct RawParticleSystemId {
    uint16_t idx;
    uint16_t generation;
};

inline bool SpawnNativeTracer(void* renderer, void* templ, const g::Vec3& start, const g::Vec3& direction)
{
    if (!renderer || !templ || !g::CreateParticles.Resolved() || !g::SetTracersTransform.Resolved() ||
        !g::GameRenderer_particlesPool.Resolved()) {
        return false;
    }
    RawParticleSystemId id{};
    g::CreateParticles(renderer, &id, templ); // hidden ParticleSystemId return slot in RDX, template in R8
    const int poolOffset = g::GameRenderer_particlesPool.Offset();
    void** pool = dk2ml::At<void**>(renderer, poolOffset + 8);
    if (!pool) {
        return false;
    }
    void* particle = pool[id.idx];
    if (!particle || dk2ml::At<uint16_t>(particle, 0xD8) != id.generation) {
        return false;
    }
    // The second Vector3 is a direction (normalized inside SetTracersTransform), not an end point.
    g::SetTracersTransform(particle, start, direction);
    return true;
}

// Called from DK2ML_EVENT_FRAME: spawns what the simulation queued, with the game's own hit particles.
inline void SpawnPendingFx()
{
    if (g_fxCount <= 0 && g_tracerCount <= 0) {
        return;
    }
    const int count = g_fxCount;
    g_fxCount = 0;
    const int tracerCount = g_tracerCount;
    g_tracerCount = 0;
    if (!g_config || !g_config->effects) {
        return;
    }
    void* renderer = g::g_pRenderer.Resolved() ? *g::g_pRenderer : nullptr;
    if (tracerCount > 0 && renderer && g_config->ricochetTracer && g::CreateParticles.Resolved() &&
        g::SetTracersTransform.Resolved() && g::GameRenderer_particlesPool.Resolved()) {
        for (int i = 0; i < tracerCount; ++i) {
            const TracerRequest& tracer = g_tracers[i];
            if (tracer.templ) {
                if (SpawnNativeTracer(renderer, tracer.templ, tracer.start, tracer.direction)) {
                    ReplayRecordTracer(tracer.templName, tracer.start, tracer.direction);
                }
            }
        }
    }
    if (count <= 0) {
        return;
    }
    if (!g::ParticleTemplate.Resolved() || !g::SpawnParticles.Resolved() || !g::g_pRenderer.Resolved() ||
        !g::g_pObjectLibrary.Resolved()) {
        return;
    }
    void* library = *g::g_pObjectLibrary;
    if (!renderer || !library) {
        return;
    }

    static void* templates[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    static bool checked[6] = {false, false, false, false, false, false};
    static void* loadedFrom = nullptr;
    static const char* names[6] = {"Hit_Wall", "Hit_Wood", "Hit_Metal",
                                   "FHB_ImpactWall", "FHB_ImpactWood", "FHB_ImpactMetal"};
    if (loadedFrom != library) {
        loadedFrom = library;
        for (int i = 0; i < 6; ++i) {
            templates[i] = nullptr;
            checked[i] = false;
        }
    }

    for (int i = 0; i < count; ++i) {
        const FxRequest& request = g_fx[i];
        int kind = request.kind;
        if (kind < 0 || kind > 2) {
            continue;
        }
        if (request.singleBurst) {
            const int singleIndex = kind + 3;
            if (!checked[singleIndex]) {
                templates[singleIndex] = g::ParticleTemplate(library, names[singleIndex]);
                checked[singleIndex] = true;
                if (!templates[singleIndex] && g_fxMissing.fetch_add(1) < 3) {
                    g_api->Log("particle template unavailable: %s (falling back to native Hit_*)", names[singleIndex]);
                }
            }
            if (templates[singleIndex]) {
                kind = singleIndex;
            }
        }
        if (!checked[kind]) {
            templates[kind] = g::ParticleTemplate(library, names[kind]);
            checked[kind] = true;
            if (!templates[kind] && g_fxMissing.fetch_add(1) < 3) {
                g_api->Log("particle template unavailable: %s (will also be tried after a map load)", names[kind]);
            }
        }
        if (!templates[kind]) {
            continue;
        }
        g_ownFxSpawn = true;
        g::SpawnParticles(renderer, templates[kind], request.position, &request.rotation);
        g_ownFxSpawn = false;
        g_fxSpawned.fetch_add(1);
        ReplayRecordFx(static_cast<uint8_t>(kind), request.position, request.rotation);
    }
}

inline bool ReplaySpawnFx(uint8_t templateKind, const g::Vec3& position, const g::Matrix3& rotation)
{
    static const char* const names[6] = {"Hit_Wall", "Hit_Wood", "Hit_Metal",
                                         "FHB_ImpactWall", "FHB_ImpactWood", "FHB_ImpactMetal"};
    if (templateKind >= 6 || !g::ParticleTemplate.Resolved() || !g::SpawnParticles.Resolved() ||
        !g::g_pRenderer.Resolved() || !g::g_pObjectLibrary.Resolved()) {
        return false;
    }
    void* library = *g::g_pObjectLibrary;
    void* renderer = *g::g_pRenderer;
    if (!library || !renderer) {
        return false;
    }
    static void* templates[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    static void* loadedFrom = nullptr;
    if (loadedFrom != library) {
        loadedFrom = library;
        for (void*& entry : templates) {
            entry = nullptr;
        }
    }
    if (!templates[templateKind]) {
        templates[templateKind] = g::ParticleTemplate(library, names[templateKind]);
    }
    if (!templates[templateKind]) {
        return false;
    }
    g_ownFxSpawn = true;
    g::SpawnParticles(renderer, templates[templateKind], position, &rotation);
    g_ownFxSpawn = false;
    return true;
}

inline bool ReplaySpawnTracer(const std::string& name, const g::Vec3& start, const g::Vec3& direction)
{
    if (name.empty() || !g::ParticleTemplate.Resolved() || !g::g_pRenderer.Resolved() ||
        !g::g_pObjectLibrary.Resolved()) {
        return false;
    }
    void* library = *g::g_pObjectLibrary;
    void* renderer = *g::g_pRenderer;
    if (!library || !renderer) {
        return false;
    }
    void* templ = g::ParticleTemplate(library, name.c_str());
    return templ && SpawnNativeTracer(renderer, templ, start, direction);
}

// Called from the frame event while a replay is playing. Events are emitted at their recorded mission game time.
inline void ReplayTick()
{
    if (!g_api || !dk2ml::IsReplaying(g_api)) {
        return;
    }
    if (g_replayEvents.empty()) {
        if (!g_replayEmptyLogged) {
            g_replayEmptyLogged = true;
            g_api->Log("replay: no FHB sound/FX events to play (older replay or no effects were generated)");
        }
        return;
    }
    const int32_t now = ReplayGameTimeMs();
    if (now < 0) {
        static std::atomic<long> clockLogs{0};
        if (clockLogs.fetch_add(1) < 2) {
            g_api->Log("replay: FHB sound/FX clock unavailable (GameCommon::m_gameTime)");
        }
        return;
    }
    const bool rewound = !g_replayPendingStart && now < g_replayLastMs;
    if (g_replayPendingStart || rewound) {
        g_replayCursor = 0;
        // On a skipped/restarted replay, land at the target without firing all elapsed sounds at once. A normal
        // start has a small game time, so events from the first frame are still played.
        if (rewound || now > 500) {
            while (g_replayCursor < g_replayEvents.size() && g_replayEvents[g_replayCursor].timeMs < now) {
                ++g_replayCursor;
            }
        }
        if (g_replayPendingStart) {
            g_api->Log("replay: FHB sound/FX timeline started at %d ms: %llu events (%d..%d ms), %llu skipped",
                       now, static_cast<unsigned long long>(g_replayEvents.size()), g_replayEvents.front().timeMs,
                       g_replayEvents.back().timeMs, static_cast<unsigned long long>(g_replayCursor));
            g_replayPendingStart = false;
        }
        g_replayLastMs = now;
    }
    while (g_replayCursor < g_replayEvents.size() && g_replayEvents[g_replayCursor].timeMs <= now) {
        const ReplayEvent& event = g_replayEvents[g_replayCursor++];
        bool played = false;
        if (event.type == ReplayEventFx) {
            played = ReplaySpawnFx(event.fxKind, event.position, event.rotation);
        } else if (event.type == ReplayEventTracer) {
            played = ReplaySpawnTracer(event.id, event.position, event.direction);
        } else if (event.type == ReplayEventSound) {
            PlaySoundById(event.id, event.position, event.volume, event.ignoreCamera != 0);
            played = true;
        }
        if (played) {
            g_replayPlayed.fetch_add(1);
            if (!g_replayFirstEventLogged) {
                g_replayFirstEventLogged = true;
                g_api->Log("replay: first FHB event played at %d ms (recorded at %d ms, type=%u)",
                           now, event.timeMs, static_cast<unsigned>(event.type));
            }
        }
    }
    g_replayLastMs = now;
}

// The native bullet impact effect is spawned separately from FHB's single-emitter entry burst. Suppress only native
// calls to Hit_Wall/Hit_Wood/Hit_Metal; effects created by SpawnPendingFx set g_ownFxSpawn and pass through.
inline int SpawnFxPre(DK2ML_Regs* regs, void*)
{
    if (g_ownFxSpawn || !g_config || !g_config->effects) {
        return DK2ML_CALL_ORIGINAL;
    }
    // Only hide a native hit particle when FHB has queued a replacement in this frame. This keeps replay (where the
    // plugin simulation may not rerun) from suppressing native effects and leaving nothing visible.
    if (g_fxCount <= 0) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (!g::ParticleTemplate.Resolved() || !g::g_pObjectLibrary.Resolved()) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* library = *g::g_pObjectLibrary;
    if (!library) {
        return DK2ML_CALL_ORIGINAL;
    }
    static void* cachedLibrary = nullptr;
    static void* nativeHit[3] = {nullptr, nullptr, nullptr};
    static const char* names[3] = {"Hit_Wall", "Hit_Wood", "Hit_Metal"};
    if (cachedLibrary != library) {
        cachedLibrary = library;
        for (int i = 0; i < 3; ++i) {
            nativeHit[i] = g::ParticleTemplate(library, names[i]);
        }
    }
    void* templ = dk2ml::Arg<void*>(regs, 1);
    for (int i = 0; i < 3; ++i) {
        if (templ && templ == nativeHit[i]) {
            static std::atomic<long> suppressed{0};
            if (suppressed.fetch_add(1) < 3 && g_api) {
                g_api->Log("suppressed native hit particles: %s", names[i]);
            }
            return DK2ML_SKIP_ORIGINAL;
        }
    }
    return DK2ML_CALL_ORIGINAL;
}

inline bool IsBlockingForShot(const g::RaycastResult& hit, const Shot* shot);
inline void UpdateDeadBodyBlocks();
inline int InjectDeadBodyHits(Trace& trace, int count);
inline void RecordHumanStop(const g::Vec3& origin, const g::Vec3& dir, float distance, void* entity);

// Always-on report of the first few bullet hit lists: it answers "why did this shot not cross anything".
inline void TraceReport(Trace& trace, int count, const char* reason)
{
    if (!g_api) {
        return;
    }
    const long n = g_traceLog.fetch_add(1);
    if (n >= 20) {
        return;
    }
    g_api->Log("trace %ld: %s (hits=%d cap=%d range=%.2f)", n + 1, reason, count, trace.capacity,
               trace.params.distance);
    for (int i = 0; i < count && i < 4; ++i) {
        const char* name = g::TemplateName(trace.out[i].entity);
        g_api->Log("  hit%d d=%.2f blocking=%d flags=0x%x template=%s material=%d", i, trace.out[i].distance,
                   IsBlockingForShot(trace.out[i], trace.shot) ? 1 : 0,
                   trace.out[i].entity ? g::CollisionFlags(trace.out[i].entity) : 0u, name ? name : "<none>",
                   g_config ? g_config->SurfaceMaterial(name) : -9);
    }
}

inline thread_local Shot g_shots[MAX_SHOTS];
inline thread_local int g_shotDepth = 0;
inline thread_local int g_doorShotgunDepth = 0;
inline thread_local Trace g_traces[MAX_SHOTS];
inline thread_local int g_traceDepth = 0;

inline uint32_t NextRandom()
{
    uint32_t x = g_seed + (g_rng.fetch_add(1) + 1) * 0x9e3779b9u;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// 0..99
inline int RollPercent()
{
    return static_cast<int>((static_cast<uint64_t>(NextRandom()) * 100u) >> 32);
}

inline Shot* Current()
{
    return g_shotDepth > 0 ? &g_shots[g_shotDepth - 1] : nullptr;
}

inline bool Enabled()
{
    return g_config && g_config->enabled;
}

inline void Debug(const char* format, ...)
{
    if (!g_config || !g_config->debug || !g_api) {
        return;
    }
    va_list args;
    va_start(args, format);
    char line[512];
    _vsnprintf_s(line, sizeof(line), _TRUNCATE, format, args);
    va_end(args);
    g_api->Log("%s", line);
}

// --- the hit list ---

// A hit list this plugin is willing to rewrite. Anything odd is left exactly as the game produced it.
inline bool ValidHits(const g::RaycastResult* hits, int count, int capacity, float range)
{
    if (count < 0 || count > capacity || count > MAX_HITS) {
        return false;
    }
    for (int i = 0; i < count; ++i) {
        const float distance = hits[i].distance;
        if (!(distance >= -0.001f) || distance > range + 0.01f) {
            return false;
        }
    }
    return true;
}

inline bool IsDoorEntity(void* entity);
inline bool DoorIsClosed(void* door);
inline std::atomic<long> g_openDoorSurfaceLogs{0};

// The door's authored <PhysicalParams solid="...">, not its current state-cleared collision flags. A grille gate with
// solid="false" never blocked bullets when closed and must not start blocking them just because it opened.
inline bool DoorTemplateBlocksBullets(void* entity)
{
    if (!entity || !g::Entity_pTemplate.Resolved() || !g::EntityTemplate_physicalParams.Resolved() ||
        !g::PhysicalParams_collisionFlags.Resolved()) {
        return false;
    }
    void* templ = g::Entity_pTemplate(entity);
    if (!templ) {
        return false;
    }
    const int32_t paramsAt = g::EntityTemplate_physicalParams.Offset();
    const int32_t flagsAt = g::PhysicalParams_collisionFlags.Offset();
    if (paramsAt < 0 || flagsAt < 0) {
        return false;
    }
    return (dk2ml::At<uint32_t>(templ, paramsAt + flagsAt) & g::SolidFlag()) != 0;
}

// An open door keeps its collision shape at the swung pose but the game clears COL_SOLID, so the native filter returns
// it as a touch hit. For FHB's bullet path only, promote that touch to a blocking surface only when the door's
// authored collision flags say it blocked bullets while closed. This leaves the native collision flags, door state
// and OVERPRESSURE's physics untouched.
inline bool IsOpenDoorBulletSurface(void* entity)
{
    if (!entity || !g::Door_typeList.Resolved() || !g::Door_state.Resolved() || !g::DoorClosed.Resolved()) {
        return false;
    }
    return IsDoorEntity(entity) && !DoorIsClosed(entity) && DoorTemplateBlocksBullets(entity);
}

inline bool IsBlockingForShot(const g::RaycastResult& hit, const Shot* shot)
{
    if (g::IsBlocking(hit)) {
        return true;
    }
    if (!shot || !shot->bullet || !IsOpenDoorBulletSurface(hit.entity)) {
        return false;
    }
    if (g_api && g_openDoorSurfaceLogs.fetch_add(1) < 8) {
        const char* name = g::TemplateName(hit.entity);
        g_api->Log("open door bullet hit: %s state=%d flags=0x%x at %.2f m", name ? name : "?",
                   static_cast<int>(g::Door_state(hit.entity)), g::CollisionFlags(hit.entity), hit.distance);
    }
    return true;
}

inline int FirstBlocking(const g::RaycastResult* hits, int count, const Shot* shot)
{
    int best = -1;
    for (int i = 0; i < count; ++i) {
        if (!IsBlockingForShot(hits[i], shot)) {
            continue;
        }
        if (best < 0 || hits[i].distance < hits[best].distance) {
            best = i;
        }
    }
    return best;
}

inline void MarkOne(Shot* shot, const g::RaycastResult& hit, float factor, float critFactor,
                    float apFactor = 1.0f)
{
    if ((factor >= 0.999f && critFactor >= 0.999f && apFactor >= 0.999f) || !hit.entity) {
        return;
    }
    for (int i = 0; i < shot->behindCount; ++i) {
        AttenEntry& entry = shot->behind[i];
        if (entry.entity != hit.entity) {
            continue;
        }
        const float dx = hit.position.x - entry.x;
        const float dy = hit.position.y - entry.y;
        const float dz = hit.position.z - entry.z;
        if (dx * dx + dy * dy + dz * dz > 1.0f) {
            continue;
        }
        if (factor < entry.factor) {
            entry.factor = factor;
        }
        if (critFactor < entry.critFactor) {
            entry.critFactor = critFactor;
        }
        if (apFactor < entry.apFactor) {
            entry.apFactor = apFactor;
        }
        return;
    }
    if (shot->behindCount >= MAX_RECORD) {
        return;
    }
    AttenEntry& entry = shot->behind[shot->behindCount++];
    entry.entity = hit.entity;
    entry.x = hit.position.x;
    entry.y = hit.position.y;
    entry.z = hit.position.z;
    entry.factor = factor;
    entry.critFactor = critFactor;
    entry.apFactor = apFactor;
}

inline void MarkBehind(Shot* shot, const g::RaycastResult* hits, int count, float from, float factor,
                       float critFactor, float apFactor)
{
    for (int i = 0; i < count; ++i) {
        if (!hits[i].entity || !(hits[i].distance > from + 0.0005f)) {
            continue;
        }
        MarkOne(shot, hits[i], factor, critFactor, apFactor);
    }
}

// Records the damage factor that applies from `distance` onwards. Kept sorted by distance so FactorAt can walk it.
inline void AddDamageStep(Shot* shot, float distance, float factor)
{
    if (!shot || !std::isfinite(distance)) {
        return;
    }
    int at;
    if (shot->stepCount >= MAX_RECORD) {
        if (distance >= shot->steps[MAX_RECORD - 1].distance) {
            return; // the list is full with nearer steps
        }
        at = MAX_RECORD - 1;
    } else {
        at = shot->stepCount++;
    }
    while (at > 0 && shot->steps[at - 1].distance > distance) {
        shot->steps[at] = shot->steps[at - 1];
        --at;
    }
    shot->steps[at].distance = distance;
    shot->steps[at].factor = factor;
}

// The damage factor for a hit at `distance`: the latest crossing or passed body in front of it.
inline float FactorAt(const Shot* shot, float distance)
{
    float factor = 1.0f;
    if (!shot) {
        return factor;
    }
    for (int i = 0; i < shot->stepCount; ++i) {
        if (!(shot->steps[i].distance < distance)) {
            break;
        }
        factor = shot->steps[i].factor;
    }
    return factor;
}

// Ends the hit list at `keep`: the surface/body at the end was not penetrated, so nothing behind it may be processed
// by the game (damage, hit effects or sounds). The tail is zeroed because the engine may still walk the old entries.
inline void EndTraceAt(Trace& trace, int* count, int keep)
{
    if (!count || !trace.out) {
        return;
    }
    if (keep < 0) {
        keep = 0;
    }
    if (keep > *count) {
        keep = *count;
    }
    for (int j = keep; j < *count; ++j) {
        trace.out[j] = g::RaycastResult{};
    }
    *count = keep;
}

// Traces onwards just past `anchor` and merges what it finds into trace.out. The pierced entity's own far faces are
// skipped; a later entry face of the same entity (one wall entity can describe several rooms) stays in the list and
// counts as the next obstacle.
inline bool PassWall(Trace& trace, int* countOut, int anchor, g::Vec3* exitPoint)
{
    static thread_local g::RaycastResult prefix[MAX_HITS];
    static thread_local g::RaycastResult tail[MAX_HITS];
    static thread_local g::RaycastResult merged[MAX_HITS];

    const g::RaycastResult entry = trace.out[anchor];
    const int count = *countOut;

    int prefixCount = 0;
    for (int i = 0; i < count; ++i) {
        if (i == anchor || trace.out[i].distance > entry.distance) {
            continue;
        }
        if (IsBlockingForShot(trace.out[i], trace.shot)) {
            // A blocking hit within a few centimetres is the same obstacle: a double gate's second leaf, or the two
            // faces of one thick door. Only a blocker clearly in front of the surface cancels the trace.
            if (entry.distance - trace.out[i].distance > 0.05f) {
                return false;
            }
            continue;
        }
        prefix[prefixCount++] = trace.out[i];
    }

    const int maxSteps = g_config->maxThicknessCm > 0 ? g_config->maxThicknessCm : 40;
    for (int step = 1; step <= maxSteps; ++step) {
        g::RaycastParams next = trace.params;
        const float offset = entry.distance + 0.01f * static_cast<float>(step);
        next.distance -= offset;
        if (!(next.distance > 0.01f)) {
            return false;
        }
        next.origin.x += next.unitDir.x * offset;
        next.origin.y += next.unitDir.y * offset;
        next.origin.z += next.unitDir.z * offset;

        int found = 0;
        {
            ++g_probing;
            found = g::Raycast(trace.world, &next, tail, MAX_HITS);
            --g_probing;
        }
        if (found >= MAX_HITS) {
            return false;
        }
        if (found <= 0) {
            // No hit at this step: the ray has left the entry surface into empty space. This is the normal case
            // for a lone door or an outer map wall with nothing behind it. Treat this open-space sample as the exit
            // instead of failing the whole penetration.
            static std::atomic<long> openExitLog{0};
            if (g_api && openExitLog.fetch_add(1) < 8) {
                const char* entryName = g::TemplateName(entry.entity);
                g_api->Log("open-space exit after %s at %.2f m", entryName ? entryName : "?", offset);
            }
            std::memcpy(merged, prefix, static_cast<size_t>(prefixCount) * sizeof(g::RaycastResult));
            std::memcpy(trace.out, merged, static_cast<size_t>(prefixCount) * sizeof(g::RaycastResult));
            *countOut = prefixCount;
            *exitPoint = next.origin;
            return true;
        }
        for (int i = 0; i < found; ++i) {
            if (!(tail[i].distance >= -0.001f) || tail[i].distance > next.distance + 0.01f) {
                return false; // nonsense result: leave the shot alone
            }
        }

        // Still inside the same surface? Then start further out.
        bool inside = false;
        for (int i = 0; i < found; ++i) {
            if (tail[i].entity != entry.entity || !IsBlockingForShot(tail[i], trace.shot)) {
                continue;
            }
            const float facing = tail[i].normal.x * next.unitDir.x + tail[i].normal.y * next.unitDir.y +
                                 tail[i].normal.z * next.unitDir.z;
            if (tail[i].initialOverlap || tail[i].distance <= 0.0005f || facing > 0.0001f) {
                inside = true;
            } else if (!(facing < -0.0001f)) {
                return false; // grazing the face: too ambiguous to be safe
            }
        }
        if (inside) {
            continue;
        }

        int outCount = prefixCount;
        std::memcpy(merged, prefix, static_cast<size_t>(prefixCount) * sizeof(g::RaycastResult));
        for (int i = 0; i < found; ++i) {
            if (tail[i].entity && !IsBlockingForShot(tail[i], trace.shot)) {
                bool known = false;
                for (int j = 0; j < outCount; ++j) {
                    if (merged[j].entity == tail[i].entity) {
                        known = true;
                        break;
                    }
                }
                if (known) {
                    continue;
                }
            }
            if (outCount >= trace.capacity || outCount >= MAX_HITS) {
                return false;
            }
            merged[outCount] = tail[i];
            merged[outCount].distance += offset;
            ++outCount;
        }

        for (int i = 1; i < outCount; ++i) {
            const g::RaycastResult item = merged[i];
            int j = i;
            while (j > 0 && merged[j - 1].distance > item.distance) {
                merged[j] = merged[j - 1];
                --j;
            }
            merged[j] = item;
        }

        std::memcpy(trace.out, merged, static_cast<size_t>(outCount) * sizeof(g::RaycastResult));
        *countOut = outCount;
        *exitPoint = next.origin;
        return true;
    }
    return false;
}

inline bool IsStunned(void* human)
{
    if (!human || !g::Human_stunnedUntil.Resolved() || !g::GameCommon_gameTime.Resolved() ||
        !g::g_pGameServer.Resolved()) {
        return false;
    }
    void* server = *g::g_pGameServer;
    if (!server) {
        return false;
    }
    const int32_t until = g::Human_stunnedUntil(human);
    if (until <= 0) {
        return false;
    }
    // Human_Server::CmdStun writes until = g_pGameServer->GameCommon::m_gameTime (offset +8) + duration.
    // GameServer::m_serverTime is a different clock and made flashbang stuns look unexpired/always false.
    const int32_t now = dk2ml::At<int32_t>(server, g::GameCommon_gameTime.Offset());
    return until > now;
}

// An arrest order must be able to interrupt an existing stun: the game's high-priority status command otherwise sits
// ahead of the arrest command until the full stun duration expires. CmdQueueArrest is used by the normal ActionArrest
// order, the F7 Force Arrest button and FHB's ForceArrest effect. The bool argument is true when `this` is the
// arrester and false when `this` is the person being arrested, so clear only the arrestee's stun.
inline int QueueArrestPre(DK2ML_Regs* regs, void*)
{
    if (!Enabled()) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* self = dk2ml::Arg<void*>(regs, 0);
    void* target = dk2ml::Arg<void*>(regs, 1);
    const bool thisIsArrester = dk2ml::Arg<bool>(regs, 2);
    void* arrestee = thisIsArrester ? target : self;
    if (!arrestee || !IsStunned(arrestee) || !g::Human_stunnedUntil.Resolved()) {
        return DK2ML_CALL_ORIGINAL;
    }
    g::Human_stunnedUntil(arrestee) = 0;
    static std::atomic<long> logs{0};
    if (g_api && logs.fetch_add(1) < 12) {
        const char* name = g::TemplateName(arrestee);
        g_api->Log("arrest interrupts stun: %s", name ? name : "?");
    }
    return DK2ML_CALL_ORIGINAL;
}

inline bool IsKnockedBackCommand(void* human)
{
    if (!human || !g::HumanCmdKnockedBack.Resolved() || !g::Human_commandsQueue.Resolved() ||
        !g::CommandQueue_data.Resolved() || !g::CommandQueue_head.Resolved() ||
        !g::CommandQueue_tail.Resolved()) {
        return false;
    }
    unsigned char* queue = reinterpret_cast<unsigned char*>(human) + g::Human_commandsQueue.Offset();
    const int32_t dataAt = g::CommandQueue_data.Offset();
    const uint32_t head = g::CommandQueue_head(queue);
    const uint32_t tail = g::CommandQueue_tail(queue);
    if (tail < head || tail - head > 32) {
        return false;
    }
    const int32_t want = static_cast<int32_t>(g::HumanCmdKnockedBack.Get());
    for (uint32_t i = head; i < tail; ++i) {
        const g::Command* command = reinterpret_cast<const g::Command*>(
            queue + dataAt + static_cast<size_t>(i & 31u) * sizeof(g::Command));
        if (command->type == want) {
            return true;
        }
    }
    return false;
}

inline bool IsBeingControlled(void* human);

inline bool IsPinned(void* human)
{
    if (!human || !g::Human_suppressedStatus.Resolved()) {
        return false;
    }
    const int32_t status = g::Human_suppressedStatus(human);
    return status == 2; // PINNED (red, curled); yellow SUPPRESSED (1) may still return fire
}

inline bool IsReactionIncapacitated(void* human)
{
    if (IsBeingControlled(human)) {
        return true;
    }
    if (IsPinned(human)) {
        return true;
    }
    if (IsStunned(human)) {
        return true;
    }
    if (IsKnockedBackCommand(human)) {
        return true;
    }
    if (g::Human_isSurrendered.Resolved() && g::Human_isSurrendered(human)) {
        return true;
    }
    return g::Human_isArrested.Resolved() && g::Human_isArrested(human);
}

inline bool IsBeingControlled(void* human)
{
    if (!human) {
        return false;
    }
    if (g::Human_isControlable.Resolved() && g::Human_isControlable(human)) {
        return true;
    }
    if (!g::Human_brain.Resolved() || !g::Brain_eBrainType.Resolved() ||
        !g::BrainNPC_currentBehavior.Resolved() || !g::HashedString_pString.Resolved()) {
        return false;
    }
    void* brain = g::Human_brain(human);
    if (!brain) {
        return false;
    }
    if (dk2ml::At<int32_t>(brain, g::Brain_eBrainType.Offset()) != 1) {
        return false; // EBrain_NPC only; BrainPlayer has a different layout at +48
    }
    // AI::BrainNPC::m_currentBehavior (not m_activeActivity at +0x48). sBehaviorDefinition::name is a HashedString.
    void* behavior = dk2ml::At<void*>(brain, g::BrainNPC_currentBehavior.Offset());
    const char* name =
        behavior ? dk2ml::At<const char*>(behavior, g::HashedString_pString.Offset()) : nullptr;
    return name && std::strcmp(name, "BeingControlled") == 0;
}

// Strongest piercing protection level of the body armour in the human's inventory, or -1 when it has none.
inline int BodyArmorProtection(void* human)
{
    if (!human || !g::Human_inventory.Resolved() || !g::Equipment_template.Resolved() ||
        !g::EquipmentTemplate_type.Resolved() || !g::Armor_protectionArcs.Resolved()) {
        return -1;
    }
    const size_t inventory = g::Human_inventory.Offset();
    int best = -1;
    for (int slot = 0; slot < g::InventorySlots; ++slot) {
        void* item = dk2ml::At<void*>(human, inventory + static_cast<size_t>(slot) * 8);
        if (!item) {
            continue;
        }
        void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
        if (!tmpl) {
            continue;
        }
        if (dk2ml::At<int32_t>(tmpl, g::EquipmentTemplate_type.Offset()) != g::EquipmentTypeArmor) {
            continue;
        }
        int level = 0;
        for (int arc = 0; arc < 3; ++arc) {
            const int value = dk2ml::At<int32_t>(tmpl, g::Armor_protectionArcs.Offset() +
                                                           static_cast<size_t>(arc) * 12 + 8);
            if (value > level) {
                level = value;
            }
        }
        if (level > best) {
            best = level;
        }
    }
    return best;
}

// --- armor penetration / blunt damage module ---------------------------------------------------------------
//
// The game's own Human_Server::TakeDamage selects a coverage arc, rolls coveragePercent, and records a blocked
// armor event in Damage::flag_armorHit. This module intentionally does not roll coverage again. It only rewrites
// the damage when that native event occurred, using the original ammo range and the selected ProtectionArc.

struct ArmorArc {
    float degrees = 0.0f;
    float coverage = 0.0f;
    float protection = 0.0f;
    bool valid = false;
};

inline float AutoArmorReferenceMax = 0.0f;
inline float AutoHelmetReferenceMax = 0.0f;

inline float AttributeValue(const std::string& tag, const char* name)
{
    const std::string token = std::string(name) + "=\"";
    const size_t at = tag.find(token);
    if (at == std::string::npos) {
        return 0.0f;
    }
    const size_t begin = at + token.size();
    const size_t end = tag.find('"', begin);
    if (end == std::string::npos) {
        return 0.0f;
    }
    return static_cast<float>(strtod(tag.substr(begin, end - begin).c_str(), nullptr));
}

inline void ScanArmorReferenceFile(const std::filesystem::path& path)
{
    const std::string text = ReadEquipmentText(path);
    if (text.empty() || text.find("ProtectionArc") == std::string::npos) {
        return;
    }
    size_t pos = 0;
    while ((pos = text.find('<', pos)) != std::string::npos) {
        if (pos + 1 >= text.size() || !IsXmlNameStart(text[pos + 1])) {
            ++pos;
            continue;
        }
        const size_t openEnd = text.find('>', pos + 1);
        if (openEnd == std::string::npos) {
            return;
        }
        size_t nameEnd = pos + 1;
        while (nameEnd < openEnd && IsXmlNameChar(text[nameEnd])) {
            ++nameEnd;
        }
        const std::string tagName = text.substr(pos + 1, nameEnd - pos - 1);
        if (tagName != "Armor" && tagName != "Helmet" && tagName != "HelmetNVG") {
            pos = openEnd + 1;
            continue;
        }
        const std::string closing = "</" + tagName + ">";
        const size_t close = text.find(closing, openEnd + 1);
        if (close == std::string::npos) {
            pos = openEnd + 1;
            continue;
        }
        const size_t closeEnd = close + closing.size();
        static const char kArcOpen[] = "<ProtectionArc";
        size_t at = openEnd + 1;
        while ((at = text.find(kArcOpen, at)) != std::string::npos && at < close) {
            const size_t afterName = at + sizeof(kArcOpen) - 1;
            if (afterName >= close || IsXmlNameChar(text[afterName])) {
                at = afterName;
                continue;
            }
            const size_t tagEnd = text.find('>', afterName);
            if (tagEnd == std::string::npos || tagEnd >= close) {
                break;
            }
            const std::string tag = text.substr(at, tagEnd - at + 1);
            const float coverage = AttributeValue(tag, "coveragePercent");
            const float level = AttributeValue(tag, "piercingProtectionLevel");
            if (coverage > 0.0f && level > 0.0f) {
                if (tagName == "Armor") {
                    if (level > AutoArmorReferenceMax) {
                        AutoArmorReferenceMax = level;
                    }
                } else if (level > AutoHelmetReferenceMax) {
                    AutoHelmetReferenceMax = level;
                }
            }
            at = tagEnd + 1;
        }
        pos = closeEnd;
    }
}

inline void LoadArmorReferenceMaxima(const wchar_t* gameDir)
{
    AutoArmorReferenceMax = 0.0f;
    AutoHelmetReferenceMax = 0.0f;
    if (!gameDir || !*gameDir) {
        return;
    }
    const std::filesystem::path game(gameDir);
    std::error_code ec;
    const std::filesystem::path equipment = game / L"data/equipment";
    for (const auto& entry : std::filesystem::directory_iterator(equipment, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == L".xml") {
            ScanArmorReferenceFile(entry.path());
        }
    }
    const std::filesystem::path roots[] = {
        game / L"mods", game / L"mods_upload", game.parent_path().parent_path() / L"workshop/content/1239080"};
    for (const auto& root : roots) {
        for (const auto& mod : std::filesystem::directory_iterator(root, ec)) {
            if (!mod.is_directory(ec)) {
                continue;
            }
            const std::filesystem::path modEquipment = mod.path() / L"equipment";
            std::error_code ec2;
            for (const auto& file : std::filesystem::directory_iterator(modEquipment, ec2)) {
                if (file.is_regular_file(ec2) && file.path().extension() == L"xml") {
                    ScanArmorReferenceFile(file.path());
                }
            }
        }
    }
}

inline ArmorArc ReadArmorArc(void* templatePtr, int index)
{
    ArmorArc arc;
    if (!templatePtr || !g::Armor_protectionArcs.Resolved() || index < 0 || index > 2) {
        return arc;
    }
    const size_t at = g::Armor_protectionArcs.Offset() + static_cast<size_t>(index) * 12;
    arc.degrees = static_cast<float>(dk2ml::At<int32_t>(templatePtr, at));
    arc.coverage = dk2ml::At<float>(templatePtr, at + 4);
    arc.protection = static_cast<float>(dk2ml::At<int32_t>(templatePtr, at + 8));
    arc.valid = arc.degrees > 0.0f && arc.coverage > 0.0f && arc.protection > 0.0f;
    return arc;
}

inline void* EquipmentByType(void* human, int32_t type)
{
    if (!human) {
        return nullptr;
    }
    if (g::GetEquipmentByType.Resolved()) {
        void* item = g::GetEquipmentByType(human, type);
        if (item) {
            return item;
        }
    }
    if (!g::Human_inventory.Resolved() || !g::Equipment_template.Resolved() ||
        !g::EquipmentTemplate_type.Resolved()) {
        return nullptr;
    }
    const size_t inventory = g::Human_inventory.Offset();
    for (int slot = 0; slot < g::InventorySlots; ++slot) {
        void* item = dk2ml::At<void*>(human, inventory + static_cast<size_t>(slot) * 8);
        if (!item) {
            continue;
        }
        void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
        if (tmpl && dk2ml::At<int32_t>(tmpl, g::EquipmentTemplate_type.Offset()) == type) {
            return item;
        }
    }
    return nullptr;
}

inline void* EquipmentTemplateOf(void* item)
{
    if (!item || !g::Equipment_template.Resolved()) {
        return nullptr;
    }
    return dk2ml::At<void*>(item, g::Equipment_template.Offset());
}

inline ArmorArc SelectTorsoArc(void* human, const g::Vec3& shotDirection, bool useProtectionArc)
{
    void* item = EquipmentByType(human, g::EquipmentTypeArmor);
    void* tmpl = EquipmentTemplateOf(item);
    if (!tmpl) {
        return ArmorArc{};
    }
    ArmorArc arcs[3] = {ReadArmorArc(tmpl, 0), ReadArmorArc(tmpl, 1), ReadArmorArc(tmpl, 2)};
    if (!useProtectionArc) {
        for (const ArmorArc& arc : arcs) {
            if (arc.valid && arc.degrees >= 360.0f) {
                return arc;
            }
        }
        ArmorArc best;
        for (const ArmorArc& arc : arcs) {
            if (arc.valid && arc.degrees > best.degrees) {
                best = arc;
            }
        }
        return best;
    }
    g::Vec3 facing{1.0f, 0.0f, 0.0f};
    if (g::Human_aimDirection.Resolved()) {
        facing = g::Human_aimDirection(human).current;
    }
    const float fx = facing.x;
    const float fz = facing.z;
    const float ix = -shotDirection.x;
    const float iz = -shotDirection.z;
    const float fl = std::sqrt(fx * fx + fz * fz);
    const float il = std::sqrt(ix * ix + iz * iz);
    if (fl < 0.001f || il < 0.001f) {
        for (const ArmorArc& arc : arcs) {
            if (arc.valid && arc.degrees >= 360.0f) {
                return arc;
            }
        }
        return ArmorArc{};
    }
    float dot = (fx * ix + fz * iz) / (fl * il);
    dot = dot < -1.0f ? -1.0f : (dot > 1.0f ? 1.0f : dot);
    const float angle = std::acos(dot) * 57.2957795f;
    ArmorArc best;
    for (const ArmorArc& arc : arcs) {
        if (arc.valid && angle <= arc.degrees * 0.5f && (!best.valid || arc.degrees < best.degrees)) {
            best = arc;
        }
    }
    if (best.valid) {
        return best;
    }
    for (const ArmorArc& arc : arcs) {
        if (arc.valid && arc.degrees >= 360.0f) {
            return arc;
        }
    }
    return ArmorArc{};
}

// Native Armor::TakeDamage has already selected the shield's protection arc and rolled its coveragePercent.
// FHB only needs the matching arc's piercing protection level for its own penetration roll: do not roll
// coverage once more. Mirror the caller's aim direction and incoming direction so the selected arc matches the
// native decision (first authored arc whose half-angle contains the impact).
inline ArmorArc SelectShieldArc(void* shield, void* human, const g::Vec3& shotDirection)
{
    ArmorArc arcs[3];
    void* tmpl = EquipmentTemplateOf(shield);
    if (!human || !tmpl || !g::Human_aimDirection.Resolved()) {
        return ArmorArc{};
    }
    for (int i = 0; i < 3; ++i) {
        arcs[i] = ReadArmorArc(tmpl, i);
    }

    const g::Vec3 facing = g::Human_aimDirection(human).current;
    const float fx = facing.x;
    const float fz = facing.z;
    const float ix = -shotDirection.x;
    const float iz = -shotDirection.z;
    const float fl = std::sqrt(fx * fx + fz * fz);
    const float il = std::sqrt(ix * ix + iz * iz);
    if (fl < 0.001f || il < 0.001f) {
        return ArmorArc{};
    }

    float dot = (fx * ix + fz * iz) / (fl * il);
    dot = dot < -1.0f ? -1.0f : (dot > 1.0f ? 1.0f : dot);
    const float angle = std::acos(dot) * 57.2957795f;
    for (const ArmorArc& arc : arcs) {
        if (arc.valid && (arc.degrees >= 360.0f || angle <= arc.degrees * 0.5f)) {
            return arc;
        }
    }
    return ArmorArc{};
}

inline ArmorArc SelectHelmetArc(void* human)
{
    void* item = EquipmentByType(human, g::EquipmentTypeHelmet);
    if (!item) {
        item = EquipmentByType(human, g::EquipmentTypeHelmetNVG);
    }
    void* tmpl = EquipmentTemplateOf(item);
    if (!tmpl) {
        return ArmorArc{};
    }
    ArmorArc best;
    for (int i = 0; i < 3; ++i) {
        const ArmorArc arc = ReadArmorArc(tmpl, i);
        if (!arc.valid) {
            continue;
        }
        if (arc.degrees >= 360.0f) {
            return arc;
        }
        if (arc.degrees > best.degrees) {
            best = arc;
        }
    }
    return best;
}

inline float ArmorProbability(float diff, const cfg::Settings& settings)
{
    const int preset = settings.armorPreset;
    float p = 0.0f;
    if (preset == 0) { // vanilla: deterministic armour level comparison
        return diff >= 0.0f ? 1.0f : 0.0f;
    }
    // Continuous curve shared by realistic/hardcore: P0 15%, 85% at +5 and 100% at +10.
    // Custom uses its own P0 and P5 values, while +10 remains fixed at 100%.
    // 0% at diff <= -5; 0-P0 below 0; P0 to 85% by +5; 85-100% by +10. Hardcore is differentiated
    // by armor damage reduction, not by penetration chance.
    // Keep every point distinct instead of snapping distance-decayed AP to a 5-point tier.
    float p0 = 0.15f;
    float p5 = 0.85f;
    if (preset == 3) {
        p0 = std::max(0.0f, std::min(1.0f, settings.armorCustomP0Percent / 100.0f));
        p5 = std::max(0.0f, std::min(1.0f, settings.armorCustomP5Percent / 100.0f));
        if (p5 < p0) {
            p5 = p0;
        }
    }
    if (diff <= -5.0f) {
        p = 0.0f;
    } else if (diff < 0.0f) {
        p = p0 * (diff + 5.0f) / 5.0f;
    } else if (diff < 5.0f) {
        p = p0 + (p5 - p0) * diff / 5.0f;
    } else if (diff < 10.0f) {
        p = p5 + (1.0f - p5) * (diff - 5.0f) / 5.0f;
    } else {
        p = 1.0f;
    }
    return p < 0.0f ? 0.0f : (p > 1.0f ? 1.0f : p);
}

inline float ArmorReduction(float thr, float pen, const cfg::Settings& settings)
{
    if (!settings.armorDamagePenalty) {
        return 0.0f;
    }
    const int preset = settings.armorPreset;
    const float cap = preset == 3 ? settings.armorReductionMax :
                      (preset == 2 ? 0.60f : 0.40f);
    // The vanilla preset keeps the original 15-point falloff. The realistic/custom/hardcore
    // curves now stop reducing a penetrating hit at +5 AP instead of +15.
    const float fullAdvantage = preset == 0 ? 15.0f :
                                (preset == 3 ? std::max(1.0f, settings.armorCustomFullAdvantage) : 5.0f);
    const float reductionAtParity = preset == 3 ? settings.armorReductionMax :
                                    (preset == 2 ? 0.60f : 0.40f);
    float reduction = (thr - pen + fullAdvantage) / fullAdvantage * reductionAtParity;
    if (reduction < 0.0f) {
        reduction = 0.0f;
    }
    if (reduction > cap) {
        reduction = cap;
    }
    return reduction;
}

inline float ArmorReferenceMax(bool helmet)
{
    const bool useAuto = helmet ? g_config->helmetReferenceAuto : g_config->armorReferenceAuto;
    const float fallback = helmet ? 45.0f : 70.0f;
    if (useAuto) {
        const float scanned = helmet ? AutoHelmetReferenceMax : AutoArmorReferenceMax;
        return scanned > 0.0f ? scanned : fallback;
    }
    return helmet ? g_config->helmetReferenceMax : g_config->armorReferenceMax;
}

struct ArmorOutcome {
    float diff = 0.0f;
    float probability = 0.0f;
    float reduction = 0.0f;
    float finalDamage = 0.0f;
    float bluntDamage = 0.0f;
    bool penetrated = false;
};

inline ArmorOutcome EvaluateArmor(float thr, float pen, float baseDamage, float bluntBaseDamage,
                                  float referenceMax, bool helmet, float roll, const cfg::Settings& settings)
{
    ArmorOutcome out;
    out.diff = pen - thr;
    out.probability = settings.armorPenetrationEnabled ? ArmorProbability(out.diff, settings) : 0.0f;
    if (settings.armorTestMode == 1) {
        out.probability = 1.0f;
    } else if (settings.armorTestMode == 2) {
        out.probability = 0.0f;
    }
    out.penetrated = roll < out.probability;
    out.reduction = ArmorReduction(thr, pen, settings);
    out.finalDamage = baseDamage * (1.0f - out.reduction);
    // Do not cap at 1: thresholds above the auto reference must keep reducing blunt damage monotonically.
    const float ratio = referenceMax > 0.0f ? std::max(0.0f, thr / referenceMax) : 0.0f;
    if (!settings.armorBluntEnabled) {
        out.bluntDamage = 0.0f;
    } else {
        float scale = settings.armorBluntScale;
        if (helmet) {
            scale *= settings.helmetBluntScale;
        }
        // Only high-damage rounds (default >=40 retained damage) keep part of their blunt throughput against
        // armour at or above the reference maximum. Lighter rounds are fully stopped (zero blunt) at ratio>=1.
        const bool heavyHit = bluntBaseDamage >= std::max(0.0f, settings.armorBluntHeavyDamageThreshold);
        const float minFactor = heavyHit
            ? std::min(1.0f, std::max(0.0f, settings.armorBluntMinFactor))
            : 0.0f;
        const float armorFactor = std::max(0.0f, 1.0f - ratio * (1.0f - minFactor));
        // Lower effective armour penetration against the same threshold also means less blunt energy reaches
        // the body (30 AP vs 70 armour is much less blunt than 50 AP vs 60 armour).
        const float penRatio = thr > 0.0f ? std::min(1.0f, std::max(0.0f, pen / thr)) : 1.0f;
        out.bluntDamage = bluntBaseDamage * settings.armorBluntThroughput * scale * armorFactor * penRatio;
    }
    return out;
}

inline void RunArmorAcceptanceTests()
{
    if (!g_api || !g_config) {
        return;
    }
    const cfg::Settings original = *g_config;
    cfg::Settings s = original;
    s.armorEnabled = true;
    s.armorPenetrationEnabled = true;
    s.armorBluntEnabled = true;
    s.armorDamagePenalty = true;
    s.armorBluntThroughput = 0.06f;
    s.armorBluntScale = 1.0f;
    s.helmetBluntScale = 1.0f;
    s.armorPreset = 1;
    s.armorTestMode = 0;
    struct Case {
        const char* name;
        float pen;
        float thr;
        float ref;
        bool helmet;
    };
    const Case cases[] = {
        {"pen45 thr50", 45.0f, 50.0f, 60.0f, false},
        {"pen50 thr50", 50.0f, 50.0f, 60.0f, false},
        {"pen51 thr50", 51.0f, 50.0f, 60.0f, false},
        {"pen52 thr50", 52.0f, 50.0f, 60.0f, false},
        {"pen53 thr50", 53.0f, 50.0f, 60.0f, false},
        {"pen54 thr50", 54.0f, 50.0f, 60.0f, false},
        {"pen55 thr50", 55.0f, 50.0f, 60.0f, false},
        {"pen60 thr50", 60.0f, 50.0f, 60.0f, false},
        {"pen50 thr59", 50.0f, 59.0f, 70.0f, false},
        {"pen50 thr56", 50.0f, 56.0f, 70.0f, false},
        {"helmet pen50 thr40", 50.0f, 40.0f, 45.0f, true},
        {"pen50 thr100", 50.0f, 100.0f, 100.0f, false},
        {"pen120 thr100", 120.0f, 100.0f, 100.0f, false},
        {"helmet blunt thr40", 50.0f, 40.0f, 45.0f, true},
    };
    for (const Case& c : cases) {
        const ArmorOutcome out = EvaluateArmor(c.thr, c.pen, 50.0f, 50.0f, c.ref, c.helmet, 0.0f, s);
        g_api->Log("armor acceptance %s: diff=%.1f p=%.4f red=%.4f penDmg=%.2f blunt=%.3f", c.name, out.diff,
                   out.probability, out.reduction, out.finalDamage, out.bluntDamage);
    }
}


inline bool HasFirearm(void* enemy)
{
    if (!enemy || !g::Human_equipped.Resolved() || !g::Firearm_shootsBullets.Resolved()) {
        return false;
    }
    void* item = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
    if (!item) {
        return false;
    }
    return (dk2ml::At<uint8_t>(item, g::Firearm_shootsBullets.Offset()) & 0xFF) != 0;
}

inline int WeaponRoundsLeft(void* enemy)
{
    if (!enemy || !g::Human_equipped.Resolved() || !g::Equipment_template.Resolved() ||
        !g::EquipmentTemplate_type.Resolved() || !g::Equipment_quantity.Resolved()) {
        return 0;
    }
    void* item = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
    if (!item) {
        return 0;
    }
    void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
    if (!tmpl || dk2ml::At<int32_t>(tmpl, g::EquipmentTemplate_type.Offset()) != 0) {
        return 0;
    }
    return dk2ml::At<int32_t>(item, g::Equipment_quantity.Offset()) & 0xFFFF;
}

inline int WeaponMagSize(void* enemy)
{
    if (!enemy || !g::Human_equipped.Resolved() || !g::Firearm_magSize.Resolved()) {
        return 0;
    }
    void* item = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
    if (!item) {
        return 0;
    }
    return dk2ml::At<uint16_t>(item, g::Firearm_magSize.Offset());
}

inline void WeaponReactionProfile(void* enemy, int* gapMs, int* shots)
{
    *gapMs = 180;
    *shots = 3;
    if (!enemy || !g::Human_equipped.Resolved() || !g::Equipment_template.Resolved()) {
        return;
    }
    void* item = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
    if (!item) {
        return;
    }
    void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
    if (!tmpl) {
        return;
    }
    const char* name = dk2ml::At<const char*>(tmpl, 40); // Equipment_Template::name.m_pString
    if (!name) {
        return;
    }
    if (strstr(name, "M870") || strstr(name, "KSG") || strstr(name, "Saiga") || strstr(name, "SPAS") ||
        strstr(name, "Nova") || strstr(name, "12GA") || strstr(name, "Breacher") || strstr(name, "TAC14") ||
        strstr(name, "shotgun") || strstr(name, "Shotgun")) {
        *gapMs = 650;
        *shots = 2;
        return;
    }
    if (strstr(name, "M9") || strstr(name, "Glock") || strstr(name, "USP") || strstr(name, "1911") ||
        strstr(name, "P226") || strstr(name, "MK23") || strstr(name, "FiveSeven") || strstr(name, "Pistol") ||
        strstr(name, "pistol")) {
        *gapMs = 230;
        *shots = 3;
        return;
    }
    if (strstr(name, "Bolt") || strstr(name, "Mosin") || strstr(name, "Kar98") || strstr(name, "M24") ||
        strstr(name, "M40") || strstr(name, "R700") || strstr(name, "AWM") || strstr(name, "SV98") ||
        strstr(name, "TRG") || strstr(name, "Scout") || strstr(name, "Lee") || strstr(name, "Sniper") ||
        strstr(name, "bolt") || strstr(name, "sniper")) {
        *gapMs = 900;
        *shots = 1;
    }
}

inline void QueueCoverReaction(void* enemy, void* shooter, const g::Vec3& sourcePos, bool suppressed,
                               bool forceCounter = false, bool ignoreCoverChance = false)
{
    if (g_wallPenOwnsAi) {
        return;
    }
    if (!enemy || !shooter || !g_config || !g_config->aiCoverReaction ||
        !g::HumanTryShootingFirearm.Resolved() ||
        (!ignoreCoverChance && g_config->aiCoverChance <= 0) || IsReactionIncapacitated(enemy) ||
        !HasFirearm(enemy) ||
        !g::Entity_origin.Resolved() || !g::Human_humanType.Resolved() || g::Human_humanType(shooter) != 0) {
        return; // only player-side shots may trigger enemy reactions
    }
    for (CoverReaction& reaction : g_coverReactions) {
        if (reaction.enemy == enemy) {
            if (reaction.kind == 0) {
                reaction.shooter = shooter;
                reaction.targetPos = sourcePos; // new sound from a new position: turn the existing plan
                reaction.firearmTargetReady = false;
                reaction.targetExpire = GameNow() +
                    static_cast<unsigned long long>(g_config->aiTargetMemoryMs);
            }
            return; // one active plan per enemy
        }
    }
    if (!ignoreCoverChance && RollPercent() >= g_config->aiCoverChance) {
        return;
    }
    for (CoverReaction& reaction : g_coverReactions) {
        if (reaction.enemy) {
            continue;
        }
        const int kind = 0;
        int gap = 0;
        int unusedShots = 0;
        (void)unusedShots;
        const int rounds = WeaponRoundsLeft(enemy);
        if (kind == 0 && rounds <= 0) {
            return;
        }
        const unsigned long long now = GameNow();
        reaction.enemy = enemy;
        reaction.shooter = shooter;
        reaction.kind = kind;
        reaction.targetPos = sourcePos; // gun muzzle at trigger time; never follows a moving character
        reaction.firearmTargetReady = false;
        reaction.due = now + static_cast<unsigned long long>(g_config->aiCoverDelayMs);
        reaction.nextShot = reaction.due;
        reaction.targetExpire = now + static_cast<unsigned long long>(g_config->aiTargetMemoryMs);
        reaction.gapMs = gap;
        reaction.shotsLeft = rounds;
        if (g_api && g_aiCoverShots.fetch_add(1) < 8) {
            const char* name = g::TemplateName(enemy);
            g_api->Log("cover reaction queued: %s%s (%s) ammo=%d", name ? name : "?",
                       suppressed ? " (suppressed)" : "", kind ? "duck" : "counter", rounds);
        }
        return;
    }
}

inline bool OtherEnemyBlocksLine(void* enemy, const g::Vec3& to, float distance)
{
    if (!enemy || !g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_health.Resolved() || !g::Human_humanType.Resolved()) {
        return false;
    }
    const g::Vec3 from = g::Entity_origin(enemy);
    g::Vec3 d{to.x - from.x, 0.0f, to.z - from.z};
    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    if (len < 0.1f) {
        return false;
    }
    d.x /= len;
    d.z /= len;
    void* list = g::Human_typeList.Address();
    if (!list) {
        return false;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || human == enemy || !(g::Entity_health(human) > 0.0f) ||
            g::Human_humanType(human) != 1) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float t = (p.x - from.x) * d.x + (p.z - from.z) * d.z;
        if (t < 0.5f || t > distance - 0.5f) {
            continue;
        }
        const float px = p.x - from.x - d.x * t;
        const float pz = p.z - from.z - d.z * t;
        if (px * px + pz * pz < 0.85f * 0.85f) {
            return true;
        }
    }
    return false;
}

inline int IssueShootCommand(void* enemy, void* targetHuman, const g::Vec3& aimDirection,
                            const g::Vec3& targetPos, g::FirearmTarget& target, bool resetTarget);

inline void ProcessCoverReactionFor(void* enemy)
{
    if (g_wallPenOwnsAi) {
        return;
    }
    if (!enemy || !g_config || !g_config->aiCoverReaction || !g::CmdAimInDirection.Resolved() ||
        !g::Human_ReadyFirearm.Resolved() || !g::HumanTryShootingFirearm.Resolved() ||
        !g::Entity_origin.Resolved()) {
        return;
    }
    const unsigned long long now = GameNow();
    for (CoverReaction& reaction : g_coverReactions) {
        if (reaction.enemy != enemy) {
            continue;
        }
        if (!reaction.fired && reaction.kind == 0 && reaction.targetExpire != 0 && now > reaction.targetExpire) {
            reaction = CoverReaction{};
            continue;
        }
        if (now < reaction.nextShot) {
            continue;
        }
        void* shooter = reaction.shooter;
        if (!shooter || (g::Entity_health.Resolved() && !(g::Entity_health(enemy) > 0.0f)) ||
            IsReactionIncapacitated(enemy)) {
            if (g_api) {
                const char* name = g::TemplateName(enemy);
                g_api->Log("cover reaction end: %s shooter/health/control", name ? name : "?");
            }
            reaction = CoverReaction{};
            return;
        }
        if (!reaction.movementStopped && g::Human_brain.Resolved() && g::GotoStop.Resolved() &&
            g::GotoMoving.Resolved() && g::GotoReached.Resolved()) {
            void* brain = g::Human_brain(enemy);
            if (brain) {
                void* movement = dk2ml::At<void*>(brain, 120);
                if (movement && dk2ml::At<uint8_t>(movement, g::GotoMoving.Offset()) != 0) {
                    g::GotoStop(movement, static_cast<int>(g::GotoReached.Get()));
                }
                reaction.movementStopped = true;
            }
        }
        const g::Vec3 from = g::Entity_origin(enemy);
        const g::Vec3 to = reaction.targetPos; // frozen at trigger time: never track a moving friendly
        g::Vec3 direction{to.x - from.x, 0.0f, to.z - from.z};
        const float length = std::sqrt(direction.x * direction.x + direction.z * direction.z);
        if (length < 0.1f || length > static_cast<float>(g_config->aiCoverRange)) {
            if (g_api) {
                const char* name = g::TemplateName(enemy);
                g_api->Log("cover reaction end: %s range %.1f", name ? name : "?", length);
            }
            reaction = CoverReaction{};
            return;
        }
        direction.x /= length;
        direction.z /= length;
        if (g::Human_HasFriendliesInLOF.Resolved()) {
            const g::Vec2 focus{to.x, to.z};
            if (g::Human_HasFriendliesInLOF(enemy, focus, 0.75f, false)) {
                reaction.nextShot = now + 250; // do not fire through another enemy
                return;
            }
        }
        if (g::Human_equipped.Resolved() && g::Equipment_state.Resolved()) {
            void* weapon = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
            if (weapon) {
                const int state = dk2ml::At<int32_t>(weapon, g::Equipment_state.Offset());
                if (state != 5) { // FIREARM_STATE_READIED
                    g::Human_ReadyFirearm(enemy);
                    reaction.nextShot = now + 100;
                    return;
                }
            }
        }
        g::CmdAimInDirection(enemy, &direction);
        const int shootResult = IssueShootCommand(enemy, shooter, direction, to,
                                                  reaction.firearmTarget, !reaction.firearmTargetReady);
        reaction.firearmTargetReady = true;
        if (shootResult == 1) { // AIMING
            reaction.nextShot = now + 50;
            return;
        }
        if (shootResult != 2) { // WAITING, NEED_RELOAD or missing setup
            ++reaction.attempts;
            if (reaction.attempts == 5 && g_api) {
                const char* name = g::TemplateName(enemy);
                g_api->Log("cover reaction: %s waiting for firearm", name ? name : "?");
            }
            reaction.nextShot = now + 250;
            return;
        }
        reaction.attempts = 0;
        reaction.fired = true;
        --reaction.shotsLeft;
        if (reaction.shotsLeft <= 0) {
            if (g_api && g_aiCoverShots.load() < 16) {
                const char* name = g::TemplateName(enemy);
                g_api->Log("cover reaction: %s magazine empty", name ? name : "?");
            }
            if (g::FirearmReload.Resolved() && g::Human_equipped.Resolved()) {
                void* weapon = dk2ml::At<void*>(enemy, g::Human_equipped.Offset());
                if (weapon) {
                    g::FirearmReload(weapon, nullptr);
                }
            }
            reaction = CoverReaction{}; // stop after the magazine
        } else {
            reaction.nextShot = now + static_cast<unsigned long long>(reaction.gapMs);
        }
        return;
    }
}

// The native AI's ChooseAttackType returns nullptr when none of the shooter's attack types is usable for this
// target distance/skills. AI::ChooseAttack does not check that result and dereferences it. Cover reactions force
// blind fire, so verify the same selection before entering Human_TryShootingFirearm.
inline bool HasUsableBlindFireAttack(void* enemy, void* weapon, float distance)
{
    if (!enemy || !weapon || !std::isfinite(distance) || distance < 0.0f ||
        !g::Equipment_template.Resolved() || !g::EqpFirearmTemplate_attackTypesBlindfire.Resolved() ||
        !g::Human_m_buffs.Resolved() || !g::DoctrineEffects_skills.Resolved() ||
        !g::EqpFirearm_ChooseAttackType.Resolved()) {
        static std::atomic<long> unavailableLogs{0};
        if (g_api && unavailableLogs.fetch_add(1) < 2) {
            g_api->Log("cover reaction: blind-fire attack-type check unavailable; skipping native shot");
        }
        return false;
    }
    void* tmpl = dk2ml::At<void*>(weapon, g::Equipment_template.Offset());
    if (!tmpl) {
        return false;
    }
    void* list = reinterpret_cast<uint8_t*>(tmpl) + g::EqpFirearmTemplate_attackTypesBlindfire.Offset();
    // ChooseAndInitAttackType skips a non-empty check and falls back to the default attack type when this list is
    // empty. ChooseAttackType would return null for an empty list, so only preflight non-empty lists.
    const int32_t listCount = dk2ml::At<int32_t>(list, 16); // List<AttackTypeRef>::m_elements
    if (listCount <= 0) {
        return true;
    }
    void* skills = reinterpret_cast<uint8_t*>(enemy) + g::Human_m_buffs.Offset() + g::DoctrineEffects_skills.Offset();
    return g::EqpFirearm_ChooseAttackType(tmpl, list, distance, skills) != nullptr;
}

inline int TryHumanShootingFirearm(void* enemy, void* target)
{
    int result = -1;
    __try {
        result = g::HumanTryShootingFirearm(enemy, target);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
                        GetExceptionCode() == EXCEPTION_ILLEGAL_INSTRUCTION
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        static std::atomic<long> faultLogs{0};
        if (g_api && faultLogs.fetch_add(1) < 4) {
            const char* name = g::TemplateName(enemy);
            g_api->Log("cover reaction: native Human_TryShootingFirearm fault caught for %s; shot skipped",
                       name ? name : "?");
        }
        result = -1;
    }
    return result;
}

inline int IssueShootCommand(void* enemy, void* targetHuman, const g::Vec3& aimDirection,
                            const g::Vec3& targetPos, g::FirearmTarget& target, bool resetTarget)
{
    if (!enemy || !targetHuman || !g::HumanTryShootingFirearm.Resolved() ||
        !g::Human_equipped.Resolved() || !g::Human_inventory.Resolved() || !g::Entity_origin.Resolved()) {
        return -1;
    }
    void* weapon = g::Human_equipped(enemy);
    if (!weapon) {
        return -1;
    }
    int slot = -1;
    for (int i = 0; i < g::InventorySlots; ++i) {
        if (dk2ml::At<void*>(enemy, g::Human_inventory.Offset() + static_cast<size_t>(i) * 8) == weapon) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }
    const g::Vec3 from = g::Entity_origin(enemy);
    const float dx = targetPos.x - from.x;
    const float dz = targetPos.z - from.z;
    if (resetTarget) {
        target = g::FirearmTarget{};
        if (g::ResetAttackSequence.Resolved()) {
            g::ResetAttackSequence(&target);
        }
    }
    // The native player path clears this and aims at state.pos; keeping it set makes the native
    // aim path track an entity instead of accepting the already frozen reaction target.
    target.pHuman = nullptr;
    target.previousTargetPosition = g::Vec2{targetPos.x, targetPos.z};
    target.state.pos = g::Vec2{targetPos.x, targetPos.z};
    target.state.dir = aimDirection;
    target.state.distance = std::sqrt(dx * dx + dz * dz);
    target.state.los.state = 2; // LOS_ENEMY
    target.state.radius = 0.25f;
    target.state.flags[11] = 1; // sFirearmTarget::sState::blindFiring
    target.flags = static_cast<unsigned char>(
        g::FirearmTargetUseBlindFire.Resolved() ? g::FirearmTargetUseBlindFire.Get() : 1);
    target.firearm = weapon;
    if (!HasUsableBlindFireAttack(enemy, weapon, target.state.distance)) {
        static std::atomic<long> skipLogs{0};
        if (g_api && skipLogs.fetch_add(1) < 12) {
            const char* name = g::TemplateName(enemy);
            g_api->Log("cover reaction skipped: %s at %.2f m has no usable blind-fire attack type",
                       name ? name : "?", target.state.distance);
        }
        return -1;
    }
    if (resetTarget && g::ChooseAndInitAttackType.Resolved()) {
        // Native blind-fire selection: USE_BLIND_FIRE makes ChooseAndInitAttackType pick BlindFire_*.
        g::ChooseAndInitAttackType(weapon, &target);
    }
    const int result = TryHumanShootingFirearm(enemy, &target);
    static std::atomic<long> calls{0};
    if (g_api && calls.fetch_add(1) < 8) {
        const char* name = g::TemplateName(enemy);
        g_api->Log("AI shoot: %s result=%d", name ? name : "?", result);
    }
    return result;
}

inline std::atomic<long> g_doorAmbushes{0};

inline bool IsDoorEntity(void* entity)
{
    if (!entity || !g::Door_typeList.Resolved()) {
        return false;
    }
    void* list = g::Door_typeList.Address();
    if (!list) {
        return false;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        if (node->owner == entity) {
            return true;
        }
        node = reinterpret_cast<GameNode*>(node->next);
    }
    return false;
}

inline bool DoorIsClosed(void* door)
{
    return door && g::Door_state.Resolved() && g::DoorClosed.Resolved() &&
           g::Door_state(door) == static_cast<int32_t>(g::DoorClosed.Get());
}

inline void* DoorById(uint32_t id)
{
    if (!id || !g::Door_typeList.Resolved() || !g::Entity_id.Resolved()) {
        return nullptr;
    }
    void* list = g::Door_typeList.Address();
    if (!list) {
        return nullptr;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* door = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (door && g::Entity_id(door) == id) {
            return door;
        }
    }
    return nullptr;
}

inline void* ClosedDoorNear(const g::Vec3& point, float radius)
{
    if (!g::Door_typeList.Resolved() || !g::Door_state.Resolved() || !g::DoorClosed.Resolved() ||
        !g::Entity_origin.Resolved()) {
        return nullptr;
    }
    void* list = g::Door_typeList.Address();
    if (!list) {
        return nullptr;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    void* nearest = nullptr;
    float best = radius * radius;
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* door = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!DoorIsClosed(door)) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(door);
        const float dx = p.x - point.x;
        const float dz = p.z - point.z;
        const float d = dx * dx + dz * dz;
        if (d <= best) {
            best = d;
            nearest = door;
        }
    }
    return nearest;
}

inline void* DoorForEvent(const g::HearingEvent& ev)
{
    if (ev.emitter && IsDoorEntity(ev.emitter) && DoorIsClosed(ev.emitter)) {
        return ev.emitter;
    }
    if (ev.source) {
        void* byId = DoorById(ev.source);
        if (DoorIsClosed(byId)) {
            return byId;
        }
    }
    // Footstep fallback only for a door very close to the sound, never a door across the room.
    return ClosedDoorNear(ev.position, 1.5f);
}

inline bool g_humanSurfacesIndexed = false;

// Mods can add human templates without updating [surfaces]. The game's Human list is authoritative; fold any
// template not already classified into the in-memory surface table so humans work everywhere (not only friendly fire).
inline void IndexHumanSurfaceNames()
{
    if (g_humanSurfacesIndexed || !g_config || !g::Human_typeList.Resolved() || !g::Entity_pTemplate.Resolved()) {
        return;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    int humans = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human) {
            continue;
        }
        const char* name = g::TemplateName(human);
        if (!name || !*name) {
            continue;
        }
        ++humans;
        if (g_config->SurfaceMaterial(name) == cfg::MAT_NONE) {
            cfg::SurfaceRule rule;
            rule.name = name;
            rule.material = cfg::MAT_HUMAN;
            g_config->surfaces.push_back(rule);
        }
    }
    if (humans > 0) {
        g_humanSurfacesIndexed = true;
    }
}

inline bool IsHumanEntity(void* entity)
{
    if (!entity || !g::Human_typeList.Resolved()) {
        return false;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return false;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        if (node->owner == entity) {
            return true;
        }
        node = reinterpret_cast<GameNode*>(node->next);
    }
    return false;
}

inline bool IsNearMissCombatant(void* human)
{
    if (!human || !g::Human_humanType.Resolved()) {
        return false;
    }
    const int type = g::Human_humanType(human);
    if (type != 0 && type != 1) {
        return false; // civilians, hostages and rescued people never trigger a whiz
    }
    if (g::Human_needsRescue.Resolved() && g::Human_needsRescue(human)) {
        return false;
    }
    if (g::Entity_pTemplate.Resolved() && g::HumanTemplate_isVip.Resolved()) {
        void* tmpl = g::Entity_pTemplate(human);
        if (tmpl && dk2ml::At<uint8_t>(tmpl, g::HumanTemplate_isVip.Offset()) != 0) {
            return false; // enemy HVT, friendly VIP or other isVIP non-combatant
        }
    }
    return true;
}

// Bullet classes for the supersonic crack family. These match the existing ammunition scanner families:
// pistol/pdw -> 9, small-caliber rifle -> 545, intermediate/full-power/anti-materiel -> 762, shotgun -> shotgun.
inline int SonicCrackClassForCaliber(const char* raw)
{
    if (!raw || !*raw) {
        return 2;
    }
    std::string n;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(raw); *p; ++p) {
        char c = static_cast<char>(*p);
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.') n.push_back(c);
    }
    auto has = [&](const char* needle) { return n.find(needle) != std::string::npos; };
    auto starts = [&](const char* prefix) { return n.rfind(prefix, 0) == 0; };
    if (has("shotgun") || has("12ga") || has("23x75") || has("gauge") || starts("20ga") || starts("16ga") ||
        starts("28ga") || has(".410")) {
        return 3;
    }
    if (has("pdw") || n == "4.6x30" || n == "5.7x28" || n == "4.73x33" || n == "5.8x21" ||
        n == "6.5x25cbj" || n == "6x35kac") {
        return 0;
    }
    if (has("pistol") || has("revolver") || n == ".22lr" || starts("9x18") || starts("9x19") || starts("9x21") ||
        starts("7.62x25") || n == ".380acp" || n == ".40sw" || n == ".45acp" || n == "10auto" || n == ".357" ||
        n == ".50ae" || n == ".32acp" || n == "10mm") {
        return 0;
    }
    if (starts("5.45") || starts("5.56") || starts("5.8x42") || starts("6mmarc") || starts(".223") ||
        n == "rifle" || n == "rifleap" || n == "riflejhp" || n == "genericrifle") {
        return 1;
    }
    return 2;
}

inline const char* SonicCrackClassLabel(int crackClass)
{
    switch (crackClass) {
    case 0: return "9";
    case 1: return "545";
    case 3: return "shotgun";
    default: return "762";
    }
}

inline void PlayNearMisses(Shot* shot, Trace& trace, int count)
{
    if (!shot || !shot->primaryRay || !g_config || !g_config->sounds.enabled ||
        g_config->sounds.nearMissRadius <= 0.0f ||
        !shot->hasMuzzle || !g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Human_humanType.Resolved() || !g::Entity_health.Resolved()) {
        return;
    }
    // Every near miss plays the whiz group. When audibleSoundRadius reaches the configured crack threshold (10 m),
    // the class-specific crack is queued 10 ms ahead of the whiz. Unknown ammo gets only the whiz.
    const char* ammoName = shot->ammo ? g::AmmoName(shot->ammo) : nullptr;
    const EquipmentSound* ammoSound = EquipmentSoundFor(ammoName);
    const float audibleRadius = ammoSound ? ammoSound->normal : -1.0f;
    const cfg::SoundSettings& soundSettings = g_config->sounds;
    const bool crackEnabled = audibleRadius >= soundSettings.nearMissCrackMinAudibleRadius;
    const std::string& whizSound =
        soundSettings.nearMissWhiz.empty() ? soundSettings.nearMiss : soundSettings.nearMissWhiz;
    const char* caliberName = nullptr;
    if (shot->caliber >= 0 && static_cast<size_t>(shot->caliber) < g_config->calibers.size()) {
        caliberName = g_config->calibers[shot->caliber].name.c_str();
    }
    const int crackClass = SonicCrackClassForCaliber(caliberName);
    const std::string* classCrack = nullptr;
    switch (crackClass) {
    case 0: classCrack = &soundSettings.nearMissCrack9; break;
    case 1: classCrack = &soundSettings.nearMissCrack545; break;
    case 2: classCrack = &soundSettings.nearMissCrack762; break;
    case 3: classCrack = &soundSettings.nearMissCrackShotgun; break;
    default: break;
    }
    const std::string& crackSound =
        classCrack && !classCrack->empty()
            ? *classCrack
            : (soundSettings.nearMissCrack.empty() ? soundSettings.nearMiss : soundSettings.nearMissCrack);
    const int crackDelayMs = soundSettings.nearMissCrackDelayMs;
    const int whizDelayMs =
        crackEnabled ? crackDelayMs + soundSettings.nearMissCrackGapMs : soundSettings.nearMissDelayMs;
    const float crackVolume =
        soundSettings.nearMissVolume * std::max(0.0f, std::min(3.0f, soundSettings.nearMissCrackVolume));
    if (whizSound.empty()) {
        return;
    }
    float pathLength = trace.params.distance;
    for (int i = 0; i < count; ++i) {
        if (IsBlockingForShot(trace.out[i], shot)) {
            pathLength = trace.out[i].distance;
            break;
        }
    }
    if (!(pathLength > 0.05f)) {
        return;
    }
    g::Vec3 dir = shot->direction;
    const float dl = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (!(dl > 0.0001f)) {
        return;
    }
    dir.x /= dl;
    dir.y /= dl;
    dir.z /= dl;
    const float radius = g_config->sounds.nearMissRadius;
    const float radius2 = radius * radius;
    const float horizontalLength = std::sqrt(dir.x * dir.x + dir.z * dir.z);
    if (!(horizontalLength > 0.0001f)) {
        return;
    }
    const float hx = dir.x / horizontalLength;
    const float hz = dir.z / horizontalLength;
    const float horizontalPath = pathLength * horizontalLength;
    void* list = g::Human_typeList.Address();
    if (!list) {
        return;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    int played = 0;
    int friendlyCandidates = 0;
    float nearest = 1.0e9f;
    while (node && node != head && visited++ < 4096 && played < 8) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || human == shot->owner || !(g::Entity_health(human) > 0.0f)) {
            continue;
        }
        if (!IsNearMissCombatant(human)) {
            continue;
        }
        if (g_config->sounds.nearMissFriendlyOnly && g::Human_humanType(human) != 0) {
            continue;
        }
        bool hit = false;
        for (int i = 0; i < count; ++i) {
            if (trace.out[i].entity == human) {
                hit = true;
                break;
            }
        }
        for (int i = 0; !hit && i < shot->friendCount; ++i) {
            if (shot->friends[i].entity == human) {
                hit = true;
            }
        }
        if (hit) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float dx = p.x - shot->muzzle.x;
        const float dz = p.z - shot->muzzle.z;
        // Entity_origin is the ground position. Use the top-down line distance so bullet height does not consume the
        // entire radius; a chest-high round passes 1.2 m from a standing character's feet in 3D but not horizontally.
        const float along = dx * hx + dz * hz;
        if (along <= 0.05f || along >= horizontalPath) {
            continue;
        }
        ++friendlyCandidates;
        const float cx = shot->muzzle.x + hx * along - p.x;
        const float cz = shot->muzzle.z + hz * along - p.z;
        const float distance2 = cx * cx + cz * cz;
        if (distance2 < nearest) {
            nearest = distance2;
        }
        if (distance2 > radius2) {
            continue;
        }
        // Whiz can follow camera attenuation or stay at full gain (range fade still applies), independent of hits.
        if (crackEnabled && !crackSound.empty()) {
            QueueNearMissSound(crackSound, p, crackVolume, soundSettings.nearMissRandom, crackDelayMs);
        }
        QueueNearMissSound(whizSound, p, soundSettings.nearMissVolume, soundSettings.nearMissRandom, whizDelayMs);
        if (g_api) {
            const char* name = g::TemplateName(human);
            static std::atomic<long> playedLogs{0};
            if (playedLogs.fetch_add(1) < 12) {
                g_api->Log("near-miss whiz: %s at %.2f m horizontal (radius %.2f m, audibleSoundRadius=%.1f, "
                           "caliber=%s, crackClass=%s, whiz=%s, crack=%s, crackMinAudibleRadius=%.1f, "
                           "crackDelay=%dms, crackVolume=%.2fx, whizDelay=%dms)",
                           name ? name : "?", std::sqrt(distance2), radius, audibleRadius,
                           caliberName ? caliberName : "?", SonicCrackClassLabel(crackClass), whizSound.c_str(),
                           crackEnabled ? crackSound.c_str() : "off", soundSettings.nearMissCrackMinAudibleRadius,
                           crackDelayMs, crackVolume, whizDelayMs);
            }
        }
        ++played;
    }
    if (g_api) {
        static std::atomic<long> scanLogs{0};
        if (scanLogs.fetch_add(1) < 12) {
            g_api->Log("near-miss scan: path=%.2f m friendly candidates=%d nearest=%.2f m radius=%.2f m",
                       horizontalPath, friendlyCandidates,
                       nearest < 1.0e8f ? std::sqrt(nearest) : -1.0f, radius);
        }
    }
}

inline void* NearestPlayerTo(const g::Vec3& point)
{
    if (!g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_health.Resolved() || !g::Human_humanType.Resolved()) {
        return nullptr;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return nullptr;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    void* best = nullptr;
    float bestDist = 3.0f * 3.0f;
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || !(g::Entity_health(human) > 0.0f) || g::Human_humanType(human) != 0) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float dx = p.x - point.x;
        const float dz = p.z - point.z;
        const float d = dx * dx + dz * dz;
        if (d < bestDist) {
            bestDist = d;
            best = human;
        }
    }
    return best;
}

inline void* DoorSoundShooter(const g::HearingEvent& ev)
{
    if (!g::Human_humanType.Resolved()) {
        return nullptr;
    }
    if (ev.emitter) {
        if (IsHumanEntity(ev.emitter)) {
            return g::Human_humanType(ev.emitter) == 0 ? ev.emitter : nullptr;
        }
    }
    if (ev.source && g::g_pGameServer.Resolved() && g::GetHumanEntity.Resolved()) {
        void* server = *g::g_pGameServer;
        if (server) {
            void* human = g::GetHumanEntity(server, ev.source);
            if (human && IsHumanEntity(human)) {
                return g::Human_humanType(human) == 0 ? human : nullptr;
            }
        }
    }
    // Door/tool sounds carry a door id rather than a human id: use the nearest trooper at the threshold.
    return NearestPlayerTo(ev.position);
}

inline const char* EquippedTemplateName(void* human)
{
    if (!human || !g::Human_equipped.Resolved() || !g::Equipment_template.Resolved()) {
        return nullptr;
    }
    void* item = dk2ml::At<void*>(human, g::Human_equipped.Offset());
    if (!item) {
        return nullptr;
    }
    void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
    return tmpl ? dk2ml::At<const char*>(tmpl, 40) : nullptr;
}

inline bool IsExplosiveTool(void* human)
{
    const char* name = EquippedTemplateName(human);
    return name && (strstr(name, "Charge") || strstr(name, "Explosive") || strstr(name, "Breach"));
}

inline void QueueDoorAmbush(const g::HearingEvent& ev)
{
    if (g_wallPenOwnsAi) {
        return;
    }
    if (!g_config || !g_config->aiCoverReaction || g_config->aiDoorChance <= 0 ||
        !g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() || !g::Entity_health.Resolved() ||
        !g::Human_humanType.Resolved()) {
        return;
    }
    if (!std::isfinite(ev.position.x) || !std::isfinite(ev.position.z) ||
        (std::fabs(ev.position.x) < 0.01f && std::fabs(ev.position.z) < 0.01f)) {
        return;
    }
    void* shooter = DoorSoundShooter(ev);
    if (!shooter) {
        return;
    }
    void* door = DoorForEvent(ev);
    if (!door) {
        return;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return;
    }
    const g::Vec3 doorPos = g::Entity_origin(door);
    float eventRadius = 1.5f;
    const EquipmentSound* sound = EquipmentSoundFor(EquippedTemplateName(shooter));
    if (sound && sound->placing > 0.0f) {
        eventRadius = sound->placing; // audibleSoundRadiusForPlacing (ExplosiveCharge)
    } else if (sound && sound->normal > 0.0f) {
        eventRadius = sound->normal; // audibleSoundRadius (lockpick, crowbar, ...)
    } else if (IsExplosiveTool(shooter)) {
        eventRadius = 1.5f;
    } else if (std::isfinite(ev.radius) && ev.radius > 0.05f) {
        eventRadius = ev.radius;
    }
    const float doorRadius = std::min(static_cast<float>(g_config->aiDoorRadius), eventRadius + 0.5f);
    const float soundRadius = eventRadius;
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || !(g::Entity_health(human) > 0.0f) || g::Human_humanType(human) != 1 ||
            !HasFirearm(human)) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float ddx = p.x - doorPos.x;
        const float ddz = p.z - doorPos.z;
        const float sdx = p.x - ev.position.x;
        const float sdz = p.z - ev.position.z;
        if (ddx * ddx + ddz * ddz > doorRadius * doorRadius ||
            sdx * sdx + sdz * sdz > soundRadius * soundRadius) {
            continue;
        }
        if (RollPercent() >= g_config->aiDoorChance) {
            continue;
        }
        QueueCoverReaction(human, shooter, ev.position, false, true, true);
        if (g_api && g_doorAmbushes.fetch_add(1) < 8) {
            const char* name = g::TemplateName(human);
            g_api->Log("door ambush: %s fires through the door", name ? name : "?");
        }
    }
}

inline int DoorSoundPre(DK2ML_Regs* regs, void*)
{
    auto* ev = dk2ml::Arg<g::HearingEvent*>(regs, 0);
    regs->scratch[0] = 0;
    if (ev && (ev->emitter || ev->source) && g_config && g_config->aiCoverReaction) {
        regs->scratch[0] = reinterpret_cast<uintptr_t>(ev);
    }
    return DK2ML_CALL_ORIGINAL;
}

inline void DoorSoundPost(DK2ML_Regs* regs, void*)
{
    if (!regs->scratch[0] || !g_config || !g_config->aiCoverReaction) {
        return;
    }
    const g::HearingEvent ev = *reinterpret_cast<const g::HearingEvent*>(regs->scratch[0]);
    QueueDoorAmbush(ev);
}

inline int BrainThinkPre(DK2ML_Regs* regs, void*)
{
    if (g_wallPenOwnsAi) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* brain = dk2ml::Arg<void*>(regs, 0);
    if (brain) {
        ProcessCoverReactionFor(dk2ml::At<void*>(brain, 8));
    }
    return DK2ML_CALL_ORIGINAL;
}

inline void BrainThinkPost(DK2ML_Regs* regs, void*)
{
    (void)regs;
}

inline void QueueSuppressionForShot(Shot* shot)
{
    if (g_wallPenOwnsAi) {
        return;
    }
    if (!shot || !g_config || shot->suppressionQueued ||
        (!g_config->aiSuppressOpenAir && shot->crossed <= 0) ||
        shot->crossed > g_config->aiMaxLayers || !shot->owner || !shot->hasMuzzle ||
        !g_config->aiCoverReaction || !g::Human_typeList.Resolved() ||
        !g::Entity_origin.Resolved() || !g::Entity_health.Resolved() || !g::Human_humanType.Resolved() ||
        g::Human_humanType(shot->owner) != 0) {
        return;
    }
    shot->suppressionQueued = true;
    void* list = g::Human_typeList.Address();
    if (!list) {
        return;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || human == shot->owner || !(g::Entity_health(human) > 0.0f) ||
            g::Human_humanType(human) != 1) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const g::Vec3 v{p.x - shot->muzzle.x, p.y - shot->muzzle.y, p.z - shot->muzzle.z};
        const float t = v.x * shot->direction.x + v.y * shot->direction.y + v.z * shot->direction.z;
        if (t < 0.0f || t > static_cast<float>(g_config->aiCoverRange)) {
            continue;
        }
        const float px = v.x - shot->direction.x * t;
        const float py = v.y - shot->direction.y * t;
        const float pz = v.z - shot->direction.z * t;
        if (px * px + py * py + pz * pz > 1.5f * 1.5f) {
            continue;
        }
        QueueCoverReaction(human, shot->owner, shot->muzzle, true);
    }
}

inline bool SupportLineClear(Trace& trace, void* from, void* to, float distance)
{
    if (!from || !to || !g::Raycast.Resolved() || !g::Entity_origin.Resolved()) {
        return false;
    }
    const g::Vec3 a = g::Entity_origin(from);
    const g::Vec3 b = g::Entity_origin(to);
    g::Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
    const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 0.1f) {
        return true;
    }
    d.x /= len;
    d.y /= len;
    d.z /= len;
    g::RaycastParams params = trace.params;
    params.origin = a;
    params.unitDir = d;
    params.distance = distance;
    params.filterUser = reinterpret_cast<void*>(static_cast<intptr_t>(-1));
    static thread_local g::RaycastResult hits[MAX_HITS];
    int found = 0;
    {
        ++g_probing;
        found = g::Raycast(trace.world, &params, hits, MAX_HITS);
        --g_probing;
    }
    for (int i = 0; i < found; ++i) {
        const g::RaycastResult& h = hits[i];
        if (!h.entity || h.entity == from || h.entity == to || h.distance < 0.05f ||
            h.distance >= distance - 0.05f) {
            continue;
        }
        if (IsBlockingForShot(h, trace.shot)) {
            return false;
        }
    }
    return true;
}

inline void QueueNearbySupport(Shot* shot, Trace& trace)
{
    if (!shot || shot->supportQueued || !shot->hitEnemy || shot->crossed <= 0 || !shot->owner ||
        !shot->hasMuzzle || !g_config || !g_config->aiCoverReaction || g_config->aiSupportChance <= 0 ||
        !g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() || !g::Entity_health.Resolved() ||
        !g::Human_humanType.Resolved() || g::Human_humanType(shot->owner) != 0) {
        return;
    }
    shot->supportQueued = true;
    const g::Vec3 center = g::Entity_origin(shot->hitEnemy);
    const float radius = static_cast<float>(g_config->aiSupportRadius);
    void* list = g::Human_typeList.Address();
    if (!list) {
        return;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || human == shot->hitEnemy || human == shot->owner || !(g::Entity_health(human) > 0.0f) ||
            g::Human_humanType(human) != 1) {
            continue;
        }
        const g::Vec3 p = g::Entity_origin(human);
        const float dx = p.x - center.x;
        const float dy = p.y - center.y;
        const float dz = p.z - center.z;
        if (dx * dx + dy * dy + dz * dz > radius * radius) {
            continue;
        }
        if (!SupportLineClear(trace, shot->hitEnemy, human,
                              std::sqrt(dx * dx + dy * dy + dz * dz))) {
            continue;
        }
        if (RollPercent() >= g_config->aiSupportChance) {
            continue;
        }
        QueueCoverReaction(human, shot->owner, shot->muzzle, false, true);
    }
}

inline int DetectEnemyVipPath(Trace& trace, int count, bool deferToPrimary = false);
inline bool IsEnemyVip(void* entity);

// Scatter the reflected ray inside a small 2D cone around itself. Two perpendicular tangent axes are randomised
// independently, so the deviation is genuinely 3D (not just an elevation angle from rotating around the wall normal).
inline g::Vec3 JitterRicochetDirection(const g::Vec3& direction, const g::Vec3& surfaceNormal)
{
    if (!g_config || !(g_config->ricochetAngleJitterDeg > 0.0f)) {
        return direction;
    }
    const float dl = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (!(dl > 0.0001f)) {
        return direction;
    }
    const g::Vec3 d{direction.x / dl, direction.y / dl, direction.z / dl};
    const float nl = std::sqrt(surfaceNormal.x * surfaceNormal.x + surfaceNormal.y * surfaceNormal.y +
                               surfaceNormal.z * surfaceNormal.z);
    const g::Vec3 n = nl > 0.0001f
        ? g::Vec3{surfaceNormal.x / nl, surfaceNormal.y / nl, surfaceNormal.z / nl}
        : g::Vec3{0.0f, 0.0f, 0.0f};
    const float away = d.x * n.x + d.y * n.y + d.z * n.z;
    // A stable tangent basis around the reflected ray; the two scatter axes are perpendicular to the ray.
    const g::Vec3 helper = std::fabs(d.y) < 0.9f ? g::Vec3{0.0f, 1.0f, 0.0f} : g::Vec3{1.0f, 0.0f, 0.0f};
    g::Vec3 u{d.y * helper.z - d.z * helper.y, d.z * helper.x - d.x * helper.z, d.x * helper.y - d.y * helper.x};
    const float ul = std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z);
    if (!(ul > 0.0001f)) {
        return direction;
    }
    u.x /= ul;
    u.y /= ul;
    u.z /= ul;
    const g::Vec3 v{d.y * u.z - d.z * u.y, d.z * u.x - d.x * u.z, d.x * u.y - d.y * u.x};
    const float jitterDeg = std::max(0.0f, std::min(10.0f, g_config->ricochetAngleJitterDeg));
    // Reject the rare samples that would cross to the wall side at very shallow angles.
    for (int attempt = 0; attempt < 4; ++attempt) {
        const float radius = std::sqrt(static_cast<float>(NextRandom()) / 4294967296.0f) * jitterDeg *
                             0.01745329252f;
        const float azimuth = static_cast<float>(NextRandom()) / 4294967296.0f * 6.28318530718f;
        const float ca = std::cos(azimuth);
        const float sa = std::sin(azimuth);
        const float cr = std::cos(radius);
        const float sr = std::sin(radius);
        g::Vec3 out{d.x * cr + (u.x * ca + v.x * sa) * sr, d.y * cr + (u.y * ca + v.y * sa) * sr,
                    d.z * cr + (u.z * ca + v.z * sa) * sr};
        const float len = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z);
        if (!(len > 0.0001f)) {
            continue;
        }
        out.x /= len;
        out.y /= len;
        out.z /= len;
        if (nl > 0.0001f) {
            const float newAway = out.x * n.x + out.y * n.y + out.z * n.z;
            if ((away > 0.0f && newAway <= 0.0f) || (away < 0.0f && newAway >= 0.0f)) {
                continue;
            }
        }
        return out;
    }
    return direction;
}

// Ricochet chance rises linearly from 0% at ricochetAngle to 100% at ricochetAngleMax.
inline float RicochetChanceForAngle(float angle, int material, float ricochetScale)
{
    if (!g_config) {
        return 0.0f;
    }
    const float start = static_cast<float>(g_config->ricochetAngle);
    const float end = std::max(start, static_cast<float>(g_config->ricochetAngleMax));
    float chance = 0.0f;
    if (angle <= start) {
        chance = 0.0f;
    } else if (angle >= end) {
        chance = 1.0f;
    } else {
        chance = (angle - start) / (end - start);
    }
    if (material >= 0 && material < cfg::MAT_COUNT) {
        chance += g_config->ricochetMaterialBonus[material] / 100.0f;
    }
    chance = std::max(0.0f, std::min(1.0f, chance));
    return std::max(0.0f, std::min(1.0f, chance * ricochetScale));
}

inline bool RollRicochetForAngle(float angle, int material, float ricochetScale, float* chanceOut,
                                 float* rollOut)
{
    *chanceOut = 0.0f;
    *rollOut = 0.0f;
    if (!g_config || !g_config->ricochet) {
        return false;
    }
    const float chance = RicochetChanceForAngle(angle, material, ricochetScale);
    *chanceOut = chance;
    if (chance <= 0.0f) {
        return false;
    }
    if (chance >= 1.0f) {
        return true;
    }
    const float roll = static_cast<float>(NextRandom()) / 4294967296.0f;
    *rollOut = roll;
    return roll < chance;
}

// A direct hit by a ricochet uses the configured fraction of the round's damage and armour penetration.
// It then goes through the normal armour/damage entry, so friendly targets follow the same rules.
inline void ApplyRicochetHumanDamage(Shot* shot, const g::Vec3& origin, const g::Vec3& direction,
                                     const g::RaycastResult& hit)
{
    if (!shot || !hit.entity || !g_config || !g::TakeDamage.Resolved()) {
        return;
    }
    const float damageFraction = std::max(0.0f, std::min(2.0f, g_config->ricochetDamageFraction));
    const float penetrationFraction = std::max(0.0f, std::min(2.0f, g_config->ricochetPenetrationFraction));
    const float basePen = AmmoApForRule(shot->ammo, hit.distance) * shot->penetrationAttenuation;
    const float bounceAp = basePen * penetrationFraction;
    float amount = static_cast<float>(g_config->ricochetDamageBase);
    const float bulletDamage = g::AmmoDamageAt(shot->ammo, hit.distance);
    if (bulletDamage > 0.0f) {
        amount = bulletDamage * damageFraction;
    }
    amount *= shot->attenuation;
    unsigned char dmg[104] = {};
    dk2ml::At<float>(dmg, g::Damage_damage.Offset()) = amount;
    dk2ml::At<int32_t>(dmg, g::Damage_type.Offset()) = static_cast<int32_t>(g::DamageBullet.Get());
    if (g::Damage_critChance.Resolved()) {
        dk2ml::At<float>(dmg, g::Damage_critChance.Offset()) =
            std::max(0.0f, std::min(100.0f, g_config->ricochetCritChance));
    }
    if (g::Damage_ap.Resolved()) {
        dk2ml::At<int32_t>(dmg, g::Damage_ap.Offset()) = static_cast<int32_t>(bounceAp + 0.5f);
    }
    if (g::Damage_pOwner.Resolved()) {
        dk2ml::At<void*>(dmg, g::Damage_pOwner.Offset()) = shot->owner;
    }
    if (g::Damage_suppressionScale.Resolved()) {
        dk2ml::At<float>(dmg, g::Damage_suppressionScale.Offset()) = 1.0f;
    }
    dk2ml::At<g::Vec3>(dmg, g::Damage_hitPos.Offset()) = hit.position;
    dk2ml::At<g::Vec3>(dmg, g::Damage_fromPos.Offset()) = origin;
    dk2ml::At<g::Vec3>(dmg, g::Damage_fromDir.Offset()) = direction;
    // RememberArmorContext reads shot->penetrationAttenuation while this direct damage call runs. Scale it for
    // the nested call only, so the armor module uses the same ricochet penetration without permanently
    // changing the shot state for later checks.
    const float savedPenetration = shot->penetrationAttenuation;
    shot->penetrationAttenuation = savedPenetration * penetrationFraction;
    g::TakeDamage(hit.entity, dmg);
    shot->penetrationAttenuation = savedPenetration;
    if (g_api) {
        static std::atomic<long> logs{0};
        if (logs.fetch_add(1) < 16) {
            const char* name = g::TemplateName(hit.entity);
            g_api->Log("ricochet hit: %s damage=%.2f ap=%.1f (damage %.0f%%, penetration %.0f%%)",
                       name ? name : "?", amount, bounceAp, damageFraction * 100.0f,
                       penetrationFraction * 100.0f);
        }
    }
}

inline g::Vec3 ReferenceShotDirection(const Shot* shot, const Trace& trace, const g::Vec3& hitPoint)
{
    const g::Vec3 origin = shot && shot->hasMuzzle ? shot->muzzle : trace.params.origin;
    g::Vec3 dir{hitPoint.x - origin.x, hitPoint.y - origin.y, hitPoint.z - origin.z};
    float len2 = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (!(len2 > 0.000001f)) {
        dir = trace.params.unitDir;
        len2 = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    }
    if (!(len2 > 0.000001f)) {
        return g::Vec3{0.0f, 0.0f, 0.0f};
    }
    const float inv = 1.0f / std::sqrt(len2);
    return g::Vec3{dir.x * inv, dir.y * inv, dir.z * inv};
}

inline void PushStoppedImpactFx(const g::Vec3& hitPoint, g::Vec3 normal, const g::Vec3& incoming, int material)
{
    g::Vec3 point = hitPoint;
    if (!(incoming.x * incoming.x + incoming.y * incoming.y + incoming.z * incoming.z > 0.5f)) {
        PushFx(material, point, normal, true);
        return;
    }
    // Entry-side effects face back along the shot, mirrored from the exit direction. The outward normal is only
    // used to lift the spawn position off the surface.
    if (normal.x * incoming.x + normal.y * incoming.y + normal.z * incoming.z > 0.0f) {
        normal = g::Vec3{-normal.x, -normal.y, -normal.z};
    }
    const float nl = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    if (nl > 0.0001f) {
        point.x += normal.x / nl * 0.015f;
        point.y += normal.y / nl * 0.015f;
        point.z += normal.z / nl * 0.015f;
    }
    PushFx(material, point, g::Vec3{-incoming.x, -incoming.y, -incoming.z}, true);
}

inline void PushBlockedImpactFx(Shot* shot, const Trace& trace, int index, int material)
{
    const g::Vec3 point = trace.out[index].position;
    PushStoppedImpactFx(point, trace.out[index].normal, ReferenceShotDirection(shot, trace, point), material);
}

inline void Apply(Trace& trace, int* count)
{
    Shot* shot = trace.shot;
    if (!shot || !Enabled() || *count <= 0) {
        if (*count <= 0) {
            TraceReport(trace, *count, "shot ray with no hits");
        }
        return;
    }
    if (g_config->preserveBreacherDoors && shot->breacherDoorShot) {
        if (g_seenBreacherSkip.fetch_add(1) < 8 && g_api) {
            const char* name = g::TemplateName(shot->owner);
            g_api->Log("breacher door shot: FHB bullet penetration skipped for %s", name ? name : "?");
        }
        return;
    }
    if (!ValidHits(trace.out, *count, trace.capacity, trace.params.distance)) {
        TraceReport(trace, *count, "hit list failed validation");
        return;
    }
    if (shot->coverEndDistance <= 0.0f) {
        shot->coverEndDistance = trace.params.distance;
    }

    // Geometry configured as "pass" (door frames, trim) is dropped from the list, so it neither blocks the shot nor
    // counts as a surface to penetrate.
    {
        int kept = 0;
        for (int i = 0; i < *count; ++i) {
            const char* name = g::TemplateName(trace.out[i].entity);
            if (name && g_config->SurfaceMaterial(name) == cfg::MAT_PASS) {
                if (g_seenPass.fetch_add(1) < 6) {
                    g_api->Log("pass-through geometry removed from the shot: %s", name);
                }
                continue;
            }
            if (kept != i) {
                trace.out[kept] = trace.out[i];
            }
            ++kept;
        }
        if (kept != *count) {
            *count = kept;
        }
    }
    cfg::Settings& settings = *g_config;
    const int limit = settings.Limit(shot->caliber);
    const float ricochetScale =
        shot->caliber >= 0 && shot->caliber < static_cast<int>(settings.calibers.size())
            ? settings.calibers[shot->caliber].ricochetScale
            : 1.0f;

    for (int depth = 0; depth < limit; ++depth) {
        const int index = FirstBlocking(trace.out, *count, shot);
        if (index < 0) {
            TraceReport(trace, *count, "no blocking hit");
            break;
        }
        // A wall/object behind a body is secondary feedback: lower it so the flesh/armor hit cue stays audible.
        const bool afterHuman = shot->passedHumanForSound || TraceHasHumanBefore(trace, index);
        void* surface = trace.out[index].entity;
        if (!surface) {
            break;
        }
        const char* name = g::TemplateName(surface);
        const int material = settings.SurfaceMaterial(name);
        if (shot->crossed == 1 && shot->coverEndDistance >= trace.params.distance) {
            shot->coverEndDistance = trace.out[index].distance; // first blocker after the one crossed surface
        }
        if (material == cfg::MAT_HUMAN) {
            TraceReport(trace, *count, "blocking hit is a body");
            break;
        }
        if (material == cfg::MAT_NONE) {
            // An unregistered solid prop (car, crate, furniture) can still ricochet: resolve the angle here and bounce
            // instead of simply stopping the shot.
            PlayMaterialSound(material, trace.out[index].position, afterHuman);
            const g::Vec3 bn = trace.out[index].normal;
            const float bnLength = std::sqrt(bn.x * bn.x + bn.y * bn.y + bn.z * bn.z);
            const g::Vec3 bOrigin = shot->hasMuzzle ? shot->muzzle : trace.params.origin;
            g::Vec3 bd{trace.out[index].position.x - bOrigin.x, trace.out[index].position.y - bOrigin.y,
                       trace.out[index].position.z - bOrigin.z};
            const float bdLength = std::sqrt(bd.x * bd.x + bd.y * bd.y + bd.z * bd.z);
            if (bnLength > 0.0001f && bdLength > 0.0001f) {
                const float ux = bn.x / bnLength;
                const float uy = bn.y / bnLength;
                const float uz = bn.z / bnLength;
                const float dx = bd.x / bdLength;
                const float dy = bd.y / bdLength;
                const float dz = bd.z / bdLength;
                float dotProduct = dx * ux + dy * uy + dz * uz;
                if (dotProduct < 0.0f) {
                    dotProduct = -dotProduct;
                }
                const float bounceAngle = std::acos(dotProduct > 1.0f ? 1.0f : dotProduct) * 57.2957795f;
                float bounceChance = 0.0f;
                float bounceRoll = 0.0f;
                const bool bounces =
                    RollRicochetForAngle(bounceAngle, cfg::MAT_NONE, ricochetScale, &bounceChance, &bounceRoll);
                if (g_config->debug && g_ricochets.load() < 20) {
                    g_api->Log("impact angle %.1f deg on prop %s (ricochet %.0f%% over %d-%d deg, roll %.3f)",
                               bounceAngle, name ? name : "?", bounceChance * 100.0f, g_config->ricochetAngle,
                               g_config->ricochetAngleMax, bounceRoll);
                }
                if (bounces) {
                    const g::Vec3 bPoint = trace.out[index].position;
                    const float fxDn = dx * ux + dy * uy + dz * uz;
                    g::Vec3 fxDir{dx - 2.0f * fxDn * ux, dy - 2.0f * fxDn * uy, dz - 2.0f * fxDn * uz};
                    const float fxLength =
                        std::sqrt(fxDir.x * fxDir.x + fxDir.y * fxDir.y + fxDir.z * fxDir.z);
                    if (fxLength > 0.0001f) {
                        fxDir.x /= fxLength;
                        fxDir.y /= fxLength;
                        fxDir.z /= fxLength;
                    } else {
                        fxDir = g::Vec3{ux, uy, uz};
                    }
                    PushFx(cfg::MAT_METAL,
                           g::Vec3{bPoint.x + fxDir.x * 0.015f, bPoint.y + fxDir.y * 0.015f,
                                   bPoint.z + fxDir.z * 0.015f},
                           fxDir);
                    PlaySoundEvent(g_config->sounds.ricochet, bPoint);
                    if (g_config->ricochetDamage) {
                        const float dn = dx * ux + dy * uy + dz * uz;
                        g::Vec3 bounced{dx - 2.0f * dn * ux, dy - 2.0f * dn * uy, dz - 2.0f * dn * uz};
                        const float bounceLength =
                            std::sqrt(bounced.x * bounced.x + bounced.y * bounced.y + bounced.z * bounced.z);
                        if (bounceLength > 0.0001f) {
                            bounced.x /= bounceLength;
                            bounced.y /= bounceLength;
                            bounced.z /= bounceLength;
                            bounced = JitterRicochetDirection(bounced, bn);
                            g::RaycastParams params = trace.params;
                            params.origin = g::Vec3{bPoint.x + bounced.x * 0.03f, bPoint.y + bounced.y * 0.03f,
                                                    bPoint.z + bounced.z * 0.03f};
                            params.unitDir = bounced;
                            params.distance = shot->hasRangeLimit
                                ? std::max(0.0f, shot->rangeLimit - trace.out[index].distance - 0.03f)
                                : 80.0f;
                            g::RaycastResult bounceHits[MAX_HITS];
                            int found = 0;
                            {
                                ++g_probing;
                                found = g::Raycast(trace.world, &params, bounceHits, MAX_HITS);
                                --g_probing;
                            }
                            {
                                Trace bounceTrace{};
                                bounceTrace.world = trace.world;
                                bounceTrace.params = params;
                                bounceTrace.out = bounceHits;
                                bounceTrace.capacity = MAX_HITS;
                                bounceTrace.shot = shot;
                                found = DetectEnemyVipPath(bounceTrace, found, true);
                            }
                            if (shot->tracerTemplate && g_config->ricochetTracer) {
                                float tracerDistance = params.distance;
                                for (int k = 0; k < found; ++k) {
                                    if (bounceHits[k].entity && IsBlockingForShot(bounceHits[k], shot)) {
                                        tracerDistance = bounceHits[k].distance;
                                        break;
                                    }
                                }
                                PushTracer(shot->tracerTemplate, shot->tracerTemplateName, params.origin,
                                           g::Vec3{bounced.x * tracerDistance, bounced.y * tracerDistance,
                                                   bounced.z * tracerDistance});
                            }
                            for (int b = 0; b < found; ++b) {
                                if (!bounceHits[b].entity) {
                                    continue;
                                }
                                const char* bounceName = g::TemplateName(bounceHits[b].entity);
                                if (IsEnemyVip(bounceHits[b].entity)) {
                                    break;
                                }
                                if (settings.SurfaceMaterial(bounceName) == cfg::MAT_HUMAN && g::TakeDamage.Resolved()) {
                                    ApplyRicochetHumanDamage(shot, bPoint, bounced, bounceHits[b]);
                                    break;
                                }
                                if (IsBlockingForShot(bounceHits[b], shot)) {
                                    // The bounce ray is simulated separately, so this is the only visual feedback at
                                    // the far point where the reflected bullet stops.
                                    PushStoppedImpactFx(bounceHits[b].position, bounceHits[b].normal, bounced,
                                                        cfg::MAT_METAL);
                                    break;
                                }
                            }
                        }
                    }
                    if (g_ricochets.fetch_add(1) < 12) {
                        g_api->Log("ricochet on prop: %s at %.1f deg (chance=%.0f%%, roll=%.3f, range=%d-%d)",
                                   name ? name : "?", bounceAngle, bounceChance * 100.0f, bounceRoll,
                                   g_config->ricochetAngle, g_config->ricochetAngleMax);
                    }
                    break;
                }
            }
            TraceReport(trace, *count, "blocking hit is not a penetrable surface");
            break;
        }
        const int chance = settings.Chance(shot->caliber, material, depth);

        // A hit close to grazing is deflected instead of pierced: the angle between the surface normal and the shot
        // direction is too large for the bullet to go through. A normal that is missing or not unit length tells us
        // nothing, so such a hit is never turned into a ricochet.
        {
            const g::Vec3 n = trace.out[index].normal;
            // The direction of the shot: from the muzzle when it was captured, otherwise from the ray origin. Both are
            // normalised; the ray parameters' own unitDir proved to be a stale value here.
            const g::Vec3 origin = shot->hasMuzzle ? shot->muzzle : trace.params.origin;
            g::Vec3 d = g::Vec3{trace.out[index].position.x - origin.x, trace.out[index].position.y - origin.y,
                                trace.out[index].position.z - origin.z};
            float dLength = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (dLength < 0.0001f) {
                d = trace.params.unitDir;
                dLength = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            }
            if (dLength > 0.0001f) {
                d.x /= dLength;
                d.y /= dLength;
                d.z /= dLength;
            }
            const float normalLength = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            // Use the normal even when it is not unit length: normalise it instead of dropping the ricochet.
            const float nx = normalLength > 0.0001f ? n.x / normalLength : 0.0f;
            const float ny = normalLength > 0.0001f ? n.y / normalLength : 0.0f;
            const float nz = normalLength > 0.0001f ? n.z / normalLength : 0.0f;
            const float dot = nx * d.x + ny * d.y + nz * d.z;
            const float facing = dot < 0.0f ? -dot : dot;
            const float angle = std::acos(facing > 1.0f ? 1.0f : facing) * 57.2957795f;
            const bool validNormal = normalLength > 0.0001f;
            float ricochetChance = 0.0f;
            float ricochetRoll = 0.0f;
            const bool bounces =
                validNormal && material != cfg::MAT_GLASS &&
                RollRicochetForAngle(angle, material, ricochetScale, &ricochetChance, &ricochetRoll);
            if (g_config->debug && g_ricochets.load() < 20) {
                g_api->Log("impact angle %.1f deg on %s (ricochet %.0f%% over %d-%d deg, roll %.3f, normal %.2f)",
                           angle, name ? name : "?", ricochetChance * 100.0f, g_config->ricochetAngle,
                           g_config->ricochetAngleMax, ricochetRoll, normalLength);
            }
            if (bounces) {
                // A ricochet kicks up one metal spark burst instead of the single impact puff. The Hit_Metal template
                // already contains multiple sparks, so only one PushFx call is needed here.
                // Ricochet sparks stay metallic for every penetrable material; glass never reaches this branch
                // because it is forced to pass through, and PushFx itself also rejects MAT_GLASS.
                const int sparkFx = cfg::MAT_METAL;
                const g::Vec3 point = trace.out[index].position;
                const float reflectDn = d.x * nx + d.y * ny + d.z * nz;
                g::Vec3 ricochetDir{d.x - 2.0f * reflectDn * nx, d.y - 2.0f * reflectDn * ny,
                                    d.z - 2.0f * reflectDn * nz};
                const float reflectLength =
                    std::sqrt(ricochetDir.x * ricochetDir.x + ricochetDir.y * ricochetDir.y +
                              ricochetDir.z * ricochetDir.z);
                const bool hasReflected = reflectLength > 0.0001f;
                if (hasReflected) {
                    ricochetDir.x /= reflectLength;
                    ricochetDir.y /= reflectLength;
                    ricochetDir.z /= reflectLength;
                }
                // Ricochet sparks are oriented by the hit surface normal. The reflected direction is only used for
                // continuing the simulated ricochet ray, not for rotating the spark burst.
                // Both directions need feedback: the entry dust below faces the incoming side, while this metal
                // spark burst faces the reflected outgoing direction.
                const g::Vec3 bounceFxDir = hasReflected ? ricochetDir : g::Vec3{nx, ny, nz};
                PushFx(sparkFx, point, bounceFxDir);
                PushFx(sparkFx, point, g::Vec3{-d.x, -d.y, -d.z});
                // Native center hit particles are suppressed, so the ricochet branch also needs the single-burst
                // entry impact dust before it breaks out of the penetration path.
                PushBlockedImpactFx(shot, trace, index, material);
                PlaySoundEvent(g_config->sounds.ricochet, point);
                // Real ricochet: continue along the reflected direction as our own ray and deal damage there.
                if (g_config->ricochetDamage && hasReflected) {
                    g::Vec3 bounced = JitterRicochetDirection(ricochetDir, g::Vec3{nx, ny, nz});
                        g::RaycastParams params = trace.params;
                        params.origin = g::Vec3{point.x + bounced.x * 0.03f, point.y + bounced.y * 0.03f,
                                                point.z + bounced.z * 0.03f};
                        params.unitDir = bounced;
                        params.distance = shot->hasRangeLimit
                            ? std::max(0.0f, shot->rangeLimit - trace.out[index].distance - 0.03f)
                            : 80.0f;
                        g::RaycastResult bounceHits[MAX_HITS];
                        int found = 0;
                        {
                            ++g_probing;
                            found = g::Raycast(trace.world, &params, bounceHits, MAX_HITS);
                            --g_probing;
                        }
                        {
                            Trace bounceTrace{};
                            bounceTrace.world = trace.world;
                            bounceTrace.params = params;
                            bounceTrace.out = bounceHits;
                            bounceTrace.capacity = MAX_HITS;
                            bounceTrace.shot = shot;
                            found = DetectEnemyVipPath(bounceTrace, found, true);
                        }
                        if (shot->tracerTemplate && g_config->ricochetTracer) {
                            float tracerDistance = params.distance;
                            for (int k = 0; k < found; ++k) {
                                if (bounceHits[k].entity && IsBlockingForShot(bounceHits[k], shot)) {
                                    tracerDistance = bounceHits[k].distance;
                                    break;
                                }
                            }
                            PushTracer(shot->tracerTemplate, shot->tracerTemplateName, params.origin,
                                       g::Vec3{bounced.x * tracerDistance, bounced.y * tracerDistance,
                                               bounced.z * tracerDistance});
                        }
                        for (int i = 0; i < found; ++i) {
                            if (!bounceHits[i].entity) {
                                continue;
                            }
                            const char* bounceName = g::TemplateName(bounceHits[i].entity);
                            const int bounceMaterial = settings.SurfaceMaterial(bounceName);
                            const bool bounceVip = IsEnemyVip(bounceHits[i].entity);
                            if (bounceVip) {
                                // VIP damage is deferred and inserted into the primary trace for the native processor.
                                break;
                            }
                            if (bounceMaterial == cfg::MAT_HUMAN && g::TakeDamage.Resolved()) {
                                ApplyRicochetHumanDamage(shot, point, bounced, bounceHits[i]);
                                break;
                            }
                            if (IsBlockingForShot(bounceHits[i], shot)) {
                                // The bounce ray is simulated separately, so this is the only visual feedback at the
                                // far point where the reflected bullet stops.
                                PushStoppedImpactFx(bounceHits[i].position, bounceHits[i].normal, bounced,
                                                    bounceMaterial);
                                break;
                            }
                        }
                }
                ++shot->obstacles;
                if (g_ricochets.fetch_add(1) < 12) {
                    g_api->Log("ricochet: %s at %.1f deg (chance=%.0f%%, roll=%.3f, range=%d-%d)",
                               name ? name : "?", angle, ricochetChance * 100.0f, ricochetRoll,
                               g_config->ricochetAngle, g_config->ricochetAngleMax);
                }
                TraceReport(trace, *count, "ricochet: too steep an angle");
                break;
            }
        }

        // Enough bullets of this caliber break the surface. Only wood breaks: metal doors, gates and fences stay intact
        // no matter how many rounds hit them, and walls are not broken either.
        const int breakShots = settings.BreakShots(shot->caliber);
        const bool breacherShotgun = shot->breacherDoorShot;
        if (breakShots > 0 && material == cfg::MAT_WOOD &&
            !(g_config->preserveBreacherDoors && breacherShotgun)) {
            DamageTrack* track = TrackFor(surface);
            track->shots += 1.0f;
            if (track->shots >= static_cast<float>(breakShots)) {
                track->shots = 0.0f;
                if (g_breaks.fetch_add(1) < 12) {
                    g_api->Log("surface broken: %s after %d shot(s) (%s) [%s]", name ? name : "?", breakShots,
                               settings.calibers[shot->caliber].name.c_str(),
                               settings.breakAction ? "game damage path" : "log only");
                }
                BreakSurface(surface, trace.out[index]);
            }
        }
        // Walls: only full-power rifle rounds cut a breach, and only through a thin wall (fences are their own, thicker
        // material). A small explosive-type hit at the impact point leaves a hole instead of removing the segment.
        const int wallBreak = settings.WallBreakShots(shot->caliber);
        // break_walls and wall_breach_area are both master gates: if either is off, FHB must not breach walls.
        // The old immediate per-wall counter was removed because disabling wall breaching used to fall back to it.
        if (material == cfg::MAT_WALL && g_config->breakWalls && g_config->wallBreachArea && wallBreak > 0) {
            RecordWallBreachHit(surface, trace.out[index].position, trace.out[index].normal, shot->caliber,
                                wallBreak, name, trace.world, trace.params);
        }
        if (chance <= 0) {
            // Keep the mod's single-burst entry effect in addition to the native center hit particles.
            PushBlockedImpactFx(shot, trace, index, material);
            PlayMaterialSound(material, trace.out[index].position, afterHuman);
            TraceReport(trace, *count, "chance is 0 for this caliber");
            break;
        }
        g_checks.fetch_add(1);
        if (chance < 100 && RollPercent() >= chance) {
            Debug("blocked by %s (stage %d, %d%%)", name ? name : "?", depth + 1, chance);
            // Keep the mod's single-burst entry effect in addition to the native center hit particles.
            PushBlockedImpactFx(shot, trace, index, material);
            PlayMaterialSound(material, trace.out[index].position, afterHuman);
            TraceReport(trace, *count, "chance roll failed");
            *count = index + 1; // nothing behind the surface is reachable any more
            break;
        }

        const float entryDistance = trace.out[index].distance;
        const g::Vec3 entryPoint = trace.out[index].position;
        g::Vec3 entryNormal = trace.out[index].normal;
        const g::Vec3 direction = trace.params.unitDir;
        g::Vec3 exit{};
        if (!PassWall(trace, count, index, &exit)) {
            Debug("could not trace past %s at %.2f", name ? name : "?", entryDistance);
            static std::atomic<long> outerBlockedLog{0};
            if (g_api && outerBlockedLog.fetch_add(1) < 8) {
                g_api->Log("blocked at %s %.2f m: could not trace past the surface (no exit hit behind it)",
                           name ? name : "?", entryDistance);
            }
            TraceReport(trace, *count, "could not trace past the surface");
            // An outer map wall may have no collision geometry behind its entry face. PassWall cannot find an exit
            // point there, so keep the round stopped and show the same entry feedback as any other blocked hit.
            PushBlockedImpactFx(shot, trace, index, material);
            PlayMaterialSound(material, entryPoint, afterHuman);
            break;
        }
        // PassWall re-traced the tail with the game's raycast, which never returns dead humans: put the recently dead
        // bodies behind the crossed surface back into the hit list.
        *count = InjectDeadBodyHits(trace, *count);
        // Visible effect on both faces of the surface, using the game's own hit particles.
        if (entryNormal.x * direction.x + entryNormal.y * direction.y + entryNormal.z * direction.z > 0.0f) {
            entryNormal.x = -entryNormal.x;
            entryNormal.y = -entryNormal.y;
            entryNormal.z = -entryNormal.z;
        }
    // Mod entry dust uses the single-emitter template; native impact particles still provide the center burst.
    PushFx(material, g::Vec3{entryPoint.x + entryNormal.x * 0.015f, entryPoint.y + entryNormal.y * 0.015f,
                             entryPoint.z + entryNormal.z * 0.015f},
           g::Vec3{-direction.x, -direction.y, -direction.z}, true);
        PushFx(material, g::Vec3{exit.x + direction.x * 0.025f, exit.y + direction.y * 0.025f,
                                 exit.z + direction.z * 0.025f},
               direction);
        PlayMaterialSound(material, entryPoint, afterHuman);
        ++shot->obstacles;
        g_passed.fetch_add(1);
        if (g_seenCross.fetch_add(1) == 0) {
            g_api->Log("first surface crossed: %s (stage %d) at %.2f m", name ? name : "?", depth + 1, entryDistance);
        }
        // Damage falls with every surface crossed: the layer index picks the value from the material's list.
        const float factor = settings.AttenuationAt(material, shot->crossed);
        const float penetrationKept = settings.PenetrationAttenuationAt(material, shot->crossed);
        const float critFactor = (chance >= 100 || chance <= 0) ? 1.0f : static_cast<float>(chance) / 100.0f;
        shot->critAttenuation *= critFactor;
        ++shot->crossed;
        if (factor > 0.0f && factor < 1.0f) {
            shot->attenuation = factor;
            if (shot->attenuation < 0.05f) {
                shot->attenuation = 0.05f;
            }
        }
        if (penetrationKept < shot->penetrationAttenuation) {
            shot->penetrationAttenuation = penetrationKept;
        }
        AddDamageStep(shot, entryDistance, shot->attenuation);
        MarkBehind(shot, trace.out, *count, entryDistance, shot->attenuation, shot->critAttenuation,
                   shot->penetrationAttenuation);
        Debug("crossed %s (stage %d) at %.2f; damage now %.0f%%", name ? name : "?", depth + 1, entryDistance,
              shot->attenuation * 100.0f);
    }

    // Human bodies, nearest first: every body gets its own roll and its own damage loss. Mode 1 rolls once per shot
    // through the game's own flag; mode 2 also marks each hit's blocking state so a game that stops at blocking hits
    // can be steered, and still sets the flag so a game that only honours the flag behaves as before.
    if (settings.humanMode != 0) {
        const int mode = settings.humanMode;
        const int caliber = shot->caliber;
        const float bodyLoss = settings.AttenuationAt(cfg::MAT_HUMAN, 0);
        int bodyHits[8] = {0};
        int bodyCount = 0;

        for (int i = 0; i < *count && bodyCount < 8; ++i) {
            g::RaycastResult& hit = trace.out[i];
            if (!hit.entity) {
                continue;
            }
            const char* name = g::TemplateName(hit.entity);
            // Only a human has an inventory at the human offsets: check the material first, otherwise reading the
            // equipped item on a wall or a prop would walk past the end of the object.
            if (settings.SurfaceMaterial(name) != cfg::MAT_HUMAN) {
                if (IsBlockingForShot(hit, shot)) {
                    break; // a surface ends the line
                }
                continue;
            }
            const bool deadBody = g::Entity_health.Resolved() && !(g::Entity_health(hit.entity) > 0.0f);
            if (!shot->hitEnemy && shot->crossed > 0 && g::Human_humanType.Resolved() && !deadBody &&
                g::Human_humanType(hit.entity) == 1) {
                shot->hitEnemy = hit.entity;
                shot->hitEnemyPos = hit.position;
            }
            // Body armour beats the round: it stops at the body instead of passing through it.
            // A dead body is only the lingering human material; its equipment is not consulted.
            const bool enemyVip = !deadBody && IsEnemyVip(hit.entity);
            const int armorLevel = (deadBody || enemyVip) ? -1 : BodyArmorProtection(hit.entity);
            if (g_config->debug && g_seenBody.load() < 300) {
                const long n = g_seenBody.fetch_add(1);
                if (n < 12) {
                    g_api->Log("human hit: %s armour=%d ap=%.1f", name ? name : "?", armorLevel,
                               AmmoApForRule(shot->ammo, hit.distance) * shot->penetrationAttenuation);
                }
            }
            if (armorLevel >= 0) {
                const float ap = AmmoApForRule(shot->ammo, hit.distance) * shot->penetrationAttenuation;
                if (ap <= static_cast<float>(armorLevel)) {
                    bodyHits[bodyCount++] = i; // keep surface retention on the armour-blocked body
                    RecordHumanStop(trace.params.origin, trace.params.unitDir, hit.distance, hit.entity);
                    EndTraceAt(trace, count, i + 1); // the body ends the line, nothing behind it is reachable
                    break; // equal protection already stops the round, as in vanilla
                }
            }
            const int chance = settings.HumanChanceAt(caliber, bodyCount);
            if (chance < 0) {
                break; // "vanilla": leave the game's own behaviour alone
            }
            if (!deadBody && !enemyVip && settings.calibers[caliber].armorAp > 0.0f) {
                const float ap = AmmoApForRule(shot->ammo, hit.distance) * shot->penetrationAttenuation;
                if (ap < settings.calibers[caliber].armorAp) {
                    if (g_seenBody.fetch_add(1) < 10) {
                        g_api->Log("body %d: %s at %.2f m stopped by armour (ap %.2f < %.2f)", bodyCount,
                                   name ? name : "?", hit.distance, ap, settings.calibers[caliber].armorAp);
                    }
                    if (mode == 2) {
                        hit.blocking = true;
                        RecordHumanStop(trace.params.origin, trace.params.unitDir, hit.distance, hit.entity);
                        EndTraceAt(trace, count, i + 1);
                    }
                    break;
                }
            }
            const bool pass = chance >= 100 || (chance > 0 && RollPercent() < chance);
            if (deadBody && g_api && g_deadBodyRollLogs.fetch_add(1) < 64) {
                g_api->Log("dead body roll: %s at %.2f m, chance %d%% -> %s", name ? name : "?", hit.distance, chance,
                           pass ? "passed" : "stopped (later hits removed)");
            }
            if (!deadBody && g_api && g_humanRollLogs.fetch_add(1) < 96) {
                g_api->Log("human roll: %s at %.2f m (body %d), chance %d%% -> %s", name ? name : "?", hit.distance,
                           bodyCount, chance, pass ? "passed" : "stopped (later hits removed)");
            }
            if (g_seenBody.fetch_add(1) < 10) {
                g_api->Log("body %d: %s at %.2f m, chance %d%% -> %s", bodyCount, name ? name : "?", hit.distance,
                           chance, pass ? "passed" : "stopped");
            }
            if (!pass) {
                if (mode == 2 || deadBody) {
                    hit.blocking = true; // stop the shot at this body
                }
                if (mode == 2 || deadBody) {
                    RecordHumanStop(trace.params.origin, trace.params.unitDir, hit.distance, hit.entity);
                    EndTraceAt(trace, count, i + 1); // the round ended at this body: drop everything behind it
                }
                break;
            }
            if (mode == 2 || deadBody) {
                hit.blocking = false; // let the shot continue past it
            }
            shot->passedHumanForSound = true;
            bodyHits[bodyCount++] = i;
        }

        // The nearest body keeps everything that reached it; each body behind it loses another step of damage.
        float factor = shot->attenuation;
        const float bodyApLoss = settings.PenetrationAttenuationAt(cfg::MAT_HUMAN, 0);
        float bodyPenetration = shot->penetrationAttenuation;
        for (int b = 0; b < bodyCount; ++b) {
            if (b > 0) {
                factor *= bodyLoss;
                if (factor < 0.05f) {
                    factor = 0.05f;
                }
                bodyPenetration *= bodyApLoss;
            }
            MarkOne(shot, trace.out[bodyHits[b]], factor, shot->critAttenuation, bodyPenetration);
            AddDamageStep(shot, trace.out[bodyHits[b]].distance, factor);
        }
        g_bodies.fetch_add(bodyCount);
        shot->humanBodiesPassed = bodyCount;
        shot->humanApKept = 1.0f;
        for (int k = 0; k < bodyCount; ++k) {
            shot->humanApKept *= bodyApLoss;
        }

        // Whether the shot carries on past a body: the flag for a game that stops at the first human, the blocking
        // marks for a game that stops at blocking hits.
        if (mode == 2 && shot->overpenSaved && shot->ammo) {
            const int32_t flagAt = g::Ammo_overpenetration.Offset();
            if (flagAt >= 0) {
                reinterpret_cast<unsigned char*>(shot->ammo)[flagAt] = bodyCount > 0 ? 1 : 0;
            }
        }
    }
    if (shot->hitEnemy && !shot->coverQueued) {
        if (shot->crossed > 0 && shot->crossed <= g_config->aiMaxLayers) {
            shot->coverQueued = true;
            QueueCoverReaction(shot->hitEnemy, shot->owner, shot->muzzle, false);
        }
    }
    QueueSuppressionForShot(shot);
}

// The shooter behind a firearm: Equipment::m_ownerId is the owner's entity id, and GameServer's entity pool maps it
// back to the Human_Server. Called from the firearm hook, where the weapon is known.
inline void ResolveShooter(Shot* shot, void* firearm)
{
    if (!shot || !firearm || !g::Equipment_ownerId.Resolved() || !g::GetHumanEntity.Resolved() ||
        !g::g_pGameServer.Resolved() || !g::Entity_groupId.Resolved() || !g::Human_humanType.Resolved()) {
        return;
    }
    void* server = *g::g_pGameServer;
    if (!server) {
        return;
    }
    const uint32_t id = g::Equipment_ownerId(firearm);
    void* owner = g::GetHumanEntity(server, id);
    if (!owner) {
        if (g_noShooter.fetch_add(1) == 0 && g_api) {
            g_api->Log("friendly fire: no human owns firearm %p (owner id %u); shooter unknown", firearm, id);
        }
        return;
    }
    shot->owner = owner;
    shot->ownerId = id;
    shot->group = g::Entity_groupId(owner);
    shot->team = g::Human_humanType(owner);
    shot->ownerKnown = true;
}

// The game's bullet filter removes same-team bodies from the ray (FilterOutBulletCollisions is given the shooter's
// human type). With friendly fire on, trace the same line a second time with that filter told to keep every human, then
// remember friendly bodies that lie in front of the point where the real shot stopped. Nothing is
// damaged here: the shot has to finish first, so FirePost settles it.
inline bool IsIdleHostageActivity(void* human);
inline bool HasHostageHandTies(void* human);
inline bool IsCivilianTemplate(const char* name);

inline void ScanFriendlies(Trace& trace, int count)
{
    Shot* shot = trace.shot;
    if (!shot || shot->scanned || !shot->primaryRay) {
        return;
    }
    shot->scanned = true;
    if (!g_config || !g_config->friendlyFire || !shot->ownerKnown || !g::Entity_groupId.Resolved() ||
        !g::Raycast.Resolved()) {
        return;
    }

    // Nothing behind the first blocking hit of the post-penetration list is reachable by this shot.
    float limit = trace.params.distance;
    for (int i = 0; i < count; ++i) {
        if (IsBlockingForShot(trace.out[i], shot)) {
            limit = trace.out[i].distance;
            break;
        }
    }

    g::RaycastParams params = trace.params;
    // -1 makes the game's own filter keep every human; ignoreEntity still keeps the shooter out of the result.
    params.filterUser = reinterpret_cast<void*>(static_cast<intptr_t>(-1));
    static thread_local g::RaycastResult hits[MAX_HITS];
    int found = 0;
    {
        ++g_probing;
        found = g::Raycast(trace.world, &params, hits, MAX_HITS);
        --g_probing;
    }
    if (found <= 0) {
        return;
    }

    for (int i = 0; i < found && shot->friendCount < MAX_FRIENDLY; ++i) {
        void* entity = hits[i].entity;
        if (!entity || entity == shot->owner) {
            continue;
        }
        // Include the friendly body that is itself the first blocking hit; only what lies beyond it is unreachable.
        if (hits[i].distance > limit + 0.001f) {
            continue;
        }
        const bool sameGroup = g::Entity_groupId(entity) == shot->group;
        // Player-side GoodGuy units from other squads or other mods may have a different groupId. Treat every
        // GOODGUY as friendly for a player shot; enemies and other human types still need the same group and team.
        const bool alliedGoodGuy = shot->team == 0 && g::Human_humanType.Resolved() &&
                                   g::Human_humanType(entity) == 0;
        if (!sameGroup && !alliedGoodGuy) {
            continue;
        }
        if (shot->team >= 0 && g::Human_humanType.Resolved() && g::Human_humanType(entity) != shot->team) {
            continue; // same group id but the other side: never a friendly hit
        }
        const char* name = g::TemplateName(entity);
        if (g_config->SurfaceMaterial(name) != cfg::MAT_HUMAN && !IsHumanEntity(entity)) {
            continue;
        }
        if (g::Entity_health.Resolved() && !(g::Entity_health(entity) > 0.0f)) {
            continue;
        }
        const int targetType = g::Human_humanType(entity);
        const bool teammate = targetType == 0 && !IsCivilianTemplate(name);
        if (teammate && g_config->friendlyMinDistance > 0.0f && g::Entity_origin.Resolved() && shot->owner) {
            const g::Vec3 a = g::Entity_origin(shot->owner);
            const g::Vec3 b = g::Entity_origin(entity);
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            const float distance = g_config->friendlyMinDistance;
            if (dx * dx + dy * dy + dz * dz < distance * distance) {
                continue; // ScanFriendlies must obey the same close-range immunity as BulletFilterPre
            }
        }
        if (targetType != 1 && g::Human_moveFlags.Resolved() &&
            g::MoveFlagCrouched.Get() > 0 && shot->owner) {
            const uint32_t crouch = static_cast<uint32_t>(g::MoveFlagCrouched.Get());
            const bool targetCrouched =
                IsIdleHostageActivity(entity) || HasHostageHandTies(entity) || (g::Human_moveFlags(entity) & crouch) != 0;
            const bool shooterCrouched = (g::Human_moveFlags(shot->owner) & crouch) != 0;
            if (targetCrouched && !shooterCrouched) {
                continue; // standing shooter does not get the crouching-friendly exemption bypassed
            }
        }
        bool known = false;
        for (int j = 0; j < shot->friendCount; ++j) {
            if (shot->friends[j].entity == entity) {
                known = true;
                break;
            }
        }
        if (known) {
            continue;
        }
        Shot::Friendly& friendly = shot->friends[shot->friendCount++];
        friendly.entity = entity;
        friendly.position = hits[i].position;
        friendly.distance = hits[i].distance;
        friendly.factor = FactorAt(shot, hits[i].distance);
        friendly.health = g::Entity_health.Resolved() ? g::Entity_health(entity) : -1.0f;
    }
    if (shot->friendCount > 0 && g_seenFriendly.fetch_add(1) == 0 && g_api) {
        g_api->Log("friendly fire: %d friendly body(ies) in the line of fire, damage settled after the shot",
                   shot->friendCount);
    }
}

// Settles the friendly hits found by ScanFriendlies through the game's own damage entry. pOwner is the shooter, so
    // the game keeps its kill credit and statistics; the friendly check above decided that this body is a valid target.
inline void ApplyFriendlyFire(Shot* shot)
{
    if (!shot || shot->friendCount == 0 || !g_config || !g_config->friendlyFire) {
        return;
    }
    if (!g::TakeDamage.Resolved() || !g::Ammo_damage.Resolved()) {
        return;
    }
    const float bodyLoss = g_config->AttenuationAt(cfg::MAT_HUMAN, 0);
    const float bodyApLoss = g_config->PenetrationAttenuationAt(cfg::MAT_HUMAN, 0);
    int bodyCount = shot->humanBodiesPassed;
    float passedFriendLoss = 1.0f;
    float passedFriendAp = 1.0f;
    for (int i = 0; i < shot->friendCount; ++i) {
        const Shot::Friendly& friendly = shot->friends[i];
        if (!friendly.entity) {
            continue;
        }
        if (g::Entity_health.Resolved() && !(g::Entity_health(friendly.entity) > 0.0f)) {
            continue;
        }
        // The body lost health between the trace and the end of the shot: the game (or another round) already hit
        // it, so this round must not add its damage a second time.
        if (friendly.health >= 0.0f && g::Entity_health.Resolved() &&
            g::Entity_health(friendly.entity) < friendly.health - 0.01f) {
            continue;
        }
        int chance = -1;
        bool pass = true;
        if (shot->caliber >= 0) {
            chance = g_config->HumanChanceAt(shot->caliber, bodyCount);
            if (chance >= 0) {
                pass = chance >= 100 || (chance > 0 && RollPercent() < chance);
                if (g_api && g_humanRollLogs.fetch_add(1) < 96) {
                    const char* n = g::TemplateName(friendly.entity);
                    g_api->Log("human roll: %s at %.2f m (friendly body %d), chance %d%% -> %s", n ? n : "?",
                               friendly.distance, bodyCount, chance,
                               pass ? "passed" : "stopped (later friendly hits removed)");
                }
            }
        }
        const float base = g::AmmoDamageAt(shot->ammo, friendly.distance);
        float amount = base * friendly.factor * passedFriendLoss;
        if (!(amount > 0.0f)) {
            continue;
        }
        if (amount < 0.1f) {
            amount = 0.1f;
        }
        unsigned char damage[104] = {};
        dk2ml::At<float>(damage, g::Damage_damage.Offset()) = amount;
        dk2ml::At<int32_t>(damage, g::Damage_type.Offset()) = static_cast<int32_t>(g::DamageBullet.Get());
        if (g::Damage_ap.Resolved()) {
            dk2ml::At<int32_t>(damage, g::Damage_ap.Offset()) =
                static_cast<int32_t>(AmmoApForRule(shot->ammo, friendly.distance) * shot->penetrationAttenuation *
                                     shot->humanApKept * passedFriendAp);
        }
        if (g::Damage_pOwner.Resolved()) {
            dk2ml::At<void*>(damage, g::Damage_pOwner.Offset()) = shot->owner;
        }
        if (g::Damage_suppressionScale.Resolved()) {
            dk2ml::At<float>(damage, g::Damage_suppressionScale.Offset()) = 1.0f;
        }
        dk2ml::At<g::Vec3>(damage, g::Damage_hitPos.Offset()) = friendly.position;
        dk2ml::At<g::Vec3>(damage, g::Damage_fromPos.Offset()) =
            shot->hasMuzzle ? shot->muzzle : friendly.position;
        dk2ml::At<g::Vec3>(damage, g::Damage_fromDir.Offset()) = shot->direction;
        // This body is settled with the factor already applied; keep DamagePre from scaling it a second time if the
        // game's own trace also recorded it behind a surface.
        for (int j = 0; j < shot->behindCount; ++j) {
            if (shot->behind[j].entity == friendly.entity) {
                shot->behind[j] = shot->behind[--shot->behindCount];
                --j;
            }
        }
        // Resolve the name before the hit: the body may be removed by the damage call itself.
        const char* name = g::TemplateName(friendly.entity);
        g::TakeDamage(friendly.entity, damage);
        if (g_friendlyDamage.fetch_add(1) < 4 && g_api) {
            g_api->Log("friendly fire: %s hit for %.1f (%.0f%% of %.1f at %.1f m)", name ? name : "?", amount,
                       friendly.factor * passedFriendLoss * 100.0f, base, friendly.distance);
        }
        if (chance >= 0) {
            if (!pass) {
                break; // the round stopped at this friendly body: later friendly bodies behind are not hit
            }
            ++bodyCount;
            passedFriendLoss *= bodyLoss;
            passedFriendAp *= bodyApLoss;
        }
    }
}

// --- hook callbacks ---

// FilterOutBulletCollisions(entity, flags, team) is the game's own "can this bullet collide with this body" test.
// `team` is the shooter's human type, and the vanilla table drops same-team bodies. For a living player-side human,
// answer "keep" before the original runs, so no other filter hook can turn it back off. The game then traces the body
// and applies entry/exit FX, armour, death and the shot's own attenuation, exactly like any other hit. This is the
// mechanism the Direct Action mod uses.
inline int HostageActivityType(void* human)
{
    if (!human || !g::Human_brain.Resolved()) {
        return -1;
    }
    void* brain = g::Human_brain(human);
    if (!brain) {
        return -1;
    }
    // AI::BrainNPC::m_activeActivityType.
    return dk2ml::At<int32_t>(brain, 84);
}

inline bool IsReleasedHostageActivity(int activity)
{
    // ACT_AICMD_FOLLOW = 16, ACT_AICMD_EVACUATE = 19, ACT_IDLE_RELAXED = 7.
    return activity == 16 || activity == 19 || activity == 7;
}

inline bool IsIdleHostageActivity(void* human)
{
    if (!human || !g::Human_brain.Resolved()) {
        return false;
    }
    void* brain = g::Human_brain(human);
    if (!brain) {
        return false;
    }
    // AI::BrainNPC::m_activeActivityType: ACT_IDLE_HOSTAGE = 9.
    return dk2ml::At<int32_t>(brain, 84) == 9;
}

inline bool HasHostageHandTies(void* human)
{
    if (!human || !g::Human_inventory.Resolved() || !g::Equipment_template.Resolved()) {
        return false;
    }
    const size_t inv = g::Human_inventory.Offset();
    for (int slot = 0; slot < 27; ++slot) {
        void* item = dk2ml::At<void*>(human, inv + static_cast<size_t>(slot) * 8);
        if (!item) {
            continue;
        }
        void* tmpl = dk2ml::At<void*>(item, g::Equipment_template.Offset());
        if (!tmpl) {
            continue;
        }
        // Equipment_Template::name is a HashedString at +40; its first field is the raw char*.
        const char* name = dk2ml::At<const char*>(tmpl, 40);
        if (name && (strstr(name, "HostageHandTies") != nullptr || strstr(name, "hostagehandties") != nullptr ||
                     strstr(name, "HandTies") != nullptr)) {
            return true;
        }
    }
    return false;
}

inline bool IsCivilianTemplate(const char* name)
{
    if (!name) {
        return false;
    }
    return strstr(name, "Hostage") != nullptr || strstr(name, "hostage") != nullptr ||
           strstr(name, "Civilian") != nullptr || strstr(name, "civilian") != nullptr ||
           strstr(name, "Rescued") != nullptr || strstr(name, "rescued") != nullptr;
}

inline int BulletFilterPre(DK2ML_Regs* regs, void*)
{
    if (!g_config || !g_config->friendlyFire) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* entity = dk2ml::Arg<void*>(regs, 0);
    const int32_t flags = dk2ml::Arg<int32_t>(regs, 1);
    const int32_t team = dk2ml::Arg<int32_t>(regs, 2);
    if (!entity) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (!g::Human_humanType.Resolved() || !g::Entity_health.Resolved()) {
        return DK2ML_CALL_ORIGINAL;
    }
    // Resolve the actual shooter; some callers pass the target's side as `team`.
    bool playerShot = team == 0;
    if (g_shotDepth > 0) {
        Shot* shot = &g_shots[g_shotDepth - 1];
        if (shot->owner) {
            playerShot = g::Human_humanType(shot->owner) == 0;
        }
    }
    if (!playerShot) {
        return DK2ML_CALL_ORIGINAL;
    }
    const char* name = g::TemplateName(entity);
    // Modded friendly units are not necessarily listed in [surfaces]; the game's Human list is authoritative.
    if (!name || (g_config->SurfaceMaterial(name) != cfg::MAT_HUMAN && !IsHumanEntity(entity))) {
        return DK2ML_CALL_ORIGINAL;
    }
    const int targetType = g::Human_humanType(entity);
    if (targetType == 1) {
        return DK2ML_CALL_ORIGINAL; // ordinary enemy path
    }
    if (!(g::Entity_health(entity) > 0.0f)) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (targetType != 0 && targetType != 2 && targetType != 3 && targetType != 4) {
        return DK2ML_CALL_ORIGINAL;
    }
    const bool civilian = IsCivilianTemplate(name);
    const bool teammate = targetType == 0 && !civilian;
    const bool boundHostage = IsIdleHostageActivity(entity) || HasHostageHandTies(entity);
    if (!teammate && !g_config->friendlyFireCivilians) {
        return DK2ML_CALL_ORIGINAL; // option: do not hurt hostages/civilians
    }
    if (teammate && g_config->friendlyMinDistance > 0.0f && g_shotDepth > 0 && g::Entity_origin.Resolved()) {
        Shot* shot = &g_shots[g_shotDepth - 1];
        if (shot->owner && shot->owner != entity) {
            const g::Vec3 a = g::Entity_origin(shot->owner);
            const g::Vec3 b = g::Entity_origin(entity);
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            const float limit = g_config->friendlyMinDistance;
            if (dx * dx + dy * dy + dz * dz < limit * limit) {
                if (g_filterClose.fetch_add(1) < 4 && g_api) {
                    g_api->Log("friendly fire: ignored %s within %.2f m", name, limit);
                }
                return DK2ML_CALL_ORIGINAL;
            }
        }
    }
    const bool stanceCandidate = targetType != 1;
    if (stanceCandidate && g_shotDepth > 0 && g::Human_moveFlags.Resolved() && g::MoveFlagCrouched.Get() > 0) {
        Shot* shot = &g_shots[g_shotDepth - 1];
        const uint32_t crouch = static_cast<uint32_t>(g::MoveFlagCrouched.Get());
        const bool targetCrouched = boundHostage || (g::Human_moveFlags(entity) & crouch) != 0;
        const bool shooterCrouched =
            shot->owner && shot->owner != entity && (g::Human_moveFlags(shot->owner) & crouch) != 0;
        if (targetCrouched && !shooterCrouched) {
            if (g_filterClose.fetch_add(1) < 4 && g_api) {
                g_api->Log("friendly fire: ignored crouched %s (standing shooter)", name);
            }
            return DK2ML_CALL_ORIGINAL;
        }
    }
    dk2ml::SetResult<int32_t>(regs, (flags & 2) ? 2 : 1);
    if (g_filterFriendly.fetch_add(1) < 4 && g_api) {
        g_api->Log("friendly fire: bullet filter keeps %s", name);
    }
    return DK2ML_SKIP_ORIGINAL;
}


inline bool IsAiFirearm(void* firearm)
{
    if (!firearm || !g::Equipment_ownerId.Resolved() || !g::g_pGameServer.Resolved() ||
        !g::GetHumanEntity.Resolved() || !g::Human_humanType.Resolved()) {
        return false;
    }
    void* server = *g::g_pGameServer;
    if (!server) {
        return false;
    }
    const uint32_t ownerId = g::Equipment_ownerId(firearm);
    if (!ownerId) {
        return false;
    }
    void* owner = g::GetHumanEntity(server, ownerId);
    if (!owner) {
        return false;
    }
    return g::Human_humanType(owner) == 1; // HUMAN_BADGUY
}

inline void* ResolveFirearmTracerTemplate(void* firearm, const char** nameOut = nullptr)
{
    if (nameOut) {
        *nameOut = nullptr;
    }
    if (!firearm || !g::Equipment_template.Resolved() || !g::EqpFirearmTemplate_tracerName.Resolved() ||
        !g::g_pObjectLibrary.Resolved() || !g::ParticleTemplate.Resolved()) {
        return nullptr;
    }
    void* tmpl = dk2ml::At<void*>(firearm, g::Equipment_template.Offset());
    if (!tmpl) {
        return nullptr;
    }
    const char* name = g::EqpFirearmTemplate_tracerName(tmpl);
    if (nameOut) {
        *nameOut = name;
    }
    if (!name || !*name) {
        return nullptr;
    }
    void* library = *g::g_pObjectLibrary;
    if (!library) {
        return nullptr;
    }
    return g::ParticleTemplate(library, name);
}

inline int FirePre(DK2ML_Regs* regs, void*)
{
    regs->scratch[0] = 0;
    IndexHumanSurfaceNames();
    if (!Enabled() || g_shotDepth >= MAX_SHOTS) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* firearm = dk2ml::Arg<void*>(regs, 0);
    Shot* shot = &g_shots[g_shotDepth++];
    *shot = Shot{};
    shot->active = true;
    shot->breacherDoorShot = g_doorShotgunDepth > 0;
    regs->scratch[0] = 1;
    if (!firearm || !g::Firearm_shootsBullets(firearm)) {
        if (g_seenFire.fetch_add(1) == 0) {
            g_api->Log("first Firearm::Fire seen: not a bullet weapon");
        }
        return DK2ML_CALL_ORIGINAL;
    }
    shot->bullet = true;
    shot->ai = IsAiFirearm(firearm);
    if (shot->ai && g_compatWallPen && WallPenLoaded() && g_wallPenSkipped.fetch_add(1) == 0 && g_api) {
        g_api->Log("WallPen detected: enemy AI surface penetration is left to WallPen");
    }
    ResolveShooter(shot, firearm);
    shot->ammo = g::Firearm_ammo(firearm);
    const char* tracerName = nullptr;
    shot->tracerTemplate = ResolveFirearmTracerTemplate(firearm, &tracerName);
    shot->tracerTemplateName = tracerName;
    if (shot->tracerTemplate) {
        static std::atomic<long> tracerLogs{0};
        if (tracerLogs.fetch_add(1) < 4 && g_api) {
            g_api->Log("source tracerTemplate: %s", tracerName ? tracerName : "?");
        }
    }
    const char* ammoName = g::AmmoName(shot->ammo);
    if (ammoName) {
        const bulletfx::Rule* bulletRule = bulletfx::FindRule(ammoName);
        if (bulletRule && bulletRule->hasRange) {
            shot->hasRangeLimit = true;
            shot->rangeLimit = bulletRule->range;
        }
    }
    shot->caliber = g_config->CaliberForAmmo(ammoName);
    if (g_seenFire.fetch_add(1) == 0) {
        g_api->Log("first Firearm::Fire seen: ammo=%s -> caliber=%s", ammoName ? ammoName : "<none>",
                   g_config->calibers.empty() ? "?" : g_config->calibers[shot->caliber].name.c_str());
    }

    const int chance = g_config->HumanChance(shot->caliber);
    const int32_t at = g::Ammo_overpenetration.Offset();
    if (g_config->humanMode != 0 && chance >= 0 && shot->ammo && at >= 0) {
        unsigned char* flag = reinterpret_cast<unsigned char*>(shot->ammo) + at;
        shot->overpenOld = *flag;
        shot->overpenSaved = true;
        shot->humanRoll = (chance >= 100 || (chance > 0 && RollPercent() < chance)) ? 1 : 0;
        *flag = shot->humanRoll ? 1 : 0;
    }
    return DK2ML_CALL_ORIGINAL;
}

inline void FirePost(DK2ML_Regs* regs, void*)
{
    if (!regs->scratch[0] || g_shotDepth <= 0) {
        return;
    }
    Shot* shot = &g_shots[g_shotDepth - 1];
    ApplyFriendlyFire(shot);
    if (shot->overpenSaved && shot->ammo) {
        const int32_t at = g::Ammo_overpenetration.Offset();
        if (at >= 0) {
            reinterpret_cast<unsigned char*>(shot->ammo)[at] = shot->overpenOld;
        }
    }
    --g_shotDepth;
}

inline int RayPre(DK2ML_Regs* regs, void*)
{
    regs->scratch[0] = 0;
    if (!Enabled() || g_probing || g_shotDepth <= 0 || g_traceDepth >= MAX_SHOTS) {
        return DK2ML_CALL_ORIGINAL;
    }
    Shot* shot = &g_shots[g_shotDepth - 1];
    if (!shot->active || !shot->bullet) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* world = dk2ml::Arg<void*>(regs, 0);
    const g::RaycastParams* params = reinterpret_cast<const g::RaycastParams*>(dk2ml::Arg<void*>(regs, 1));
    g::RaycastResult* out = reinterpret_cast<g::RaycastResult*>(dk2ml::Arg<void*>(regs, 2));
    const uint32_t capacity = dk2ml::Arg<uint32_t>(regs, 3);
    if (!world || !params || !out || capacity == 0) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (params->filter != g::BulletFilter.Address()) {
        // The interesting case is a shot that runs, but whose query is not the one this plugin knows: log a few, so a
        // first in-game test says whether the filter is the one resolved here.
        if (g_config->debug && g_filterLog.fetch_add(1) < 4) {
            Debug("bullet query with filter %p, expected %p", params->filter, g::BulletFilter.Address());
        }
        return DK2ML_CALL_ORIGINAL;
    }
    if (!std::isfinite(params->distance) || params->distance <= 0.0f) {
        return DK2ML_CALL_ORIGINAL;
    }
    const float length = params->unitDir.x * params->unitDir.x + params->unitDir.y * params->unitDir.y +
                         params->unitDir.z * params->unitDir.z;
    if (!(length > 0.98f && length < 1.02f)) {
        return DK2ML_CALL_ORIGINAL;
    }

    if (shot->hasMuzzle) {
        if (params->ignoreEntity != shot->ignore || !(fabsf(shot->muzzle.x - params->origin.x) < 0.0001f) ||
            !(fabsf(shot->muzzle.y - params->origin.y) < 0.0001f) ||
            !(fabsf(shot->muzzle.z - params->origin.z) < 0.0001f)) {
            return DK2ML_CALL_ORIGINAL; // another shot's query, or a later one: leave it alone
        }
    } else {
        shot->hasMuzzle = true;
        shot->muzzle = params->origin;
        shot->direction = params->unitDir;
        shot->ignore = params->ignoreEntity;
        shot->primaryRay = true;
    }
    if (shot->hasRangeLimit && shot->rangeLimit > 0.0f && params->distance > shot->rangeLimit) {
        // Raycast params are the game's stack object. Shortening its distance makes the native bullet trace stop at the
        // configured range too; trace.params below copies the capped distance for FHB's penetration extension and the
        // FHB ricochet code uses the remaining range. Only queries at this shot's muzzle reach this point.
        const_cast<g::RaycastParams*>(params)->distance = shot->rangeLimit;
        static std::atomic<long> rangeLogs{0};
        if (g_api && rangeLogs.fetch_add(1) < 12) {
            const char* ammo = shot->ammo ? g::AmmoName(shot->ammo) : nullptr;
            g_api->Log("bullet range cap: ammo=%s range=%.2f m", ammo ? ammo : "?", shot->rangeLimit);
        }
    }

    const long rays = g_rayCount.fetch_add(1) + 1;
    if (g_seenRay.fetch_add(1) == 0) {
        g_api->Log("first bullet query taken (the filter matched)");
    }
    if (rays % 5000 == 0) {
        g_api->Log("%ld bullet queries handled, %ld surface(s) crossed", rays, g_passed.load());
    }

    Trace* trace = &g_traces[g_traceDepth++];
    trace->world = world;
    trace->params = *params;
    trace->out = out;
    trace->capacity = capacity > MAX_HITS ? MAX_HITS : static_cast<int>(capacity);
    trace->shot = shot;
    regs->scratch[0] = reinterpret_cast<uintptr_t>(trace);
    return DK2ML_CALL_ORIGINAL;
}

inline bool IsEnemyVip(void* entity)
{
    if (!entity || !g::Human_humanType.Resolved() || !g::Entity_pTemplate.Resolved() ||
        !g::HumanTemplate_isVip.Resolved()) {
        return false;
    }
    if (g::Human_humanType(entity) != 1) {
        return false; // 1 = BadGuy; 0 is player/GoodGuy
    }
    void* tmpl = g::Entity_pTemplate(entity);
    return tmpl && dk2ml::At<uint8_t>(tmpl, g::HumanTemplate_isVip.Offset()) != 0;
}

inline float SegmentSegmentDistance(const g::Vec3& p1, const g::Vec3& q1, const g::Vec3& p2, const g::Vec3& q2,
                                    float* sOut, float* tOut)
{
    const g::Vec3 d1{q1.x - p1.x, q1.y - p1.y, q1.z - p1.z};
    const g::Vec3 d2{q2.x - p2.x, q2.y - p2.y, q2.z - p2.z};
    const g::Vec3 r{p1.x - p2.x, p1.y - p2.y, p1.z - p2.z};
    const float a = d1.x * d1.x + d1.y * d1.y + d1.z * d1.z;
    const float e = d2.x * d2.x + d2.y * d2.y + d2.z * d2.z;
    const float f = d2.x * r.x + d2.y * r.y + d2.z * r.z;
    float s = 0.0f;
    float t = 0.0f;
    if (a <= 1e-6f && e <= 1e-6f) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= 1e-6f) {
        s = 0.0f;
        t = f / e;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    } else {
        const float c = d1.x * r.x + d1.y * r.y + d1.z * r.z;
        if (e <= 1e-6f) {
            t = 0.0f;
            s = -c / a;
            s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
        } else {
            const float b = d1.x * d2.x + d1.y * d2.y + d1.z * d2.z;
            const float den = a * e - b * b;
            s = den != 0.0f ? (b * f - c * e) / den : 0.0f;
            s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = -c / a;
                s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = (b - c) / a;
                s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
            }
        }
    }
    if (sOut) {
        *sOut = s;
    }
    if (tOut) {
        *tOut = t;
    }
    const g::Vec3 c1{p1.x + d1.x * s, p1.y + d1.y * s, p1.z + d1.z * s};
    const g::Vec3 c2{p2.x + d2.x * t, p2.y + d2.y * t, p2.z + d2.z * t};
    const float dx = c1.x - c2.x;
    const float dy = c1.y - c2.y;
    const float dz = c1.z - c2.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

inline bool IsGamePaused();
inline unsigned long long GameNow();

// ProcessCmdDoorShotgun is the callback queued by the native breacher-shotgun action. It runs the empty reload and
// calls Firearm::Fire synchronously once the shotgun is ready. Marking only the shot fired inside this callback keeps
// the protection on that shot regardless of reload duration, without touching later normal trigger pulls.
inline int DoorShotgunPre(DK2ML_Regs*, void*)
{
    ++g_doorShotgunDepth;
    return DK2ML_CALL_ORIGINAL;
}

inline void DoorShotgunPost(DK2ML_Regs*, void*)
{
    if (g_doorShotgunDepth > 0) {
        --g_doorShotgunDepth;
    }
}

inline unsigned long long g_runningMs = 0;
inline unsigned long long g_lastFrameReal = 0;
inline bool g_lastFramePaused = true;

inline bool IsGamePaused()
{
    if (!g::GameServer_IsGamePaused.Resolved() || !g::g_pGameServer.Resolved()) {
        return false;
    }
    void* server = *g::g_pGameServer;
    return server && g::GameServer_IsGamePaused(server);
}

inline void OnGameFrame()
{
    const unsigned long long now = GetTickCount64();
    const bool paused = IsGamePaused();
    if (g_lastFrameReal && !paused && !g_lastFramePaused) {
        const unsigned long long delta = now - g_lastFrameReal;
        if (delta < 200) {
            g_runningMs += delta;
        }
    }
    g_lastFrameReal = now;
    g_lastFramePaused = paused;
    UpdateDeadBodyBlocks();
}

inline unsigned long long GameNow()
{
    return g_runningMs;
}

// --- hit-triggered F7 status timelines and per-hit ammo stat overrides --------------------------------------------
// FHB receives no reference to a player's debug panel; these are the same native calls the panel makes. Timeline
// phases are queued by DamagePre and run from the frame event, after the hit has finished changing health. A phase
// carries the target pointer and entity id; the live Human_Server list is checked again before every phase so a dead,
// removed or reused entity is never written through a stale pointer.

struct PendingBulletPhase {
    unsigned long long dueMs = 0;
    unsigned long long sequence = 0;
    unsigned long long timeline = 0;
    void* target = nullptr;
    uint32_t targetId = 0;
    void* owner = nullptr;
    uint32_t ownerId = 0;
    std::string ammo;
    std::vector<bulletfx::EffectStep> steps;
    int8_t requireSurrender = -1;
    bool gateStarted = false;
    unsigned long long gateStartMs = 0;
};

inline std::vector<PendingBulletPhase> g_pendingBulletPhases;
inline unsigned long long g_pendingBulletSequence = 0;
inline unsigned long long g_pendingBulletTimeline = 0;

inline void ClearPendingBulletEffects()
{
    g_pendingBulletPhases.clear();
}

inline void* FindLiveHuman(void* target, uint32_t id)
{
    if (!target || !g::Human_typeList.Resolved() || !g::Entity_health.Resolved() || !g::Entity_id.Resolved()) {
        return nullptr;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return nullptr;
    }
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* node = reinterpret_cast<g::GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<g::GameNode*>(node->next);
        if (human != target) {
            continue;
        }
        return g::Entity_id(human) == id && g::Entity_health(human) > 0.0f ? human : nullptr;
    }
    return nullptr;
}

inline bool HasQueuedHumanCommand(void* human, int32_t type)
{
    if (!human || !g::Human_commandsQueue.Resolved() || !g::CommandQueue_data.Resolved() ||
        !g::CommandQueue_head.Resolved() || !g::CommandQueue_tail.Resolved()) {
        return false;
    }
    unsigned char* queue = reinterpret_cast<unsigned char*>(human) + g::Human_commandsQueue.Offset();
    const int32_t dataAt = g::CommandQueue_data.Offset();
    const uint32_t head = g::CommandQueue_head(queue);
    const uint32_t tail = g::CommandQueue_tail(queue);
    if (tail < head || tail - head > 32) {
        return false;
    }
    for (uint32_t i = head; i < tail; ++i) {
        const g::Command* command = reinterpret_cast<const g::Command*>(
            queue + dataAt + static_cast<size_t>(i & 31u) * sizeof(g::Command));
        if (command->type == type) {
            return true;
        }
    }
    return false;
}

inline bool HumanCommandQueueEmpty(void* human)
{
    if (!human || !g::Human_commandsQueue.Resolved() || !g::CommandQueue_head.Resolved() ||
        !g::CommandQueue_tail.Resolved()) {
        return true;
    }
    unsigned char* queue = reinterpret_cast<unsigned char*>(human) + g::Human_commandsQueue.Offset();
    const uint32_t head = g::CommandQueue_head(queue);
    const uint32_t tail = g::CommandQueue_tail(queue);
    if (tail < head || tail - head > 32) {
        return true;
    }
    return head == tail;
}

inline bool SurrenderGateMet(void* target, int8_t requiredState)
{
    if (!target || requiredState < 0) {
        return true;
    }
    if (!g::Human_isSurrendered.Resolved()) {
        return true; // no safe field to inspect; do not stop the timeline
    }
    const bool surrendered = g::Human_isSurrendered(target) != 0;
    if (surrendered != (requiredState == 1)) {
        return false;
    }
    // ProcessCmdSurrender sets m_isSurrendered when the command starts, then keeps the command while the surrender
    // delay runs. Wait until both the flag and the command are finished; otherwise CmdStun can insert its high-priority
    // status command ahead of the still-pending surrender step and the target never reaches the F7 click state.
    if (g::HumanCmdSurrender.Resolved() &&
        HasQueuedHumanCommand(target, static_cast<int32_t>(g::HumanCmdSurrender.Get()))) {
        return false;
    }
    // CmdQueueSurrender also queues holster/crouch/movement commands after the surrender command. Let that whole
    // sequence drain before the next phase, matching the state at which the player would press the next F7 button.
    if (!HumanCommandQueueEmpty(target)) {
        return false;
    }
    return true;
}

inline void LogBulletEffectUnavailable(const char* command)
{
    static std::atomic<long> logs{0};
    if (g_api && logs.fetch_add(1) < 8) {
        g_api->Log("bullet effect skipped: %s is unavailable in this game build", command);
    }
}

// The F7 Force VIP button is shown for a selected GOODGUY and picks the first other human in the server list (the
// second node when the selected player is the first). Keep that choice, but also allow a player's bullet that hits a
// non-player to use its owner as the actor, which is the useful hit-triggered meaning for VIP targets.
inline void* VipPartnerFor(void* actor)
{
    if (!actor || !g::Human_typeList.Resolved()) {
        return nullptr;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return nullptr;
    }
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* first = reinterpret_cast<g::GameNode*>(head->next);
    if (!first || first == head || !first->owner) {
        return nullptr;
    }
    if (first->owner != actor) {
        return first->owner;
    }
    g::GameNode* next = reinterpret_cast<g::GameNode*>(first->next);
    return next && next != head ? next->owner : nullptr;
}

inline void* FindLivingPlayerForArrest(void* target)
{
    if (!target || !g::Human_typeList.Resolved() || !g::Human_humanType.Resolved() ||
        !g::Entity_health.Resolved()) {
        return nullptr;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return nullptr;
    }
    g::GameNode* head = reinterpret_cast<g::GameNode*>(list);
    g::GameNode* first = reinterpret_cast<g::GameNode*>(head->next);
    if (!first || first == head) {
        return nullptr;
    }
    g::GameNode* targetNode = nullptr;
    g::GameNode* node = first;
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        if (node->owner == target) {
            targetNode = node;
            break;
        }
        node = reinterpret_cast<g::GameNode*>(node->next);
    }
    // F7 starts at the node after the selected human and wraps around the circular list.
    node = targetNode ? reinterpret_cast<g::GameNode*>(targetNode->next) : first;
    if (!node || node == head) {
        node = first;
    }
    visited = 0;
    while (node && node != head && node != targetNode && visited++ < 4096) {
        void* candidate = node->owner;
        if (candidate && candidate != target && g::Human_humanType(candidate) == 0 &&
            g::Entity_health(candidate) > 0.0f) {
            return candidate;
        }
        node = reinterpret_cast<g::GameNode*>(node->next);
        if (!node || node == head) {
            node = first;
        }
    }
    return nullptr;
}

inline bool ExecuteBulletEffect(void* target, void* owner, uint32_t ownerId, const bulletfx::EffectStep& step,
                                const char* ammo)
{
    const bulletfx::EffectKind kind = step.kind;
    if (kind == bulletfx::EffectKind::Pin || kind == bulletfx::EffectKind::Suppress ||
        kind == bulletfx::EffectKind::ClearSuppression) {
        if (!g::Human_suppressionAmount.Resolved()) {
            LogBulletEffectUnavailable("m_suppressionAmount");
            return false;
        }
        if (kind == bulletfx::EffectKind::Pin) {
            g::Human_suppressionAmount(target) += 1000.0f;
        } else if (kind == bulletfx::EffectKind::ClearSuppression) {
            g::Human_suppressionAmount(target) -= 1000.0f;
        } else {
            if (!g::SuppressedThresholdStart.Resolved()) {
                LogBulletEffectUnavailable("g_suppressedThresholdStart");
                return false;
            }
            g::Human_suppressionAmount(target) = *g::SuppressedThresholdStart + 1.0f;
        }
    } else if (kind == bulletfx::EffectKind::Stun || kind == bulletfx::EffectKind::Burn) {
        if (kind == bulletfx::EffectKind::Stun) {
            if (!g::CmdStun.Resolved()) {
                LogBulletEffectUnavailable("Human_Server::CmdStun");
                return false;
            }
            g::CmdStun(target, step.durationMs);
        } else {
            if (!g::CmdBurn.Resolved()) {
                LogBulletEffectUnavailable("Human_Server::CmdBurn");
                return false;
            }
            g::CmdBurn(target, step.durationMs);
        }
    } else if (kind == bulletfx::EffectKind::KnockbackRight || kind == bulletfx::EffectKind::KnockbackDown) {
        if (!g::CmdKnockback.Resolved()) {
            LogBulletEffectUnavailable("Human_Server::CmdKnockback");
            return false;
        }
        const g::Vec3 direction = kind == bulletfx::EffectKind::KnockbackRight ? g::Vec3{1.75f, 0.0f, 0.0f}
                                                                               : g::Vec3{0.0f, 0.0f, 1.75f};
        g::CmdKnockback(target, direction, 1000);
    } else if (kind == bulletfx::EffectKind::ForceSurrender ||
               kind == bulletfx::EffectKind::ForceUnsurrender) {
        if (!g::CmdQueueSurrender.Resolved()) {
            LogBulletEffectUnavailable("Human_Server::CmdQueueSurrender");
            return false;
        }
        g::CmdQueueSurrender(target, kind == bulletfx::EffectKind::ForceSurrender);
    } else if (kind == bulletfx::EffectKind::ForceVipReached) {
        if (!g::CmdSelfEnableVIPControl.Resolved() || !g::Human_humanType.Resolved()) {
            LogBulletEffectUnavailable("Human_Server::CmdSelfEnableVIPControl");
            return false;
        }
        void* actor = nullptr;
        void* partner = nullptr;
        if (g::Human_humanType(target) == 0) {
            actor = target;
            partner = VipPartnerFor(actor);
        } else if (owner && owner != target) {
            void* liveOwner = FindLiveHuman(owner, ownerId);
            if (liveOwner && g::Human_humanType(liveOwner) == 0) {
                actor = liveOwner;
                partner = target;
            }
        }
        if (!actor || !partner || actor == partner) {
            static std::atomic<long> logs{0};
            if (g_api && logs.fetch_add(1) < 4) {
                g_api->Log("bullet effect Force VIP Reached skipped: no player-side actor/partner (ammo=%s)",
                           ammo ? ammo : "?");
            }
            return false;
        }
        g::CmdSelfEnableVIPControl(actor, partner);
    } else if (kind == bulletfx::EffectKind::ForceArrest) {
        if (!g::CmdQueueArrest.Resolved()) {
            LogBulletEffectUnavailable("Human_Server::CmdQueueArrest");
            return false;
        }
        void* player = FindLivingPlayerForArrest(target);
        if (!player) {
            static std::atomic<long> logs{0};
            if (g_api && logs.fetch_add(1) < 4) {
                g_api->Log("bullet effect Force Arrest skipped: no living player target (ammo=%s)",
                           ammo ? ammo : "?");
            }
            return false;
        }
        g::CmdQueueArrest(target, player, false);
    } else {
        return false;
    }
    return true;
}

inline void QueueBulletRuleHit(const bulletfx::Rule* rule, Shot* shot, void* target)
{
    if (!rule || !shot || !target || rule->phases.empty() || !Enabled()) {
        return;
    }
    if (!g::Human_typeList.Resolved() || !g::Entity_health.Resolved() || !g::Entity_id.Resolved()) {
        static std::atomic<long> logs{0};
        if (g_api && logs.fetch_add(1) < 4) {
            g_api->Log("bullet rule %s hit skipped: human list/health/id symbols are unavailable",
                       rule->ammo.c_str());
        }
        return;
    }
    bool alreadyQueued = false;
    for (int i = 0; i < shot->ruleTargetCount; ++i) {
        if (shot->ruleTargets[i].target == target) {
            alreadyQueued = true;
            break;
        }
    }
    if (!alreadyQueued) {
        if (shot->ruleTargetCount < 16) {
            shot->ruleTargets[shot->ruleTargetCount++] = Shot::RuleTarget{target, g::Entity_id(target)};
        } else {
            static std::atomic<long> logs{0};
            if (g_api && logs.fetch_add(1) < 4) {
                g_api->Log("bullet rule %s hit skipped: too many different target humans in one shot",
                           rule->ammo.c_str());
            }
            return;
        }
        const uint32_t id = g::Entity_id(target);
        const uint32_t ownerId = shot->ownerId;
        const unsigned long long now = GameNow();
        const unsigned long long timeline = g_pendingBulletTimeline++;
        for (const bulletfx::EffectPhase& phase : rule->phases) {
            if (g_pendingBulletPhases.size() >= 8192) {
                static std::atomic<long> logs{0};
                if (g_api && logs.fetch_add(1) < 4) {
                    g_api->Log("bullet effect queue full; later stages for %s were dropped", rule->ammo.c_str());
                }
                break;
            }
            PendingBulletPhase pending;
            pending.dueMs = now + phase.delayMs;
            pending.sequence = g_pendingBulletSequence++;
            pending.timeline = timeline;
            pending.target = target;
            pending.targetId = id;
            pending.owner = shot->owner;
            pending.ownerId = ownerId;
            pending.ammo = rule->ammo;
            pending.steps = phase.steps;
            pending.requireSurrender = phase.requireSurrender;
            g_pendingBulletPhases.push_back(std::move(pending));
        }
        static std::atomic<long> logs{0};
        if (g_config && g_config->debug) {
            const char* name = g::TemplateName(target);
            Debug("bullet rule hit: ammo=%s target=%s phases=%d", rule->ammo.c_str(), name ? name : "?",
                  static_cast<int>(rule->phases.size()));
        } else if (g_api && logs.fetch_add(1) < 12) {
            const char* name = g::TemplateName(target);
            g_api->Log("bullet rule hit: ammo=%s target=%s phases=%d", rule->ammo.c_str(), name ? name : "?",
                       static_cast<int>(rule->phases.size()));
        }
    }
}

inline void RunPendingBulletEffects()
{
    if (!g_config || !g_config->enabled) {
        g_pendingBulletPhases.clear();
        return;
    }
    if (g_pendingBulletPhases.empty() || IsGamePaused()) {
        return;
    }
    if (!g::Human_typeList.Resolved() || !g::Entity_health.Resolved() || !g::Entity_id.Resolved()) {
        static std::atomic<long> logs{0};
        if (g_api && logs.fetch_add(1) < 4) {
            g_api->Log("bullet effects paused: human list/health/id symbols are unavailable");
        }
        g_pendingBulletPhases.clear();
        return;
    }

    std::sort(g_pendingBulletPhases.begin(), g_pendingBulletPhases.end(),
              [](const PendingBulletPhase& a, const PendingBulletPhase& b) {
                  return a.dueMs != b.dueMs ? a.dueMs < b.dueMs : a.sequence < b.sequence;
              });
    const unsigned long long now = GameNow();
    std::vector<PendingBulletPhase> remaining;
    remaining.reserve(g_pendingBulletPhases.size());
    std::vector<void*> touched;
    std::vector<unsigned long long> blockedTimelines;
    bool ranAny = false;
    auto timelineBlocked = [&](unsigned long long timeline) {
        return std::find(blockedTimelines.begin(), blockedTimelines.end(), timeline) != blockedTimelines.end();
    };
    auto blockTimeline = [&](unsigned long long timeline) {
        if (!timelineBlocked(timeline)) {
            blockedTimelines.push_back(timeline);
        }
    };
    constexpr unsigned long long surrenderGateTimeoutMs = 3000;
    for (PendingBulletPhase& pending : g_pendingBulletPhases) {
        if (timelineBlocked(pending.timeline)) {
            remaining.push_back(std::move(pending));
            continue;
        }
        if (pending.dueMs > now) {
            blockTimeline(pending.timeline);
            remaining.push_back(std::move(pending));
            continue;
        }
        void* target = FindLiveHuman(pending.target, pending.targetId);
        if (!target) {
            static std::atomic<long> logs{0};
            if (g_api && logs.fetch_add(1) < 8) {
                g_api->Log("bullet effect dropped: target for %s is no longer alive (id=%u)", pending.ammo.c_str(),
                           pending.targetId);
            }
            continue;
        }
        if (std::find(touched.begin(), touched.end(), target) != touched.end()) {
            // A 0-second stage follows the previous stage on the next game frame. This is what makes
            // ForceSurrender -> Stun two ordered actions instead of two command writes in the same tick.
            blockTimeline(pending.timeline);
            remaining.push_back(std::move(pending));
            continue;
        }
        if (pending.requireSurrender >= 0 && !SurrenderGateMet(target, pending.requireSurrender)) {
            if (!pending.gateStarted) {
                pending.gateStarted = true;
                pending.gateStartMs = now;
            }
            if (now - pending.gateStartMs < surrenderGateTimeoutMs) {
                blockTimeline(pending.timeline);
                remaining.push_back(std::move(pending));
                continue;
            }
            static std::atomic<long> gateLogs{0};
            if (g_api && gateLogs.fetch_add(1) < 8) {
                const char* name = g::TemplateName(target);
                g_api->Log("bullet effect: surrender transition for %s did not finish within %llu ms; continuing "
                           "with the next stage (ammo=%s)",
                           name ? name : "?", surrenderGateTimeoutMs, pending.ammo.c_str());
            }
        }
        bool needsOwner = false;
        for (const bulletfx::EffectStep& step : pending.steps) {
            if (step.kind == bulletfx::EffectKind::ForceVipReached) {
                needsOwner = true;
                break;
            }
        }
        void* owner = needsOwner ? FindLiveHuman(pending.owner, pending.ownerId) : nullptr;
        int applied = 0;
        for (const bulletfx::EffectStep& step : pending.steps) {
            if (ExecuteBulletEffect(target, owner, pending.ownerId, step, pending.ammo.c_str())) {
                ++applied;
            }
        }
        touched.push_back(target);
        ranAny = ranAny || applied > 0;
        if (g_config && g_config->debug && applied > 0) {
            const char* name = g::TemplateName(target);
            Debug("bullet effect phase: ammo=%s target=%s applied=%d steps=%d", pending.ammo.c_str(),
                  name ? name : "?", applied, static_cast<int>(pending.steps.size()));
        }
    }
    g_pendingBulletPhases.swap(remaining);
    if (ranAny) {
        static std::atomic<long> logs{0};
        if (g_api && !g_config->debug && logs.fetch_add(1) < 8) {
            g_api->Log("bullet effect timeline active");
        }
    }
}

inline bool IsCrouchedOrSurrendered(void* entity)
{
    if (!entity) {
        return false;
    }
    // Surrender alone does not mean crouched: the HVT can put hands up while standing.
    if (g::Human_moveFlags.Resolved() && g::MoveFlagCrouched.Resolved()) {
        const uint32_t crouch = static_cast<uint32_t>(g::MoveFlagCrouched.Get());
        if ((g::Human_moveFlags(entity) & crouch) != 0) {
            return true;
        }
    }
    return false;
}

// --- recently dead bodies keep blocking briefly ------------------------------------------------------------
// The game removes a dead human from the bullet filter immediately. FHB remembers where each human died and, for
// dead_body_block_ms, adds a synthetic MAT_HUMAN hit on the body's upright capsule, so the round is resolved by the
// normal human pass-through roll, attenuation and AP carry as if it had hit a living body. When the roll fails the
// hit list is ended (and its tail cleared) at the body, so the game applies no damage, hit effects or sounds behind it.
constexpr int kMaxDeadBodies = 256;

struct DeadBodyBlock {
    void* entity = nullptr;
    g::Vec3 origin{};
    float height = 1.75f;
    unsigned long long diedAt = 0;
    bool expiredLogged = false;
};

inline DeadBodyBlock g_deadBodies[kMaxDeadBodies];
inline int g_deadBodyCount = 0;

// Geometry of a round that a human body (living or recently dead) stopped. The engine can still process hits behind a
// body even after `EndTraceAt` shortened the returned list, so the damage hooks reject those later hits on the same
// line. The body itself is never rejected: it keeps its normal hit, damage and hit-effect feedback.
struct HumanStop {
    g::Vec3 origin{};
    g::Vec3 dir{};
    float distance = 0.0f;
    void* entity = nullptr;
    uint32_t entityId = 0;
    unsigned long long time = 0;
};

constexpr int kMaxHumanStops = 128;
inline HumanStop g_humanStops[kMaxHumanStops];
inline int g_humanStopCount = 0;

inline void RecordHumanStop(const g::Vec3& origin, const g::Vec3& dir, float distance, void* entity)
{
    if (!entity) {
        return;
    }
    if (g_humanStopCount >= kMaxHumanStops) {
        for (int i = 1; i < g_humanStopCount; ++i) {
            g_humanStops[i - 1] = g_humanStops[i];
        }
        g_humanStopCount = kMaxHumanStops - 1;
    }
    HumanStop& stop = g_humanStops[g_humanStopCount++];
    stop.origin = origin;
    stop.dir = dir;
    stop.distance = distance;
    stop.entity = entity;
    stop.entityId = g::Entity_id.Resolved() ? g::Entity_id(entity) : 0;
    stop.time = GetTickCount64();
}

inline bool StoppedHumanBlocksHit(void* target, void* damage)
{
    if (!target || !damage || !g::Damage_type.Resolved() || !g::Damage_hitPos.Resolved() ||
        !g::Damage_damage.Resolved() ||
        g::Damage_type(damage) != static_cast<int32_t>(g::DamageBullet.Get()) ||
        !(g::Damage_damage(damage) > 0.0f) || g_humanStopCount <= 0) {
        return false;
    }
    const unsigned long long now = GetTickCount64();
    const uint32_t targetId = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
    const g::Vec3 hit = g::Damage_hitPos(damage);
    for (int i = 0; i < g_humanStopCount;) {
        const HumanStop& stop = g_humanStops[i];
        if (now - stop.time > 50) {
            g_humanStops[i] = g_humanStops[--g_humanStopCount];
            continue;
        }
        if ((stop.entity && stop.entity == target) || (targetId != 0 && stop.entityId == targetId)) {
            ++i;
            continue; // the hit body itself keeps its normal hit and damage feedback
        }
        const float rx = hit.x - stop.origin.x;
        const float ry = hit.y - stop.origin.y;
        const float rz = hit.z - stop.origin.z;
        const float t = rx * stop.dir.x + ry * stop.dir.y + rz * stop.dir.z;
        if (t > stop.distance + 0.02f) {
            const float lx = rx - stop.dir.x * t;
            const float ly = ry - stop.dir.y * t;
            const float lz = rz - stop.dir.z * t;
            if (lx * lx + ly * ly + lz * lz <= 0.04f * 0.04f) {
                return true; // behind the body on the stopped round's line: the bullet never reached here
            }
        }
        ++i;
    }
    return false;
}

inline void RemoveDeadBodyBlock(int index)
{
    if (index < 0 || index >= g_deadBodyCount) {
        return;
    }
    for (int i = index; i + 1 < g_deadBodyCount; ++i) {
        g_deadBodies[i] = g_deadBodies[i + 1];
    }
    --g_deadBodyCount;
    g_deadBodies[g_deadBodyCount] = DeadBodyBlock{};
}

inline void UpdateDeadBodyBlocks()
{
    const int delay = g_config ? g_config->deadBodyBlockMs : 0;
    if (!g::Human_typeList.Resolved() || !g::Entity_health.Resolved() || !g::Entity_origin.Resolved() ||
        !g::Entity_pTemplate.Resolved()) {
        g_deadBodyCount = 0;
        return;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        g_deadBodyCount = 0;
        return;
    }
    if (delay <= 0) {
        // Feature disabled: forget every record. Re-enabling later starts a fresh window.
        g_deadBodyCount = 0;
        return;
    }
    const unsigned long long now = GameNow();
    // Drop records whose human is gone or alive again. A dead human that outlives its blocking window keeps its
    // record as a tombstone, so the next frame cannot mistake it for a fresh death and restart the delay.
    for (int i = 0; i < g_deadBodyCount;) {
        DeadBodyBlock& body = g_deadBodies[i];
        const bool gone = !body.entity || !IsHumanEntity(body.entity);
        if (gone || g::Entity_health(body.entity) > 0.0f) {
            RemoveDeadBodyBlock(i);
            continue;
        }
        if (now >= body.diedAt + static_cast<unsigned long long>(delay)) {
            if (!body.expiredLogged) {
                body.expiredLogged = true;
                if (g_api && g_deadBodyExpireLogs.fetch_add(1) < 32) {
                    const char* name = g::TemplateName(body.entity);
                    g_api->Log("dead body blocking ended: %s %.0f ms after death", name ? name : "?",
                               static_cast<double>(now - body.diedAt));
                }
            }
        } else {
            body.expiredLogged = false; // the delay was raised while this body was still recorded
        }
        ++i;
    }
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || g::Entity_health(human) > 0.0f) {
            continue;
        }
        bool known = false;
        for (int i = 0; i < g_deadBodyCount; ++i) {
            if (g_deadBodies[i].entity == human) {
                known = true;
                break;
            }
        }
        if (known || g_deadBodyCount >= kMaxDeadBodies) {
            continue;
        }
        DeadBodyBlock& body = g_deadBodies[g_deadBodyCount++];
        body = DeadBodyBlock{};
        body.entity = human;
        body.origin = g::Entity_origin(human);
        bool crouched = false;
        if (g::Human_moveFlags.Resolved()) {
            const uint32_t crouch = static_cast<uint32_t>(g::MoveFlagCrouched.Get());
            if ((g::Human_moveFlags(human) & crouch) != 0) {
                crouched = true;
            }
        }
        body.height = crouched ? 1.15f : 1.75f;
        body.diedAt = now;
        if (g_api && g_deadBodySeenLogs.fetch_add(1) < 32) {
            const char* name = g::TemplateName(human);
            g_api->Log("dead body blocking: %s at (%.2f, %.2f, %.2f) height %.2f for %d ms", name ? name : "?",
                       body.origin.x, body.origin.y, body.origin.z, body.height, delay);
        }
    }
}

// Entry point of a ray into a sphere; the nearest positive solution only.
inline bool RaySphereEntry(const g::Vec3& origin, const g::Vec3& dir, const g::Vec3& center, float radius,
                           float maxDistance, float* tOut, g::Vec3* normalOut)
{
    const float ox = origin.x - center.x;
    const float oy = origin.y - center.y;
    const float oz = origin.z - center.z;
    const float b = ox * dir.x + oy * dir.y + oz * dir.z;
    const float c = ox * ox + oy * oy + oz * oz - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f) {
        return false;
    }
    const float t = -b - sqrtf(disc);
    if (!(t > 0.0005f) || t > maxDistance) {
        return false;
    }
    if (normalOut) {
        const g::Vec3 point{origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
        normalOut->x = (point.x - center.x) / radius;
        normalOut->y = (point.y - center.y) / radius;
        normalOut->z = (point.z - center.z) / radius;
    }
    *tOut = t;
    return true;
}

// Vertical capsule: cylinder between the two sphere centres plus the two end spheres.
inline bool RayDeadBodyBlock(const DeadBodyBlock& body, const g::Vec3& origin, const g::Vec3& dir, float maxDistance,
                             float* tOut, g::Vec3* normalOut)
{
    const float radius = 0.35f;
    const float height = body.height > radius * 2.0f ? body.height : radius * 2.0f;
    const float bottomY = body.origin.y + radius;
    const float topY = body.origin.y + height - radius;
    float best = maxDistance + 1.0f;
    g::Vec3 bestNormal{};
    const float ox = origin.x - body.origin.x;
    const float oz = origin.z - body.origin.z;
    const float a = dir.x * dir.x + dir.z * dir.z;
    if (a > 1e-8f) {
        const float b = ox * dir.x + oz * dir.z;
        const float c = ox * ox + oz * oz - radius * radius;
        const float disc = b * b - a * c;
        if (disc >= 0.0f) {
            const float t = (-b - sqrtf(disc)) / a;
            const float y = origin.y + dir.y * t;
            if (t > 0.0005f && t < best && y >= bottomY && y <= topY) {
                best = t;
                bestNormal.x = (origin.x + dir.x * t - body.origin.x) / radius;
                bestNormal.y = 0.0f;
                bestNormal.z = (origin.z + dir.z * t - body.origin.z) / radius;
            }
        }
    }
    float t = 0.0f;
    g::Vec3 normal{};
    if (RaySphereEntry(origin, dir, g::Vec3{body.origin.x, bottomY, body.origin.z}, radius, best, &t, &normal)) {
        best = t;
        bestNormal = normal;
    }
    if (RaySphereEntry(origin, dir, g::Vec3{body.origin.x, topY, body.origin.z}, radius, best, &t, &normal)) {
        best = t;
        bestNormal = normal;
    }
    if (best > maxDistance) {
        return false;
    }
    if (bestNormal.x * dir.x + bestNormal.y * dir.y + bestNormal.z * dir.z > 0.0f) {
        bestNormal.x = -bestNormal.x;
        bestNormal.y = -bestNormal.y;
        bestNormal.z = -bestNormal.z;
    }
    *tOut = best;
    if (normalOut) {
        *normalOut = bestNormal;
    }
    return true;
}

inline int InjectDeadBodyHits(Trace& trace, int count)
{
    Shot* shot = trace.shot;
    if (!shot || !Enabled() || !g_config || g_config->deadBodyBlockMs <= 0 || !shot->bullet || g_deadBodyCount <= 0) {
        return count;
    }
    if (g_config->humanMode == 0 || !trace.out || count < 0 || count > trace.capacity || count > MAX_HITS) {
        return count;
    }
    if (shot->caliber < 0 || g_config->HumanChanceAt(shot->caliber, 0) < 0) {
        return count; // "vanilla" human handling: FHB does not own this decision
    }
    const g::Vec3 origin = trace.params.origin;
    const g::Vec3 dir = trace.params.unitDir;
    const float range = trace.params.distance;
    if (!(range > 0.0f)) {
        return count;
    }
    const unsigned long long now = GameNow();
    const int delayMs = g_config->deadBodyBlockMs;
    for (int b = 0; b < g_deadBodyCount && count < trace.capacity && count < MAX_HITS; ++b) {
        const DeadBodyBlock& body = g_deadBodies[b];
        if (!body.entity || body.entity == shot->owner ||
            now >= body.diedAt + static_cast<unsigned long long>(delayMs)) {
            continue;
        }
        if (trace.params.ignoreEntity != 0 && g::Entity_id.Resolved() &&
            g::Entity_id(body.entity) == trace.params.ignoreEntity) {
            continue;
        }
        bool present = false;
        for (int i = 0; i < count; ++i) {
            if (trace.out[i].entity == body.entity) {
                present = true;
                break;
            }
        }
        if (present) {
            continue;
        }
        float t = 0.0f;
        g::Vec3 normal{};
        if (!RayDeadBodyBlock(body, origin, dir, range, &t, &normal)) {
            continue;
        }
        g::RaycastResult hit{};
        hit.distance = t;
        hit.entity = body.entity;
        hit.position = g::Vec3{origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
        hit.normal = normal;
        // Blocking like a living human hit, so the surface pass stops here instead of applying penetration rolls
        // and impact effects to a wall behind the body. The human loop below decides passed/stopped.
        hit.blocking = true;
        int at = count;
        while (at > 0 && trace.out[at - 1].distance > t) {
            trace.out[at] = trace.out[at - 1];
            --at;
        }
        trace.out[at] = hit;
        ++count;
        if (g_api && g_deadBodyHitLogs.fetch_add(1) < 64) {
            const char* name = g::TemplateName(body.entity);
            g_api->Log("dead body hit: %s at %.2f m, %llu ms after death (blocks for %d ms)", name ? name : "?",
                       t, static_cast<unsigned long long>(now - body.diedAt), delayMs);
        }
    }
    return count;
}

inline void MarkPostHumanVip(Shot* shot, void* entity)
{
    if (!shot || !entity) {
        return;
    }
    for (int i = 0; i < shot->postHumanVipCount; ++i) {
        if (shot->postHumanVips[i] == entity) {
            return;
        }
    }
    if (shot->postHumanVipCount < 8) {
        shot->postHumanVips[shot->postHumanVipCount++] = entity;
    }
}

inline int DetectEnemyVipPath(Trace& trace, int count, bool deferToPrimary)
{
    Shot* shot = trace.shot;
    if (!shot || !shot->bullet || !shot->owner || !shot->hasMuzzle || !shot->ammo) {
        return count;
    }
    if (!g_config || !g_config->friendlyFire || !g_config->friendlyFireHvt) {
        return count;
    }
    if (g_config->preserveBreacherDoors && shot->breacherDoorShot) {
        return count;
    }
    if (!g::Human_typeList.Resolved() || !g::Entity_origin.Resolved() || !g::Entity_health.Resolved() ||
        !g::Human_humanType.Resolved()) {
        return count;
    }
    if (g::Human_humanType(shot->owner) != 0) {
        return count;
    }
    void* list = g::Human_typeList.Address();
    if (!list) {
        return count;
    }
    const float range = trace.params.distance > 0.1f ? trace.params.distance : 100.0f;
    const g::Vec3 rayOrigin = deferToPrimary ? trace.params.origin : shot->muzzle;
    const g::Vec3 rayDir = deferToPrimary ? trace.params.unitDir : shot->direction;
    const g::Vec3 end{rayOrigin.x + rayDir.x * range, rayOrigin.y + rayDir.y * range,
                      rayOrigin.z + rayDir.z * range};
    GameNode* head = reinterpret_cast<GameNode*>(list);
    GameNode* node = reinterpret_cast<GameNode*>(head->next);
    int visited = 0;
    while (node && node != head && visited++ < 4096) {
        void* human = node->owner;
        node = reinterpret_cast<GameNode*>(node->next);
        if (!human || human == shot->owner || !IsEnemyVip(human) ||
            (g::Entity_health.Resolved() && !(g::Entity_health(human) > 0.0f))) {
            continue;
        }
        const g::Vec3 origin = g::Entity_origin(human);
        const bool crouched = IsCrouchedOrSurrendered(human);
        const float topY = origin.y + (crouched ? 1.15f : 1.75f);
        const g::Vec3 bottom{origin.x, origin.y + 0.05f, origin.z};
        const g::Vec3 top{origin.x, topY, origin.z};
        float s = 0.0f;
        float t = 0.0f;
        const float distance = SegmentSegmentDistance(rayOrigin, end, bottom, top, &s, &t);
        if (distance > 0.35f || s < 0.0f || s > 1.0f) {
            continue;
        }
        bool inTrace = false;
        bool blocked = false;
        for (int i = 0; i < count; ++i) {
            if (trace.out[i].entity == human) {
                inTrace = true;
                break;
            }
            if (IsBlockingForShot(trace.out[i], shot) && trace.out[i].distance < s * range - 0.01f) {
                blocked = true;
                break;
            }
        }
        if (crouched && !IsCrouchedOrSurrendered(shot->owner)) {
            if (g_api && g_seenVipPath.fetch_add(1) < 24) {
                const char* name = g::TemplateName(human);
                g_api->Log("VIP path: %s crouched/surrendered; standing shooter skipped", name ? name : "?");
            }
            continue;
        }
        if (blocked) {
            continue;
        }
        if (inTrace && !deferToPrimary) {
            continue;
        }
        const float entry = s * range;
        const g::Vec3 hitPosition{rayOrigin.x + rayDir.x * entry, rayOrigin.y + rayDir.y * entry,
                                  rayOrigin.z + rayDir.z * entry};
        if (deferToPrimary) {
            if (shot->pendingVipCount < 4) {
                Shot::PendingVip& pending = shot->pendingVips[shot->pendingVipCount++];
                pending.entity = human;
                pending.position = hitPosition;
                const float px = hitPosition.x - shot->muzzle.x;
                const float py = hitPosition.y - shot->muzzle.y;
                const float pz = hitPosition.z - shot->muzzle.z;
                pending.distance = std::sqrt(px * px + py * py + pz * pz);
            }
            if (g_api && g_seenVipBounce.fetch_add(1) < 24) {
                const char* name = g::TemplateName(human);
                g_api->Log("ricochet VIP path: %s entry %.2f m, distance %.2f m, crouched=%d; deferred to primary trace",
                           name ? name : "?", entry, distance, crouched ? 1 : 0);
            }
            continue;
        }
        if (count >= trace.capacity) {
            continue;
        }
        g::RaycastResult hit{};
        hit.distance = entry;
        hit.entity = human;
        hit.position = hitPosition;
        const float len = std::sqrt(rayDir.x * rayDir.x + rayDir.y * rayDir.y + rayDir.z * rayDir.z);
        if (len > 0.0001f) {
            hit.normal = g::Vec3{-rayDir.x / len, -rayDir.y / len, -rayDir.z / len};
        }
        hit.blocking = true;
        int at = count;
        while (at > 0 && trace.out[at - 1].distance > entry) {
            trace.out[at] = trace.out[at - 1];
            --at;
        }
        trace.out[at] = hit;
        ++count;
        MarkPostHumanVip(shot, human);
        if (g_api && g_seenVipPath.fetch_add(1) < 24) {
            const char* name = g::TemplateName(human);
            g_api->Log("VIP path: %s entry %.2f m (ray %.2f), distance %.2f m, crouched=%d; synthetic hit inserted",
                       name ? name : "?", entry, range, distance, crouched ? 1 : 0);
        }
        return count;
    }
    return count;
}

inline int InsertPendingVipHits(Trace& trace, int count)
{
    Shot* shot = trace.shot;
    if (!shot || shot->pendingVipCount <= 0) {
        return count;
    }
    for (int p = 0; p < shot->pendingVipCount; ++p) {
        const Shot::PendingVip& pending = shot->pendingVips[p];
        if (!pending.entity || count >= trace.capacity) {
            continue;
        }
        bool present = false;
        for (int i = 0; i < count; ++i) {
            if (trace.out[i].entity == pending.entity) {
                present = true;
                break;
            }
        }
        if (present) {
            continue;
        }
        g::RaycastResult hit{};
        hit.distance = pending.distance;
        hit.entity = pending.entity;
        hit.position = pending.position;
        hit.blocking = true;
        int at = count;
        while (at > 0 && trace.out[at - 1].distance > hit.distance) {
            trace.out[at] = trace.out[at - 1];
            --at;
        }
        trace.out[at] = hit;
        ++count;
        MarkPostHumanVip(shot, pending.entity);
        if (g_api && g_seenVipBounce.fetch_add(1) < 48) {
            const char* name = g::TemplateName(pending.entity);
            g_api->Log("ricochet VIP synthetic hit inserted: %s at %.2f m", name ? name : "?", hit.distance);
        }
    }
    shot->pendingVipCount = 0;
    return count;
}

// Enemy HVTs are inserted after Apply by the VIP path. Resolve those synthetic hits through the same human
// pass-through roll, attenuation and AP carry as a normal living body, and stop the round at the HVT when it fails.
inline int ResolvePostHumanHits(Trace& trace, int count)
{
    Shot* shot = trace.shot;
    if (!shot || !g_config || g_config->humanMode == 0 || shot->postHumanVipCount <= 0 || !trace.out) {
        return count;
    }
    const int caliber = shot->caliber;
    const float bodyLoss = g_config->AttenuationAt(cfg::MAT_HUMAN, 0);
    const float bodyApLoss = g_config->PenetrationAttenuationAt(cfg::MAT_HUMAN, 0);
    int bodyCount = shot->humanBodiesPassed;
    float damageKept = 1.0f;
    float apKept = 1.0f;
    for (int k = 0; k < bodyCount; ++k) {
        damageKept *= bodyLoss;
        apKept *= bodyApLoss;
    }
    for (int i = 0; i < count; ++i) {
        void* entity = trace.out[i].entity;
        if (!entity) {
            continue;
        }
        bool tracked = false;
        for (int p = 0; p < shot->postHumanVipCount; ++p) {
            if (shot->postHumanVips[p] == entity) {
                tracked = true;
                break;
            }
        }
        if (!tracked) {
            continue;
        }
        if (!g::Human_humanType.Resolved() || g::Human_humanType(entity) != 1 ||
            !g::Entity_health.Resolved() || !(g::Entity_health(entity) > 0.0f)) {
            continue;
        }
        const int chance = g_config->HumanChanceAt(caliber, bodyCount);
        if (chance < 0) {
            continue; // vanilla human handling: leave the inserted VIP hit untouched
        }
        const float beforeFactor = shot->attenuation * damageKept;
        const float beforeAp = shot->penetrationAttenuation * apKept;
        MarkOne(shot, trace.out[i], beforeFactor, shot->critAttenuation, beforeAp);
        const bool pass = chance >= 100 || (chance > 0 && RollPercent() < chance);
        const char* name = g::TemplateName(entity);
        if (g_api && g_humanRollLogs.fetch_add(1) < 96) {
            g_api->Log("human roll: %s at %.2f m (HVT body %d), chance %d%% -> %s", name ? name : "?",
                       trace.out[i].distance, bodyCount, chance,
                       pass ? "passed" : "stopped (later hits removed)");
        }
        if (!pass) {
            trace.out[i].blocking = true;
            RecordHumanStop(trace.params.origin, trace.params.unitDir, trace.out[i].distance, entity);
            EndTraceAt(trace, &count, i + 1);
            break;
        }
        trace.out[i].blocking = false;
        ++bodyCount;
        damageKept *= bodyLoss;
        apKept *= bodyApLoss;
        const float afterFactor = shot->attenuation * damageKept;
        const float afterAp = shot->penetrationAttenuation * apKept;
        for (int j = i + 1; j < count; ++j) {
            if (trace.out[j].entity) {
                MarkOne(shot, trace.out[j], afterFactor, shot->critAttenuation, afterAp);
            }
        }
        AddDamageStep(shot, trace.out[i].distance, afterFactor);
    }
    shot->humanBodiesPassed = bodyCount;
    shot->humanApKept = apKept;
    return count;
}

inline void RayPost(DK2ML_Regs* regs, void*)
{
    Trace* trace = reinterpret_cast<Trace*>(static_cast<uintptr_t>(regs->scratch[0]));
    if (!trace) {
        return;
    }
    int count = static_cast<int>(static_cast<uint32_t>(regs->rax));
    if (count >= 0 && count <= trace->capacity) {
        if (g_config->debug && g_rayLog.fetch_add(1) < 4) {
            const char* name = count > 0 ? g::TemplateName(trace->out[0].entity) : nullptr;
            const char* surface = count > 0 ? g::TemplateName(trace->out[count - 1].entity) : nullptr;
            Debug("bullet ray: %d hit(s) of %d; nearest %s (blocking %d); farthest %s", count, trace->capacity,
                  name ? name : "<none>", count > 0 ? static_cast<int>(IsBlockingForShot(trace->out[0], trace->shot)) : 0,
                  surface ? surface : "<none>");
        }
        const int before = count;
        UpdateDeadBodyBlocks();
        count = InjectDeadBodyHits(*trace, count);
        Apply(*trace, &count);
        ScanFriendlies(*trace, count);
        PlayNearMisses(trace->shot, *trace, count);
        count = DetectEnemyVipPath(*trace, count);
        count = InsertPendingVipHits(*trace, count);
        count = ResolvePostHumanHits(*trace, count);
        if (count != before) {
            dk2ml::SetResult<int32_t>(regs, count);
        }
    }
    --g_traceDepth;
}

inline bool ShieldZeroDamage(void* target, void* damage)
{
    if (!g_config || !g_config->armorEnabled || !g_config->shieldBlocks || !target || !damage) {
        return false;
    }
    const unsigned long long now = GameNow();
    const unsigned seq = g_shieldHitSeq.load();
    const g::Vec3 from = dk2ml::At<g::Vec3>(damage, g::Damage_fromPos.Offset());
    const g::Vec3 to = dk2ml::At<g::Vec3>(damage, g::Damage_hitPos.Offset());
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const float len2 = dx * dx + dy * dy + dz * dz;
    for (unsigned n = 1; n <= 8; ++n) {
        const ShieldHit& hit = g_shieldHits[(seq + 8 - n) % 8];
        if (!hit.at || now - hit.at > 250) {
            continue;
        }
        // A shield carrier's own outgoing bullet starts at the carrier and can pass close to a previous
        // incoming-hit shield point. Never let that record zero the carrier's own shot against someone else.
        Shot* shooter = Current();
        if (shooter && hit.carrier && shooter->owner == hit.carrier) {
            continue;
        }
        if (target == hit.carrier) {
            continue; // the carrier's own damage follows the FHB shield outcome recorded by Armor::TakeDamage
        }
        // A shield hit near the damage origin is the shield carrier's own outgoing bullet (its client copy arrives
        // without a Shot context, so the owner test above cannot catch it). A real blocked round comes from farther
        // away and reaches the shield point before continuing to a target behind it.
        const float sx = hit.point.x - from.x;
        const float sy = hit.point.y - from.y;
        const float sz = hit.point.z - from.z;
        if (sx * sx + sy * sy + sz * sz < 4.0f) {
            continue;
        }
        // The line of fire must pass through this shield hit point, otherwise the damage is unrelated to that bullet.
        float t = 0.0f;
        if (len2 > 0.0001f) {
            t = ((hit.point.x - from.x) * dx + (hit.point.y - from.y) * dy + (hit.point.z - from.z) * dz) / len2;
        }
        if (t <= 0.02f || t >= 0.999f) {
            continue; // the shield point must lie strictly between the shot origin and the target hit
        }
        const float px = from.x + dx * t - hit.point.x;
        const float py = from.y + dy * t - hit.point.y;
        const float pz = from.z + dz * t - hit.point.z;
        if (px * px + py * py + pz * pz > 1.2f * 1.2f) {
            continue;
        }
        dk2ml::At<float>(damage, g::Damage_damage.Offset()) = 0.0f;
        dk2ml::At<float>(damage, g::Damage_critChance.Offset()) = 0.0f;
        if (g_api) {
            const char* name = g::TemplateName(target);
            g_api->Log("shield stopped the round: hit on %s ended at the shield", name ? name : "?");
        }
        return true;
    }
    return false;
}

struct PendingArmor {
    bool active = false;
    void* target = nullptr;
    float rawDamage = 0.0f;
    float retainedDamage = 0.0f;
    float beforeHealth = 0.0f;
    float fallbackAp = 0.0f;
    void* ammo = nullptr;
    int caliber = -1;
    float distance = 0.0f;
    g::Vec3 direction{};
    g::Vec3 hitPosition{};
    bool armorBlockedFxQueued = false;
    bool skipLimbFallback = false;
    bool armorPieceSeen = false;
    // Limb fallback applied through Armor::TakeDamage's outDamage before native health subtraction (body armour
    // coverage miss). The stored value mirrors the old late fallback for Damage.damage logging without rewriting
    // health after the native incapacitation roll.
    bool limbDamageApplied = false;
    float limbDamage = 0.0f;
    // Helmet hit that FHB judged as penetrated. The native second crit confirmation is forced to succeed so the
    // crit flag stays set; the native code then applies 100 damage, which EntityDamagePre corrects back to
    // helmetFinalDamage after health subtraction and the incapacitation roll.
    bool helmetCritRetained = false;
    float helmetFinalDamage = 0.0f;
    bool shieldBlocked = false;
    float penetrationAttenuation = 1.0f;
    void* damage = nullptr;
};
inline PendingArmor g_pendingArmor;

inline void RememberArmorContext(void* target, void* damage, Shot* shot, float rawDamage, float retainedDamage)
{
    g_pendingArmor = PendingArmor{};
    if (!g_config || !target || !damage || !(rawDamage > 0.0f) ||
        g::Damage_type(damage) != static_cast<int32_t>(g::DamageBullet.Get())) {
        return;
    }
    if (!g_config->armorEnabled && !IsEnemyVip(target)) {
        return;
    }
    PendingArmor& p = g_pendingArmor;
    p.active = true;
    p.target = target;
    p.damage = damage;
    p.rawDamage = rawDamage;
    p.retainedDamage = retainedDamage;
    if (g::Entity_health.Resolved()) {
        p.beforeHealth = g::Entity_health(target);
    }
    p.fallbackAp = g::Damage_ap.Resolved() ? static_cast<float>(g::Damage_ap(damage)) : 0.0f;
    if (shot) {
        p.ammo = shot->ammo;
        p.caliber = shot->caliber;
        p.direction = shot->direction;
        p.penetrationAttenuation = shot->penetrationAttenuation;
        for (int i = 0; i < shot->behindCount; ++i) {
            if (shot->behind[i].entity == target) {
                p.penetrationAttenuation = shot->behind[i].apFactor;
                break;
            }
        }
    }
    const g::Vec3 hit = g::Damage_hitPos(damage);
    p.hitPosition = hit;
    const g::Vec3 from = g::Damage_fromPos(damage);
    if (shot && shot->hasMuzzle) {
        const float dx = hit.x - shot->muzzle.x;
        const float dy = hit.y - shot->muzzle.y;
        const float dz = hit.z - shot->muzzle.z;
        p.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    } else {
        const float dx = hit.x - from.x;
        const float dy = hit.y - from.y;
        const float dz = hit.z - from.z;
        p.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
}

inline void RecordEffectiveAp(void* target, int ap);

// Record one resolved shield or body-armour layer on the current bullet. Later hits use its residual values.
inline void RecordArmorPass(void* entity, const g::Vec3& hit, const g::Vec3& direction, float damageKept,
                            float penetrationKept, bool stopped)
{
    Shot* shot = Current();
    if (!shot || !shot->bullet || !entity || shot->armorPassCount >= MAX_RECORD) {
        return;
    }
    if (damageKept < 0.0f) damageKept = 0.0f;
    if (damageKept > 1.0f) damageKept = 1.0f;
    if (penetrationKept < 0.0f) penetrationKept = 0.0f;
    if (penetrationKept > 1.0f) penetrationKept = 1.0f;
    if (!stopped && damageKept > 0.9999f && penetrationKept > 0.9999f) {
        return;
    }
    Shot::ArmorPass& pass = shot->armorPasses[shot->armorPassCount++];
    pass = Shot::ArmorPass{};
    pass.entity = entity;
    pass.x = hit.x;
    pass.y = hit.y;
    pass.z = hit.z;
    pass.dx = direction.x;
    pass.dy = direction.y;
    pass.dz = direction.z;
    pass.damageKept = damageKept;
    pass.penetrationKept = penetrationKept;
    pass.stopped = stopped;
}

inline g::Vec3 DamageIncomingDirection(void* damage)
{
    g::Vec3 dir{};
    if (!damage) {
        return dir;
    }
    dir = g::Damage_fromDir(damage);
    float len2 = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (!(len2 > 0.000001f)) {
        const g::Vec3 hit = g::Damage_hitPos(damage);
        const g::Vec3 from = g::Damage_fromPos(damage);
        dir = g::Vec3{hit.x - from.x, hit.y - from.y, hit.z - from.z};
        len2 = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    }
    if (len2 > 0.000001f) {
        const float inv = 1.0f / std::sqrt(len2);
        dir.x *= inv;
        dir.y *= inv;
        dir.z *= inv;
    }
    return dir;
}

// Is an earlier armour hit behind this target, along the target's own incoming bullet direction?
inline bool ArmorPassIsBehind(const Shot::ArmorPass& pass, const g::Vec3& hit, const g::Vec3& direction)
{
    const float dx = hit.x - pass.x;
    const float dy = hit.y - pass.y;
    const float dz = hit.z - pass.z;
    const float along = dx * direction.x + dy * direction.y + dz * direction.z;
    if (along <= 0.001f) {
        return false;
    }
    const float lateral2 = dx * dx + dy * dy + dz * dz - along * along;
    return lateral2 <= 1.0f; // within one metre of the same line of fire
}

// Carry the residual damage and AP of this bullet past every earlier penetrated armour/shield layer. A layer that
// stopped the round zeroes every later hit on the same line of fire.
inline void ApplyArmorCarry(const Shot* shot, void* target, void* damage, float* damageKept,
                            float* penetrationKept, int* layers, bool* stopped)
{
    if (damageKept) *damageKept = 1.0f;
    if (penetrationKept) *penetrationKept = 1.0f;
    if (layers) *layers = 0;
    if (stopped) *stopped = false;
    if (!shot || !target || !damage || shot->armorPassCount <= 0) {
        return;
    }
    const g::Vec3 hit = g::Damage_hitPos(damage);
    const g::Vec3 direction = DamageIncomingDirection(damage);
    if (!(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z > 0.5f)) {
        return;
    }
    for (int i = 0; i < shot->armorPassCount; ++i) {
        const Shot::ArmorPass& pass = shot->armorPasses[i];
        // This target's own shield/armour layers were already applied to the current Damage object.
        if (pass.entity == target) {
            continue;
        }
        // A multi-pellet shot can trace several rays under one Fire call. Only a hit on the same ray inherits this
        // pass; comparing directions keeps another pellet's armour loss from changing this pellet.
        if (pass.dx * direction.x + pass.dy * direction.y + pass.dz * direction.z < 0.9999f) {
            continue;
        }
        if (!ArmorPassIsBehind(pass, hit, direction)) {
            continue;
        }
        if (layers) ++(*layers);
        if (pass.stopped) {
            if (stopped) *stopped = true;
            return;
        }
        if (damageKept) *damageKept *= pass.damageKept;
        if (penetrationKept) *penetrationKept *= pass.penetrationKept;
    }
}

// Reflect the FHB-effective AP into the native Damage field so human-readable game logs match the armor roll.
inline void WriteEffectiveAp(void* target, void* damage)
{
    if (!g_config || !g_config->armorEnabled || !g::Damage_ap.Resolved() || !g_pendingArmor.active ||
        g_pendingArmor.target != target || !damage || !g_pendingArmor.ammo) {
        return;
    }
    if (!g::Damage_type.Resolved() ||
        g::Damage_type(damage) != static_cast<int32_t>(g::DamageBullet.Get())) {
        return;
    }
    const float ap = AmmoApForRule(g_pendingArmor.ammo, g_pendingArmor.distance) *
                     g_pendingArmor.penetrationAttenuation;
    const int32_t value = static_cast<int32_t>(ap + 0.5f);
    g::Damage_ap(damage) = value;
    RecordEffectiveAp(target, value);
}

struct ArmorHealthProbe {
    bool active = false;
    void* target = nullptr;
    float before = 0.0f;
    float applied = 0.0f;
    bool penetrated = false;
    bool limb = false;
    bool vip = false;
    bool shield = false;
};
inline ArmorHealthProbe g_armorHealthProbe;

// The server has already applied the blunt damage. The client call for the same target is visual only in the
// stock bullet path; zeroing its copy suppresses the original hit/blood particles without removing server damage.
struct ArmorBluntClientSuppression {
    bool active = false;
    void* target = nullptr;
    uint32_t entityId = 0;
    unsigned long long at = 0;
};
inline ArmorBluntClientSuppression g_armorBluntClient;

struct ArmorClientResult {
    bool active = false;
    bool penetrated = false;
    uint32_t entityId = 0;
    void* target = nullptr;
    float damage = 0.0f;
    unsigned long long at = 0;
    bool consumed = false;
    bool limb = false;
    bool vip = false;
    bool shield = false;
};
inline ArmorClientResult g_armorClientResults[16];
inline unsigned g_armorClientNext = 0;

struct EffectiveApRecord {
    uint32_t entityId = 0;
    int ap = 0;
    unsigned long long at = 0;
};
inline EffectiveApRecord g_effectiveApRecords[16];
inline unsigned g_effectiveApNext = 0;

inline void RecordEffectiveAp(void* target, int ap)
{
    EffectiveApRecord& record = g_effectiveApRecords[g_effectiveApNext++ % 16];
    record = EffectiveApRecord{};
    record.entityId = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
    record.ap = ap;
    record.at = GameNow();
}

inline bool ApplyRecordedEffectiveAp(void* target, void* damage)
{
    if (!g::Entity_id.Resolved() || !g::Damage_ap.Resolved() || !target || !damage) {
        return false;
    }
    const uint32_t id = g::Entity_id(target);
    const unsigned long long now = GameNow();
    for (int i = 1; i <= 16; ++i) {
        const EffectiveApRecord& record =
            g_effectiveApRecords[(g_effectiveApNext + 16 - static_cast<unsigned>(i)) % 16];
        if (record.entityId == id && record.at != 0 && now - record.at <= 1000) {
            g::Damage_ap(damage) = record.ap;
            return true;
        }
    }
    return false;
}

inline void RecordArmorClientResult(void* target, bool penetrated, float damage, bool limb = false,
                                     bool vip = false, bool shield = false)
{
    ArmorClientResult& r = g_armorClientResults[g_armorClientNext++ % 16];
    r = ArmorClientResult{};
    r.active = true;
    r.penetrated = penetrated;
    r.entityId = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
    r.target = target;
    r.damage = damage;
    r.at = GameNow();
    r.limb = limb;
    r.vip = vip;
    r.shield = shield;
}

inline ArmorClientResult* FindArmorClientResult(void* target)
{
    const uint32_t id = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
    const unsigned long long now = GameNow();
    for (int i = 1; i <= 16; ++i) {
        ArmorClientResult& r = g_armorClientResults[(g_armorClientNext + 16 - static_cast<unsigned>(i)) % 16];
        if (!r.active || r.consumed || now - r.at > 1000) {
            continue;
        }
        if ((id != 0 && r.entityId == id) || (id == 0 && r.target == target)) {
            return &r;
        }
    }
    return nullptr;
}

inline void ApplyArmorToDamage(void* target, void* damage)
{
    if (!g_config || !g_config->armorEnabled || !g_pendingArmor.active ||
        g_pendingArmor.target != target || !damage || !g::Damage_type.Resolved() ||
        g::Damage_type(damage) != static_cast<int32_t>(g::DamageBullet.Get())) {
        return;
    }
    if (!g::Damage_flagArmorHit.Resolved() || !g::Damage_flagCritHit.Resolved()) {
        return;
    }
    const bool armorFlag = g::Damage_flagArmorHit(damage) != 0;
    if (g_config->armorUseDk2Coverage && !armorFlag) {
        return;
    }
    // Armor::TakeDamage also sets flag_armorHit when the coverage roll misses or when the native AP beats
    // the protection. Only a native block leaves the damage value at zero; leave every other case untouched.
    const float nativeDamage = g::Damage_damage(damage);
    if (nativeDamage > 0.0f) {
        if ((g_config->debug || g_config->armorDebugLog) && g_api) {
            const char* name = g::TemplateName(target);
            g_api->Log("armor skip %s: armorHit flag but native damage %.2f (coverage miss or native AP penetration)",
                       name ? name : "?", nativeDamage);
        }
        return;
    }
    const bool crit = g::Damage_flagCritHit(damage) != 0;
    ArmorArc helmetArc;
    bool helmet = false;
    if (crit) {
        helmetArc = SelectHelmetArc(target);
        if (helmetArc.valid) {
            if (!g_config->armorHelmetEnabled) {
                return; // let the game's native helmet block stand
            }
            helmet = true;
        }
    }
    const ArmorArc arc = helmet ? helmetArc
                                : SelectTorsoArc(target, g_pendingArmor.direction,
                                                 g_config->armorUseProtectionArc);
    if (!arc.valid) {
        return; // no authored <Params>/<ProtectionArc>, coverage 0, or protection 0: leave the game alone
    }
    const float baseDamage = g_config->armorUsesSurfaceRetention ? g_pendingArmor.retainedDamage
                                                                 : g_pendingArmor.rawDamage;
    const float bluntBase = g_config->bluntUsesSurfaceRetention ? g_pendingArmor.retainedDamage
                                                                 : g_pendingArmor.rawDamage;
    if (!(baseDamage > 0.0f)) {
        return;
    }
    float pen = 0.0f;
    bool havePen = false;
    const bulletfx::Rule* apRule = g_pendingArmor.ammo ? BulletRuleForAmmo(g_pendingArmor.ammo) : nullptr;
    if (apRule && apRule->hasArmorPenetration) {
        // An explicit XML override is authoritative over the armor AP source setting too.
        pen = apRule->armorPenetration;
        havePen = true;
    } else if (g_config->armorUseAmmoAp && g_pendingArmor.ammo && g::Ammo_ap.Resolved()) {
        const float d0 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 0);
        const float d1 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 4);
        const float v0 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 8);
        const float v1 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 12);
        if (d0 != 0.0f || d1 != 0.0f || v0 != 0.0f || v1 != 0.0f) {
            pen = AmmoApForRule(g_pendingArmor.ammo, g_pendingArmor.distance);
            havePen = true;
        }
    }
    if (!havePen && g_config->armorFallbackCaliberAp && g_pendingArmor.caliber >= 0 &&
        g_pendingArmor.caliber < static_cast<int>(g_config->calibers.size())) {
        const float caliberAp = g_config->calibers[g_pendingArmor.caliber].armorAp;
        if (caliberAp > 0.0f) {
            pen = caliberAp;
            havePen = true;
        }
    }
    if (!havePen) {
        pen = g_config->armorDefaultAp;
    }
    pen *= g_pendingArmor.penetrationAttenuation;
    const float thr = arc.protection;
    const float ref = ArmorReferenceMax(helmet);
    const float roll = static_cast<float>(NextRandom()) / 4294967296.0f;
    const ArmorOutcome out = EvaluateArmor(thr, pen, baseDamage, bluntBase, ref, helmet, roll, *g_config);
    g_armorHealthProbe = ArmorHealthProbe{};
    if (g::Entity_health.Resolved()) {
        g_armorHealthProbe.active = true;
        g_armorHealthProbe.target = target;
        g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
        g_armorHealthProbe.penetrated = out.penetrated;
    }
    float& amount = g::Damage_damage(damage);
    if (out.penetrated) {
        amount = out.finalDamage;
    } else {
        amount = out.bluntDamage;
        const uint32_t id = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
        g_armorBluntClient = ArmorBluntClientSuppression{true, target, id, GameNow()};
    }
    if (out.penetrated) {
        g_armorBluntClient.active = false;
    }
    g_armorHealthProbe.applied = amount;
    if (g::Damage_critChance.Resolved() && !out.penetrated) {
        // A blunt impact is not a critical bullet hit.
        g::Damage_critChance(damage) = 0.0f;
    }
    if ((g_config->debug || g_config->armorDebugLog) && g_api) {
        const char* name = g::TemplateName(target);
        const char* ammoName = g_pendingArmor.ammo ? g::AmmoName(g_pendingArmor.ammo) : nullptr;
        if (out.penetrated) {
            g_api->Log("armor %s PEN: thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f red=%.3f final=%.2f ref=%.1f ammo=%s%s",
                       helmet ? "helmet" : "torso", thr, pen, out.diff, out.probability, roll, baseDamage,
                       out.reduction, out.finalDamage, ref, ammoName ? ammoName : "?",
                       g_config->armorLogVerbose ? (name ? name : "?") : "");
        } else {
            g_api->Log("armor %s BLUNT: thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f blunt=%.2f ref=%.1f ammo=%s%s",
                       helmet ? "helmet" : "torso", thr, pen, out.diff, out.probability, roll, bluntBase,
                       out.bluntDamage, ref, ammoName ? ammoName : "?",
                       g_config->armorLogVerbose ? (name ? name : "?") : "");
        }
    }
}

struct ArmorPendingComputation {
    bool valid = false;
    bool helmet = false;
    bool shield = false;
    float baseDamage = 0.0f;
    float bluntBase = 0.0f;
    float pen = 0.0f;
    float thr = 0.0f;
    float ref = 0.0f;
    float roll = 0.0f;
    ArmorOutcome out;
};

inline ArmorPendingComputation ComputePendingArmor(void* target, bool helmet, void* shield = nullptr)
{
    ArmorPendingComputation result;
    if (!g_config || !target || !g_pendingArmor.active) {
        return result;
    }
    const bool shieldHit = shield != nullptr;
    ArmorArc arc;
    if (shieldHit) {
        // The game already rolled this shield's coverage and angle. Select the matching protection level without
        // re-rolling coverage; the armor outcome below replaces only the native penetration result.
        arc = SelectShieldArc(shield, target, g_pendingArmor.direction);
        helmet = false;
    } else {
        arc = helmet ? SelectHelmetArc(target)
                     : SelectTorsoArc(target, g_pendingArmor.direction, g_config->armorUseProtectionArc);
    }
    if (!arc.valid || (helmet && !g_config->armorHelmetEnabled)) {
        return result;
    }
    const float baseDamage = g_config->armorUsesSurfaceRetention ? g_pendingArmor.retainedDamage
                                                                 : g_pendingArmor.rawDamage;
    const float bluntBase = shieldHit ? 0.0f
                                      : (g_config->bluntUsesSurfaceRetention ? g_pendingArmor.retainedDamage
                                                                            : g_pendingArmor.rawDamage);
    if (!(baseDamage > 0.0f)) {
        return result;
    }
    float pen = 0.0f;
    bool havePen = false;
    const bulletfx::Rule* apRule = g_pendingArmor.ammo ? BulletRuleForAmmo(g_pendingArmor.ammo) : nullptr;
    if (apRule && apRule->hasArmorPenetration) {
        pen = apRule->armorPenetration;
        havePen = true;
    } else if (g_config->armorUseAmmoAp && g_pendingArmor.ammo && g::Ammo_ap.Resolved()) {
        const float d0 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 0);
        const float d1 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 4);
        const float v0 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 8);
        const float v1 = dk2ml::At<float>(g_pendingArmor.ammo, g::Ammo_ap.Offset() + 12);
        if (d0 != 0.0f || d1 != 0.0f || v0 != 0.0f || v1 != 0.0f) {
            pen = AmmoApForRule(g_pendingArmor.ammo, g_pendingArmor.distance);
            havePen = true;
        }
    }
    if (!havePen && g_config->armorFallbackCaliberAp && g_pendingArmor.caliber >= 0 &&
        g_pendingArmor.caliber < static_cast<int>(g_config->calibers.size())) {
        const float caliberAp = g_config->calibers[g_pendingArmor.caliber].armorAp;
        if (caliberAp > 0.0f) {
            pen = caliberAp;
            havePen = true;
        }
    }
    if (!havePen) {
        pen = g_config->armorDefaultAp;
    }
    pen *= g_pendingArmor.penetrationAttenuation;
    result.valid = true;
    result.helmet = helmet;
    result.shield = shieldHit;
    result.baseDamage = baseDamage;
    result.bluntBase = bluntBase;
    result.pen = pen;
    result.thr = arc.protection;
    result.ref = ArmorReferenceMax(helmet);
    result.roll = static_cast<float>(NextRandom()) / 4294967296.0f;
    result.out = EvaluateArmor(result.thr, pen, baseDamage, bluntBase, result.ref, helmet, result.roll, *g_config);
    return result;
}

// Damage carried into the current armor layer. After a penetrated shield or an earlier armor layer, these fields hold
// the residual damage, while Damage::damage can still hold the pre-layer value. Limb fallback is an alternative to a
// covered armor hit, so it must scale the same residual; using Damage::damage there would undo the shield reduction
// (for example, 5.56 M855 shield PEN leaves 30.17, but an armored limb fallback on the raw 50.28 dealt 30.17 instead of
// 18.10). Keep this in sync with the base damage used by ComputePendingArmor.
inline float CarriedArmorDamage()
{
    if (!g_config) {
        return 0.0f;
    }
    return g_config->armorUsesSurfaceRetention ? g_pendingArmor.retainedDamage : g_pendingArmor.rawDamage;
}

struct ArmorCallCapture {
    bool active = false;
    bool helmet = false;
    bool shield = false;
    void* target = nullptr;
    void* piece = nullptr;
    float* outDamage = nullptr;
    float* outCrit = nullptr;
};
inline ArmorCallCapture g_armorCall;

inline int ArmorDamagePre(DK2ML_Regs* regs, void*)
{
    g_armorCall = ArmorCallCapture{};
    if (!g_config || !g_pendingArmor.active) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (g_pendingArmor.shieldBlocked) {
        return DK2ML_CALL_ORIGINAL; // shield stopped this round: leave the native zero damage for body armour
    }
    if (!g_config->armorEnabled && !IsEnemyVip(g_pendingArmor.target)) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* armor = dk2ml::Arg<void*>(regs, 0);
    void* tmpl = EquipmentTemplateOf(armor);
    if (!tmpl || !g::EquipmentTemplate_type.Resolved()) {
        return DK2ML_CALL_ORIGINAL;
    }
    const int32_t type = dk2ml::At<int32_t>(tmpl, g::EquipmentTemplate_type.Offset());
    const bool shieldHit = type == g::EquipmentTypeShield;
    if (type != g::EquipmentTypeArmor && type != g::EquipmentTypeHelmet && type != g::EquipmentTypeHelmetNVG &&
        !shieldHit) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (shieldHit && !g_config->shieldBlocks) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (shieldHit) {
        // The native shield call receives the actual Damage.fromDir, which may differ from shot->direction after a
        // ricochet. Use that vector for the FHB arc selection so it matches the arc native Armor::TakeDamage used.
        const g::Vec3* incoming = reinterpret_cast<const g::Vec3*>(DK2ML_Arg(regs, 4));
        if (incoming) {
            g_pendingArmor.direction = *incoming;
        }
    }
    if (!shieldHit) {
        g_pendingArmor.armorPieceSeen = true;
    }
    g_armorHealthProbe = ArmorHealthProbe{};
    g_armorBluntClient.active = false;
    float* outDamage = dk2ml::Arg<float*>(regs, 8);
    float* outCrit = dk2ml::Arg<float*>(regs, 9);
    if (!outDamage) {
        return DK2ML_CALL_ORIGINAL;
    }
    g_armorCall.active = true;
    g_armorCall.helmet = !shieldHit && type != g::EquipmentTypeArmor;
    g_armorCall.shield = shieldHit;
    g_armorCall.target = g_pendingArmor.target;
    g_armorCall.piece = armor;
    g_armorCall.outDamage = outDamage;
    g_armorCall.outCrit = outCrit;
    return DK2ML_CALL_ORIGINAL;
}

// The native Armor::TakeDamage call has already selected the shield arc and rolled its coveragePercent. Keep that
// coverage result, then replace only the penetration outcome with the FHB armor model. A shield that stops the
// round deals no blunt damage: it is a hard stop, not a blunt hit against body armour.
inline void FinishShieldArmor(DK2ML_Regs* regs, const ArmorCallCapture& call)
{
    const ArmorPendingComputation result = ComputePendingArmor(call.target, false, call.piece);
    if (!result.valid) {
        return; // arc/direction unavailable or malformed data: keep the native shield result
    }
    g_pendingArmor.armorPieceSeen = true; // native coverage passed for this shield

    const bool penetrated = result.out.penetrated;
    const g::Vec3 passDirection = DamageIncomingDirection(g_pendingArmor.damage);
    *call.outDamage = penetrated ? result.out.finalDamage : 0.0f;
    if (call.outCrit) {
        *call.outCrit = 0.0f;
    }

    if (penetrated) {
        // Body armour/helmet stages that follow must use the shield-reduced damage as their starting value.
        const float damageKept = result.baseDamage > 0.0f ? result.out.finalDamage / result.baseDamage : 0.0f;
        RecordArmorPass(call.target, g_pendingArmor.hitPosition, passDirection, damageKept,
                        g_config->shieldApRetention, false);
        g_pendingArmor.rawDamage = *call.outDamage;
        g_pendingArmor.retainedDamage = *call.outDamage;
        g_pendingArmor.penetrationAttenuation *= g_config->shieldApRetention;
        WriteEffectiveAp(call.target, g_pendingArmor.damage);
        g_armorBluntClient.active = false;
        DK2ML_SetResult(regs, 0); // report a penetrating shield hit to the native caller
    } else {
        RecordArmorPass(call.target, g_pendingArmor.hitPosition, passDirection, 0.0f, 0.0f, true);
        g_pendingArmor.shieldBlocked = true;
        g_pendingArmor.skipLimbFallback = true;
        const uint32_t id = g::Entity_id.Resolved() ? g::Entity_id(call.target) : 0;
        g_armorBluntClient = ArmorBluntClientSuppression{true, call.target, id, GameNow()};
        Shot* shot = Current();
        RecordShieldHit(call.target, g_pendingArmor.hitPosition, shot ? shot->owner : nullptr,
                        static_cast<int>(result.thr));
        DK2ML_SetResult(regs, 1); // report the blocked shield hit so flag_shieldHit matches the final outcome
    }

    if (g::Entity_health.Resolved()) {
        g_armorHealthProbe = ArmorHealthProbe{};
        g_armorHealthProbe.active = true;
        g_armorHealthProbe.target = call.target;
        g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
        g_armorHealthProbe.applied = *call.outDamage;
        g_armorHealthProbe.penetrated = penetrated;
        g_armorHealthProbe.shield = true;
    }

    RecordArmorClientResult(call.target, penetrated, *call.outDamage, false, false, true);
    if ((g_config->debug || g_config->armorDebugLog) && g_api) {
        const char* name = g::TemplateName(call.target);
        const char* ammoName = g_pendingArmor.ammo ? g::AmmoName(g_pendingArmor.ammo) : nullptr;
        if (penetrated) {
            g_api->Log("shield PEN: %s thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f red=%.3f "
                       "final=%.2f ref=%.1f ammo=%s coverage=native ap_after=%.1f",
                       name ? name : "?", result.thr, result.pen, result.out.diff, result.out.probability,
                       result.roll, result.baseDamage, result.out.reduction, result.out.finalDamage, result.ref,
                       ammoName ? ammoName : "?", result.pen * g_config->shieldApRetention);
        } else {
            g_api->Log("shield BLOCK: %s thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f ref=%.1f "
                       "ammo=%s coverage=native blunt=0",
                       name ? name : "?", result.thr, result.pen, result.out.diff, result.out.probability,
                       result.roll, result.baseDamage, result.ref, ammoName ? ammoName : "?");
        }
    }
}

inline void ArmorDamagePost(DK2ML_Regs* regs, void*)
{
    const ArmorCallCapture call = g_armorCall;
    g_armorCall = ArmorCallCapture{};
    if (!call.active || !call.outDamage || !g_config || !g_pendingArmor.active) {
        return;
    }
    if (!g_config->armorEnabled && !IsEnemyVip(call.target)) {
        return;
    }
    // A false return is native AP penetration; a true return with non-zero damage is a coverage
    // miss (the fallback limb-damage case). Both a native block and a covered native penetration
    // must go through the FHB probability table.
    const bool nativePenetration = dk2ml::Result<uint8_t>(regs) == 0;
    if (!nativePenetration && *call.outDamage > 0.0f) {
        // Coverage miss: Human_Server::TakeDamage is about to subtract this outDamage from health and then roll
        // incapacitation (which writes a -10000 health marker on success). Replace the native limb fallback here,
        // before that subtraction. Overwriting health later (in EntityDamagePre) erased the marker and made every
        // lethal limb hit kill outright.
        if (!call.helmet && !call.shield && g_config->armorEnabled && g_config->armorLimbDamageEnabled &&
            !g_armorHealthProbe.active && !g_pendingArmor.skipLimbFallback && !IsEnemyVip(call.target) &&
            g_pendingArmor.damage && g::Damage_damage.Resolved() && g::Entity_health.Resolved()) {
            const float fullDamage = CarriedArmorDamage();
            const float limbDamage = fullDamage * (g_config->armorLimbDamagePercent / 100.0f);
            if (fullDamage > 0.0f && limbDamage < fullDamage) {
                *call.outDamage = limbDamage;
                g_pendingArmor.limbDamageApplied = true;
                g_pendingArmor.limbDamage = limbDamage;
                g_armorHealthProbe = ArmorHealthProbe{};
                g_armorHealthProbe.active = true;
                g_armorHealthProbe.target = call.target;
                g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
                g_armorHealthProbe.applied = limbDamage;
                g_armorHealthProbe.limb = true;
                RecordArmorClientResult(call.target, true, limbDamage, true);
            }
        }
        return; // coverage miss
    }
    if (call.shield) {
        FinishShieldArmor(regs, call);
        return;
    }
    if (nativePenetration) {
        g_pendingArmor.skipLimbFallback = true;
    }
    if (IsEnemyVip(call.target)) {
        // HVTs are inserted by the FHB VIP friendly-fire path. Keep that path effective even
        // when their VIP outfit has very high protection: bypass the normal armor conversion.
        g_pendingArmor.skipLimbFallback = true;
        if (*call.outDamage > 0.0f) {
            return;
        }
        const float bypassDamage = g_config->armorUsesSurfaceRetention ? g_pendingArmor.retainedDamage
                                                                       : g_pendingArmor.rawDamage;
        if (!(bypassDamage > 0.0f)) {
            return;
        }
        *call.outDamage = bypassDamage;
        if (call.outCrit) {
            *call.outCrit = 0.0f;
        }
        g_armorHealthProbe = ArmorHealthProbe{};
        g_armorHealthProbe.active = true;
        g_armorHealthProbe.target = call.target;
        g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
        g_armorHealthProbe.applied = bypassDamage;
        g_armorHealthProbe.vip = true;
        RecordArmorClientResult(call.target, true, bypassDamage, false, true);
        if ((g_config->debug || g_config->armorDebugLog) && g_api) {
            const char* name = g::TemplateName(call.target);
            g_api->Log("armor HVT bypass: %s before=%.2f damage=%.2f",
                       name ? name : "?", g_pendingArmor.beforeHealth, bypassDamage);
        }
        return;
    }
    const ArmorPendingComputation result = ComputePendingArmor(call.target, call.helmet);
    if (!result.valid) {
        return;
    }
    const g::Vec3 passDirection = DamageIncomingDirection(g_pendingArmor.damage);
    if (!result.out.penetrated && !g_pendingArmor.armorBlockedFxQueued) {
        g_pendingArmor.armorBlockedFxQueued = true;
        // Armour stopped the round: use the wall-style single-burst dust as the non-penetration feedback.
        PushFx(cfg::MAT_WALL, g_pendingArmor.hitPosition,
               g::Vec3{-g_pendingArmor.direction.x, -g_pendingArmor.direction.y, -g_pendingArmor.direction.z}, true);
    }
    *call.outDamage = result.out.penetrated ? result.out.finalDamage : result.out.bluntDamage;
    if (call.helmet && result.out.penetrated && call.outCrit) {
        // Only critical hits reach the helmet, so the crit already passed the native roll. The helmet was
        // penetrated by FHB: keep the crit flag by forcing the native post-helmet confirmation to succeed. The
        // native path then temporarily substitutes 100 damage; EntityDamagePre restores the FHB damage after the
        // native health subtraction and incapacitation roll. Helmet blocks/blunt and torso armour still clear
        // outCrit so their FHB damage cannot be replaced by the native 100-damage crit.
        *call.outCrit = 100.0f;
        g_pendingArmor.helmetCritRetained = true;
        g_pendingArmor.helmetFinalDamage = result.out.finalDamage;
    } else if (call.outCrit) {
        *call.outCrit = 0.0f;
    }
    if (result.out.penetrated) {
        const float damageKept = result.baseDamage > 0.0f ? result.out.finalDamage / result.baseDamage : 0.0f;
        RecordArmorPass(call.target, g_pendingArmor.hitPosition, passDirection, damageKept,
                        g_config->armorApRetention, false);
        g_pendingArmor.penetrationAttenuation *= g_config->armorApRetention;
        g_pendingArmor.rawDamage = result.out.finalDamage;
        g_pendingArmor.retainedDamage = result.out.finalDamage;
        WriteEffectiveAp(call.target, g_pendingArmor.damage);
    } else {
        RecordArmorPass(call.target, g_pendingArmor.hitPosition, passDirection, 0.0f, 0.0f, true);
    }
    if (g::Entity_health.Resolved()) {
        g_armorHealthProbe = ArmorHealthProbe{};
        g_armorHealthProbe.active = true;
        g_armorHealthProbe.target = call.target;
        g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
        g_armorHealthProbe.applied = *call.outDamage;
        g_armorHealthProbe.penetrated = result.out.penetrated;
    }
    if (result.out.penetrated) {
        g_armorBluntClient.active = false;
    } else {
        const uint32_t id = g::Entity_id.Resolved() ? g::Entity_id(call.target) : 0;
        g_armorBluntClient = ArmorBluntClientSuppression{true, call.target, id, GameNow()};
    }
    RecordArmorClientResult(call.target, result.out.penetrated,
                            result.out.penetrated ? result.out.finalDamage : result.out.bluntDamage);
    if ((g_config->debug || g_config->armorDebugLog) && g_api) {
        const char* name = g::TemplateName(call.target);
        const char* ammoName = g_pendingArmor.ammo ? g::AmmoName(g_pendingArmor.ammo) : nullptr;
        if (result.out.penetrated) {
            g_api->Log("armor %s PEN: thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f red=%.3f final=%.2f ref=%.1f ammo=%s%s ap_after=%.1f",
                       result.helmet ? "helmet" : "torso", result.thr, result.pen, result.out.diff,
                       result.out.probability, result.roll, result.baseDamage, result.out.reduction,
                       result.out.finalDamage, result.ref, ammoName ? ammoName : "?",
                       g_config->armorLogVerbose ? (name ? name : "?") : "",
                       result.pen * g_config->armorApRetention);
        } else {
            g_api->Log("armor %s BLUNT: thr=%.1f pen=%.1f diff=%.1f p=%.3f roll=%.3f base=%.2f blunt=%.2f ref=%.1f ammo=%s%s",
                       result.helmet ? "helmet" : "torso", result.thr, result.pen, result.out.diff,
                       result.out.probability, result.roll, result.bluntBase, result.out.bluntDamage,
                       result.ref, ammoName ? ammoName : "?",
                       g_config->armorLogVerbose ? (name ? name : "?") : "");
        }
    }
}

inline int EntityDamagePre(DK2ML_Regs* regs, void*)
{
    if (!g_config) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* target = dk2ml::Arg<void*>(regs, 0);
    void* damage = dk2ml::Arg<void*>(regs, 1);
    if (!target || !damage) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (!g_config->armorEnabled && !IsEnemyVip(target)) {
        return DK2ML_CALL_ORIGINAL;
    }
    const bool match = g_pendingArmor.active && g_pendingArmor.target == target &&
                       g::Damage_type.Resolved() &&
                       g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get());
    if (!match) {
        return DK2ML_CALL_ORIGINAL;
    }
    const bool critical = g::Damage_flagCritHit.Resolved() && g::Damage_flagCritHit(damage) != 0;
    if (!g_armorHealthProbe.active && !g_pendingArmor.skipLimbFallback && !g_pendingArmor.limbDamageApplied &&
        !critical && !IsEnemyVip(target) &&
        g_config->armorEnabled && g_config->armorLimbDamageEnabled &&
        g::Damage_damage.Resolved() && g::Entity_health.Resolved()) {
        bool coveragePassed = g_pendingArmor.armorPieceSeen;
        if (!coveragePassed) {
            // A human with no armour has no native coverage roll. Simulate the configurable
            // unarmored coverage percentage for the limb fallback only.
            const float roll = static_cast<float>(NextRandom()) / 4294967296.0f;
            coveragePassed = roll < g_config->armorUnarmoredCoveragePercent / 100.0f;
        }
        if (coveragePassed) {
            const float nativeDamage = CarriedArmorDamage();
            const float limbDamage = nativeDamage * (g_config->armorLimbDamagePercent / 100.0f);
            if (nativeDamage > 0.0f && limbDamage < nativeDamage) {
                const float fhbHealth = g_pendingArmor.beforeHealth - limbDamage;
                const float nativeHealth = g::Entity_health(target);
                g::Damage_damage(damage) = limbDamage;
                // Native Human_Server::TakeDamage has already applied its damage and may have set the -10000
                // incapacitation marker. Keep that marker when FHB's limb damage is also lethal; otherwise the
                // direct write would turn an incapacitated human into a dead one.
                if (!(nativeHealth <= -9999.5f && fhbHealth <= 0.0f)) {
                    g::Entity_health(target) = fhbHealth;
                }
                g_armorHealthProbe = ArmorHealthProbe{};
                g_armorHealthProbe.active = true;
                g_armorHealthProbe.target = target;
                g_armorHealthProbe.before = g_pendingArmor.beforeHealth;
                g_armorHealthProbe.applied = limbDamage;
                g_armorHealthProbe.limb = true;
                RecordArmorClientResult(target, true, limbDamage, true);
            }
        }
    }
    if (g_pendingArmor.limbDamageApplied && !critical && g::Damage_damage.Resolved()) {
        // Native health subtraction already used this value through Armor::TakeDamage's outDamage; mirror it into
        // Damage.damage for downstream hooks/logging, as the previous late fallback did.
        g::Damage_damage(damage) = g_pendingArmor.limbDamage;
    }
    if (g_pendingArmor.helmetCritRetained && critical && g::Entity_health.Resolved()) {
        // The native path applied its forced 100-damage crit and ran the incapacitation roll with the retained crit
        // flag. Restore the FHB helmet damage now; keep the -10000 incapacitation marker when the FHB damage is
        // also lethal (otherwise a non-lethal FHB hit could leave a rolled marker behind).
        const float fhbHealth = g_pendingArmor.beforeHealth - g_pendingArmor.helmetFinalDamage;
        const float nativeHealth = g::Entity_health(target);
        if (!(nativeHealth <= -9999.5f && fhbHealth <= 0.0f)) {
            g::Entity_health(target) = fhbHealth;
        }
        if (g::Damage_damage.Resolved()) {
            g::Damage_damage(damage) = g_pendingArmor.helmetFinalDamage;
        }
    }
    if (g_armorHealthProbe.active && g::Entity_health.Resolved()) {
        const float after = g::Entity_health(target);
        if ((g_config->debug || g_config->armorDebugLog) && g_api) {
            const float delta = g_armorHealthProbe.before - after;
            const char* name = g::TemplateName(target);
            g_api->Log("armor %s %s: before=%.2f after=%.2f delta=%.2f expected=%.2f result=%s",
                       g_armorHealthProbe.vip ? "hvt" :
                       (g_armorHealthProbe.limb ? "limb" : (g_armorHealthProbe.shield ? "shield" : "health")),
                       name ? name : "?",
                       g_armorHealthProbe.before, after, delta, g_armorHealthProbe.applied,
                       delta > 0.0001f ? "APPLIED" : "NO_CHANGE");
        }
        g_armorHealthProbe = ArmorHealthProbe{};
    }
    g_pendingArmor.active = false;
    return DK2ML_CALL_ORIGINAL;
}

inline void EntityDamagePost(DK2ML_Regs* regs, void*)
{
    if (!g_armorHealthProbe.active || !g::Entity_health.Resolved()) {
        return;
    }
    // Argument registers may be clobbered by the original call; the probe captured the target in pre.
    (void)regs;
    void* target = g_armorHealthProbe.target;
    const float after = g::Entity_health(target);
    if ((g_config->debug || g_config->armorDebugLog) && g_api) {
        const float delta = g_armorHealthProbe.before - after;
        const char* name = g::TemplateName(target);
        g_api->Log("armor health %s: before=%.2f after=%.2f delta=%.2f expected=%.2f result=%s",
                   name ? name : "?", g_armorHealthProbe.before, after, delta, g_armorHealthProbe.applied,
                   delta > 0.0001f ? "APPLIED" : "NO_CHANGE");
    }
    g_armorHealthProbe = ArmorHealthProbe{};
}

inline void TriggerClientHitSound(void* target, void* damage, ArmorClientResult* result)
{
    if (!g_config || !g_config->sounds.enabled || !g::Damage_hitPos.Resolved()) {
        return;
    }
    bool armorBlocked = false;
    bool playHit = false;
    if (result) {
        if (result->shield) {
            playHit = false; // vanilla shield impact stays native
        } else if (result->penetrated || result->limb || result->vip) {
            playHit = true; // passed the armour / hit flesh
        } else {
            playHit = true;
            armorBlocked = true; // body armour stopped the round
        }
    } else {
        playHit = true; // no armour result: unarmoured body hit
    }
    if (!playHit) {
        return;
    }
    const g::Vec3 point = g::Damage_hitPos(damage);
    bool selfHit = false;
    if (g::Entity_id.Resolved() && g::g_pGameServer.Resolved() && g::GetHumanEntity.Resolved() &&
        g::Human_humanType.Resolved()) {
        void* server = *g::g_pGameServer;
        void* serverHuman = server ? g::GetHumanEntity(server, g::Entity_id(target)) : nullptr;
        selfHit = serverHuman && g::Human_humanType(serverHuman) == 0;
    }
    if (g_api) {
        static std::atomic<long> hitSoundLogs{0};
        if (hitSoundLogs.fetch_add(1) < 24) {
            const char* name = g::TemplateName(target);
            g_api->Log("hit sound trigger: %s%s target=%s result=%p penetrated=%d shield=%d limb=%d",
                       armorBlocked ? "armor" : "flesh", selfHit ? " SELF" : "",
                       name ? name : "?", result,
                       result ? (result->penetrated ? 1 : 0) : -1,
                       result ? (result->shield ? 1 : 0) : -1,
                       result ? (result->limb ? 1 : 0) : -1);
        }
    }
    QueueHumanSound(armorBlocked, point, !selfHit);
}

inline void LogBluntServerDamage(void* target, const ArmorClientResult* result)
{
    if (!g_api || !result || !result->active || result->penetrated || result->shield) {
        return;
    }
    static std::atomic<long> logs{0};
    if (logs.fetch_add(1) < 24) {
        const char* name = g::TemplateName(target);
        g_api->Log("armor blunt applied: %s serverBlunt=%.2f (client copy zeroed for visual suppression)",
                   name ? name : "?", result->damage);
    }
}

inline int ClientDamagePre(DK2ML_Regs* regs, void*)
{
    void* target = dk2ml::Arg<void*>(regs, 0);
    void* damage = dk2ml::Arg<void*>(regs, 1);
    if (!target || !damage) {
        return DK2ML_CALL_ORIGINAL;
    }
    // First Aid Kit and other healing effects use DAMAGE_BULLET with negative damage. Never apply
    // bullet AP/armor records or visual suppression to them; let the native heal path run unchanged.
    if (g::Damage_damage.Resolved() && !(g::Damage_damage(damage) > 0.0f)) {
        return DK2ML_CALL_ORIGINAL;
    }
    const bool bullet = g::Damage_type.Resolved() &&
                        g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get());
    if (bullet && g_config && g_config->armorEnabled && g_config->shieldBlocks && ShieldZeroDamage(target, damage)) {
        return DK2ML_SKIP_ORIGINAL; // a shield already stopped this round: no client hit effect on the target behind
    }
    if (bullet && g_config && g_config->humanMode != 0 && StoppedHumanBlocksHit(target, damage)) {
        return DK2ML_SKIP_ORIGINAL; // a human body stopped this round: no client hit effect on the target behind
    }
    if (bullet) {
        ArmorClientResult* stopped = FindArmorClientResult(target);
        if (stopped && !stopped->penetrated && !stopped->shield && !stopped->limb && !stopped->vip &&
            stopped->damage <= 0.0f) {
            stopped->consumed = true;
            return DK2ML_SKIP_ORIGINAL; // an earlier armour/shield layer ended the round on this target
        }
    }
    if (g_config && g_config->armorEnabled && g::Damage_type.Resolved() &&
        g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get())) {
        ApplyRecordedEffectiveAp(target, damage);
    }
    if (g_config && (g_config->debug || g_config->armorDebugLog) && g_api && g::Damage_type.Resolved() &&
        g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get())) {
        static std::atomic<long> clientLogs{0};
        if (clientLogs.fetch_add(1) < 8) {
            const uint32_t id = g::Entity_id.Resolved() ? g::Entity_id(target) : 0;
            g_api->Log("client hit: target=%p id=%u dmg=%.2f armor=%d crit=%d record=%d id=%u",
                       target, id, g::Damage_damage.Resolved() ? g::Damage_damage(damage) : -1.0f,
                       g::Damage_flagArmorHit.Resolved() ? static_cast<int>(g::Damage_flagArmorHit(damage)) : -1,
                       g::Damage_flagCritHit.Resolved() ? static_cast<int>(g::Damage_flagCritHit(damage)) : -1,
                       g_armorBluntClient.active ? 1 : 0, g_armorBluntClient.entityId);
        }
    }
    if (g_config && (g_config->armorEnabled || g_config->friendlyFireHvt) && g::Damage_type.Resolved() &&
        g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get()) &&
        g::Damage_damage.Resolved()) {
        ArmorClientResult* result = FindArmorClientResult(target);
        if (result) {
            const float nativeClientDamage = g::Damage_damage(damage);
            if (result->vip) {
                g::Damage_damage(damage) = result->damage;
                if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                    const char* name = g::TemplateName(target);
                    g_api->Log("client HVT friendly fire: %s damage=%.2f", name ? name : "?", result->damage);
                }
            } else if (result->limb) {
                g::Damage_damage(damage) = result->damage;
                if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                    const char* name = g::TemplateName(target);
                    g_api->Log("client limb: %s damage=%.2f", name ? name : "?", result->damage);
                }
            } else if (result->shield) {
                g::Damage_damage(damage) = result->damage;
                if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                    const char* name = g::TemplateName(target);
                    g_api->Log("client shield: %s damage=%.2f", name ? name : "?", result->damage);
                }
            } else if (result->penetrated) {
                if (nativeClientDamage <= 0.0001f) {
                    g::Damage_damage(damage) = result->damage;
                }
                if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                    const char* name = g::TemplateName(target);
                    g_api->Log("client armor PEN: %s damage=%.2f", name ? name : "?", result->damage);
                }
            } else {
                // Armour stopped the round: the server already applied the blunt health loss. Zero the client
                // damage copy unconditionally (it may be 0.2/0.5 here) so the stock client hit effect cannot
                // spawn blood particles for a non-penetrating blunt hit.
                LogBluntServerDamage(target, result);
                g::Damage_damage(damage) = 0.0f;
                if (g::Damage_critChance.Resolved()) {
                    g::Damage_critChance(damage) = 0.0f;
                }
                if (g::Damage_flagCritHit.Resolved()) {
                    g::Damage_flagCritHit(damage) = 0;
                }
                if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                    const char* name = g::TemplateName(target);
                    g_api->Log("armor blunt: suppressed client hit effects for %s", name ? name : "?");
                }
        }
        result->consumed = true;
        }
        TriggerClientHitSound(target, damage, result);
    }
    return DK2ML_CALL_ORIGINAL;
}

// Triview Assault replaces Human_Client's damage flow, so FHB skips ClientDamagePre there to avoid changing its
// damage. This read-only hook only reads the existing damage/hit position and queues the same hit feedback sound.
inline int ClientHitSoundPre(DK2ML_Regs* regs, void*)
{
    if (!g_config || !g_config->sounds.enabled) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* target = dk2ml::Arg<void*>(regs, 0);
    void* damage = dk2ml::Arg<void*>(regs, 1);
    if (!target || !damage || !g::Damage_type.Resolved() ||
        g::Damage_type(damage) != static_cast<int32_t>(g::DamageBullet.Get())) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (g::Damage_damage.Resolved() && !(g::Damage_damage(damage) > 0.0f)) {
        return DK2ML_CALL_ORIGINAL;
    }
    ArmorClientResult* result = FindArmorClientResult(target);
    TriggerClientHitSound(target, damage, result);
    if (result && !result->shield && !result->penetrated && !result->limb && !result->vip &&
        g::Damage_damage.Resolved()) {
        // Triview mode skips ClientDamagePre; suppress the same visual-only blunt copy here, so a blocked body
        // armour hit does not spawn blood particles. Server-side blunt health loss is already applied.
        LogBluntServerDamage(target, result);
        g::Damage_damage(damage) = 0.0f;
        if (g::Damage_critChance.Resolved()) {
            g::Damage_critChance(damage) = 0.0f;
        }
        if (g::Damage_flagCritHit.Resolved()) {
            g::Damage_flagCritHit(damage) = 0;
        }
    }
    if (result) {
        result->consumed = true; // ClientDamagePre is not installed in Triview mode, so consume it here.
    }
    return DK2ML_CALL_ORIGINAL;
}

inline int DamagePre(DK2ML_Regs* regs, void*)
{
    if (!Enabled() && !(g_config && (g_config->armorEnabled || g_config->friendlyFireHvt))) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* target = dk2ml::Arg<void*>(regs, 0);
    void* damage = dk2ml::Arg<void*>(regs, 1);
    if (!target || !damage) {
        return DK2ML_CALL_ORIGINAL;
    }
    // Negative DAMAGE_BULLET is a healing effect (for example First Aid Kit). Bypass all FHB bullet
    // scaling and armor context so its -damage is not turned into an armor block or blunt hit.
    if (g::Damage_damage.Resolved() && !(g::Damage_damage(damage) > 0.0f)) {
        g_pendingArmor = PendingArmor{};
        return DK2ML_CALL_ORIGINAL;
    }
    if (Enabled() && g_config && g_config->humanMode != 0 && StoppedHumanBlocksHit(target, damage)) {
        if (g_api && g_humanStopLogs.fetch_add(1) < 32) {
            const char* name = g::TemplateName(target);
            g_api->Log("human stop: hit on %s behind the stopped body skipped", name ? name : "?");
        }
        g_pendingArmor = PendingArmor{};
        return DK2ML_SKIP_ORIGINAL; // the bullet ended at the body: skip the engine's later hit behind it
    }
    if (g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get()) &&
        ShieldZeroDamage(target, damage)) {
        RecordArmorClientResult(target, false, 0.0f);
        return DK2ML_SKIP_ORIGINAL; // shield stopped the round: no damage call (and no hit effect) on the target behind
    }
    // A human hit by an eligible bullet queues the rule's timed phases. This is deliberately before any stat override
    // and before the normal FHB damage pipeline: the rule may zero damage, and the statuses must still fire. The phase
    // queue runs on later frames, after the hit has completed.
    const bulletfx::Rule* bulletRule = nullptr;
    if (Enabled() && g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get())) {
        Shot* hitShot = Current();
        if (hitShot && hitShot->bullet && hitShot->ammo) {
            const char* ammoName = g::AmmoName(hitShot->ammo);
            bulletRule = ammoName ? bulletfx::FindRule(ammoName) : nullptr;
            if (bulletRule) {
                QueueBulletRuleHit(bulletRule, hitShot, target);
            }
        }
    }
    if (g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get()) &&
        g_config && g::Damage_damage.Resolved()) {
        g::Damage_damage(damage) *= g_config->bulletDamageMultiplier;
    }
    if (bulletRule) {
        // These replace the ammo's base values for this hit, after FHB's global bullet multiplier and before the
        // surface attenuation / armor resolution below. A zero therefore stays zero through the rest of the pipeline.
        if (bulletRule->hasDamage) {
            g::Damage_damage(damage) = bulletRule->damage;
            if (!(bulletRule->damage > 0.0f)) {
                if (g::Damage_critChance.Resolved()) {
                    g::Damage_critChance(damage) = 0.0f;
                }
                if (g::Damage_flagCritHit.Resolved()) {
                    g::Damage_flagCritHit(damage) = 0;
                }
            }
        }
        if (bulletRule->hasCriticalChance && g::Damage_critChance.Resolved()) {
            g::Damage_critChance(damage) = bulletRule->criticalChance;
            if (bulletRule->criticalChance <= 0.0f && g::Damage_flagCritHit.Resolved()) {
                g::Damage_flagCritHit(damage) = 0;
            }
        }
        if (bulletRule->hasArmorPenetration && g::Damage_ap.Resolved()) {
            g::Damage_ap(damage) = static_cast<int32_t>(std::llround(bulletRule->armorPenetration));
        }
    }
    float rawDamage = g::Damage_damage(damage);
    Shot* shot = Current();
    if (!Enabled()) {
        RememberArmorContext(target, damage, shot, rawDamage, rawDamage);
        return DK2ML_CALL_ORIGINAL;
    }
    if (!shot || !shot->bullet) {
        RememberArmorContext(target, damage, shot, rawDamage, rawDamage);
        return DK2ML_CALL_ORIGINAL;
    }
    float retainedDamage = rawDamage;
    const g::Vec3& at = g::Damage_hitPos(damage);
    for (int i = 0; i < shot->behindCount; ++i) {
        const AttenEntry& entry = shot->behind[i];
        if (entry.entity != target) {
            continue;
        }
        const float dx = at.x - entry.x;
        const float dy = at.y - entry.y;
        const float dz = at.z - entry.z;
        if (dx * dx + dy * dy + dz * dz > 1.0f) {
            continue; // another hit on the same body
        }
        float& amount = g::Damage_damage(damage);
        const float before = rawDamage;
        amount *= entry.factor;
        retainedDamage = amount;
        if (g::Damage_critChance.Resolved()) {
            float& crit = g::Damage_critChance(damage);
            crit *= entry.critFactor;
            if (crit < 0.0f) {
                crit = 0.0f;
            }
        }
        if (g_seenDamage.fetch_add(1) == 0) {
            g_api->Log("first damage scaled behind a crossed surface: %.1f -> %.1f", before, amount);
        }
        Debug("damage behind a crossed surface: %.1f -> %.1f (kept %.0f%%)", before, amount, entry.factor * 100.0f);
        break;
    }
    if (g_config && g_config->armorEnabled && g::Damage_type.Resolved() &&
        g::Damage_type(damage) == static_cast<int32_t>(g::DamageBullet.Get())) {
        float armorDamageKept = 1.0f;
        float armorPenetrationKept = 1.0f;
        int armorLayers = 0;
        bool armorStopped = false;
        ApplyArmorCarry(shot, target, damage, &armorDamageKept, &armorPenetrationKept, &armorLayers,
                        &armorStopped);
        if (armorStopped) {
            g::Damage_damage(damage) = 0.0f;
            if (g::Damage_critChance.Resolved()) {
                g::Damage_critChance(damage) = 0.0f;
            }
            g_pendingArmor = PendingArmor{};
            RecordArmorClientResult(target, false, 0.0f);
            if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                const char* name = g::TemplateName(target);
                g_api->Log("armor carry: an earlier layer stopped the round; hit on %s ended before it",
                           name ? name : "?");
            }
            return DK2ML_SKIP_ORIGINAL;
        }
        if (armorLayers > 0) {
            float& amount = g::Damage_damage(damage);
            amount *= armorDamageKept;
            retainedDamage = amount;
            if ((g_config->debug || g_config->armorDebugLog) && g_api) {
                const char* name = g::TemplateName(target);
                g_api->Log("armor carry to %s: damage kept %.3f, AP kept %.3f from %d earlier layer(s)",
                           name ? name : "?", armorDamageKept, armorPenetrationKept, armorLayers);
            }
        }
        RememberArmorContext(target, damage, shot, rawDamage, retainedDamage);
        if (g_pendingArmor.active) {
            g_pendingArmor.penetrationAttenuation *= armorPenetrationKept;
        }
        WriteEffectiveAp(target, damage);
        return DK2ML_CALL_ORIGINAL;
    }
    RememberArmorContext(target, damage, shot, rawDamage, retainedDamage);
    WriteEffectiveAp(target, damage);
    return DK2ML_CALL_ORIGINAL;
}

// After the game restarts itself in place (the Mods menu's restart option), nothing of the previous run of that GUI is
// valid: a leaked shot depth would make every later ray look like a bullet query.
inline void ResetAllState()
{
    g_humanSurfacesIndexed = false;
    g_soundCamera = nullptr;
    g_soundIdCache.clear();
    g_soundWarningCount = 0;
    g_shotDepth = 0;
    g_traceDepth = 0;
    g_pendingBulletPhases.clear();
    g_pendingBulletSequence = 0;
    g_pendingBulletTimeline = 0;
    g_probing = 0;
    g_fxCount = 0;
    g_tracerCount = 0;
    g_delayedHitSoundCount = 0;
    g_delayedNearMissSoundCount = 0;
    g_damageCount = 0;
    g_wallBreachCount = 0;
    g_wallEdgeMirrorPairCount = 0;
    g_wallEdgeSourceCount = 0;
    g_openDoorSurfaceLogs = 0;
    g_deadBodyCount = 0;
    for (DeadBodyBlock& body : g_deadBodies) {
        body = DeadBodyBlock{};
    }
    g_deadBodySeenLogs = 0;
    g_deadBodyHitLogs = 0;
    g_deadBodyRollLogs = 0;
    g_deadBodyExpireLogs = 0;
    g_humanRollLogs = 0;
    g_humanStopLogs = 0;
    g_humanStopCount = 0;
    for (HumanStop& stop : g_humanStops) {
        stop = HumanStop{};
    }
    for (CoverReaction& reaction : g_coverReactions) {
        reaction = CoverReaction{};
    }
}

inline void ResetArmorTransientState()
{
    g_pendingArmor = PendingArmor{};
    g_armorHealthProbe = ArmorHealthProbe{};
    g_armorCall = ArmorCallCapture{};
    g_armorBluntClient = ArmorBluntClientSuppression{};
    for (ArmorClientResult& result : g_armorClientResults) {
        result = ArmorClientResult{};
    }
    g_armorClientNext = 0;
    for (EffectiveApRecord& record : g_effectiveApRecords) {
        record = EffectiveApRecord{};
    }
    g_effectiveApNext = 0;
    for (ShieldHit& hit : g_shieldHits) {
        hit = ShieldHit{};
    }
    g_shieldHitSeq = 0;
}

} // namespace pen

inline void SetPenSettings(cfg::Settings* settings)
{
    pen::g_config = settings;
}

inline void SetPenWallPenCompat(bool enabled)
{
    pen::g_compatWallPen = enabled;
    pen::g_wallPenOwnsAi = enabled && pen::WallPenLoaded();
}
