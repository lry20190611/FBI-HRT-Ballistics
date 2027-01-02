#pragma once

// XML reader for bullet-triggered F7-style effects and per-hit ammo stat overrides.
//
// The file name is deliberately not part of the format. Any *.xml under an equipment folder may carry a
// <BulletEffectRules> document; the game's ObjectLibrary ignores that root, so other mods can ship their own rules
// without editing an ammo template. FHB recognises only this root and leaves every other equipment XML alone.
//
// <BulletEffectRules>
//   <Ammo name="HRT_NeedlePrick_Taser" priority="-1" damage="0" criticalChance="0" armorPenetration="0">
//     <Effect type="ForceSurrender" time="0"/>
//     <Effect type="Stun" time="0" duration="15000"/>
//   </Ammo>
// </BulletEffectRules>
//
// Override attributes replace the ammo's base value for hits from this rule:
//   damage             0 = zero damage; 1 or omitted = keep the ammo template value; other values = absolute override
//   criticalChance     percent, same scale as CriticalChancePercent
//   armorPenetration   same scale as ArmorPenetration
//   range              positive maximum bullet travel distance in meters; omitted = keep the game's normal range
// For all three overrides: 0 zeroes the stat, 1 or omission keeps the ammo template value (including its distance
// curve and later FHB attenuation), and any other non-negative value is an absolute constant override.
//
// Effect time and duration are milliseconds. Effect time is measured from the previous effect phase:
//   first effect:  0/-1 = at the hit time (executes on the next game frame), positive = ms after the hit
//   later effects: -1 = same phase as the previous effect (simultaneous)
//                   0 = next phase, processed on the next game frame (immediately after)
//                   positive = that many milliseconds after the previous phase
// Stun/Burn take duration in milliseconds (defaults: 1000 and 3000, matching F7).
// A separate phase that follows ForceSurrender/ForceUnsurrender waits for that native command to finish changing
// m_isSurrendered and the commanded surrender sequence to drain before it runs. This reproduces the gap between two manual F7 clicks; putting the effects in the same
// phase with time="-1" explicitly requests simultaneous execution without that wait.
// If several files define the same ammo, the higher priority wins; at equal priority the later file wins. FHB's bundled
// example uses priority="-1" so another mod's normal priority 0 rule overrides it without touching FHB's file.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bulletfx {

inline constexpr const char* kDocumentElement = "BulletEffectRules";
inline constexpr double kMaxMilliseconds = 7.0 * 24.0 * 3600.0 * 1000.0; // one week

enum class EffectKind : uint8_t {
    Pin,
    Suppress,
    ClearSuppression,
    Stun,
    Burn,
    KnockbackRight,
    KnockbackDown,
    ForceSurrender,
    ForceUnsurrender,
    ForceVipReached,
    ForceArrest,
};

inline const char* EffectName(EffectKind kind)
{
    switch (kind) {
    case EffectKind::Pin: return "Pin";
    case EffectKind::Suppress: return "Suppress";
    case EffectKind::ClearSuppression: return "Clear Suppression";
    case EffectKind::Stun: return "Stun";
    case EffectKind::Burn: return "Burn";
    case EffectKind::KnockbackRight: return "Knockback Right";
    case EffectKind::KnockbackDown: return "Knockback Down";
    case EffectKind::ForceSurrender: return "Force Surrender";
    case EffectKind::ForceUnsurrender: return "Force Unsurrender";
    case EffectKind::ForceVipReached: return "Force VIP Reached";
    case EffectKind::ForceArrest: return "Force Arrest";
    }
    return "?";
}

struct EffectStep {
    EffectKind kind = EffectKind::Pin;
    int durationMs = 0;
};

struct EffectPhase {
    uint64_t delayMs = 0;
    std::vector<EffectStep> steps;
    // -1: no wait, 0: wait until the previous phase has made the target unsurrendered, 1: wait until surrendered.
    // A separate phase after ForceSurrender/ForceUnsurrender inherits this requirement. FHB also waits for the native
    // surrender command sequence to drain, not merely for the flag, so CmdStun cannot preempt the transition.
    int8_t requireSurrender = -1;
};

struct Rule {
    std::string ammo;
    std::string source;
    int priority = 0;
    bool hasDamage = false;
    float damage = 0.0f;
    bool hasCriticalChance = false;
    float criticalChance = 0.0f;
    bool hasArmorPenetration = false;
    float armorPenetration = 0.0f;
    bool hasRange = false;
    float range = 0.0f;
    std::vector<EffectPhase> phases;
};

struct LoadSummary {
    int filesScanned = 0;
    int documents = 0;
    int rules = 0;
    int phases = 0;
    int effects = 0;
    int duplicates = 0;
    int errors = 0;
    std::vector<std::string> messages;
};

inline std::unordered_map<std::string, Rule>& RuleTable()
{
    static std::unordered_map<std::string, Rule> table;
    return table;
}

inline const Rule* FindRule(const char* ammo)
{
    if (!ammo || !*ammo) {
        return nullptr;
    }
    const auto& table = RuleTable();
    auto it = table.find(ammo);
    return it == table.end() ? nullptr : &it->second;
}

namespace detail {

struct Attribute {
    std::string name;
    std::string value;
};

struct Node {
    std::string name;
    std::vector<Attribute> attributes;
    std::vector<Node> children;
    size_t position = 0;
};

struct Tag {
    std::string name;
    std::vector<Attribute> attributes;
    bool closing = false;
    bool selfClosing = false;
    size_t position = 0;
};

inline bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool IsNameStart(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':';
}

inline bool IsNameChar(char c)
{
    return IsNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

inline std::string Trim(const std::string& value)
{
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && IsSpace(value[begin])) {
        ++begin;
    }
    while (end > begin && IsSpace(value[end - 1])) {
        --end;
    }
    return value.substr(begin, end - begin);
}

inline std::string Lower(std::string value)
{
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return value;
}

inline std::string DecodeEntities(const std::string& value)
{
    if (value.find('&') == std::string::npos) {
        return value;
    }
    std::string out;
    out.reserve(value.size());
    for (size_t i = 0; i < value.size();) {
        if (value[i] != '&') {
            out.push_back(value[i++]);
            continue;
        }
        const size_t semi = value.find(';', i + 1);
        if (semi == std::string::npos) {
            out.push_back(value[i++]);
            continue;
        }
        const std::string entity = value.substr(i + 1, semi - i - 1);
        if (entity == "amp") {
            out.push_back('&');
        } else if (entity == "lt") {
            out.push_back('<');
        } else if (entity == "gt") {
            out.push_back('>');
        } else if (entity == "quot") {
            out.push_back('"');
        } else if (entity == "apos") {
            out.push_back('\'');
        } else {
            out.append(value, i, semi - i + 1);
        }
        i = semi + 1;
    }
    return out;
}

inline bool ParseAttributes(const std::string& text, size_t begin, size_t end, std::vector<Attribute>& out)
{
    size_t at = begin;
    while (at < end) {
        while (at < end && IsSpace(text[at])) {
            ++at;
        }
        if (at >= end) {
            break;
        }
        if (!IsNameStart(text[at])) {
            return false;
        }
        const size_t nameStart = at++;
        while (at < end && IsNameChar(text[at])) {
            ++at;
        }
        std::string name = text.substr(nameStart, at - nameStart);
        while (at < end && IsSpace(text[at])) {
            ++at;
        }
        if (at >= end || text[at] != '=') {
            return false;
        }
        ++at;
        while (at < end && IsSpace(text[at])) {
            ++at;
        }
        if (at >= end || (text[at] != '"' && text[at] != '\'')) {
            return false;
        }
        const char quote = text[at++];
        const size_t valueStart = at;
        while (at < end && text[at] != quote) {
            ++at;
        }
        if (at >= end) {
            return false;
        }
        out.push_back(Attribute{std::move(name), DecodeEntities(text.substr(valueStart, at - valueStart))});
        ++at;
    }
    return true;
}

inline bool NextTag(const std::string& text, size_t& at, Tag& tag)
{
    while (at < text.size()) {
        const size_t lt = text.find('<', at);
        if (lt == std::string::npos) {
            return false;
        }
        if (text.compare(lt, 4, "<!--") == 0) {
            const size_t end = text.find("-->", lt + 4);
            if (end == std::string::npos) {
                return false;
            }
            at = end + 3;
            continue;
        }
        if (text.compare(lt, 9, "<![CDATA[") == 0) {
            const size_t end = text.find("]]>", lt + 9);
            if (end == std::string::npos) {
                return false;
            }
            at = end + 3;
            continue;
        }
        if (lt + 1 < text.size() && text[lt + 1] == '?') {
            const size_t end = text.find("?>", lt + 2);
            if (end == std::string::npos) {
                return false;
            }
            at = end + 2;
            continue;
        }
        if (lt + 1 < text.size() && text[lt + 1] == '!') {
            // A DOCTYPE internal subset may contain '>' inside [...]. Rule files normally have no DOCTYPE, but skip
            // one correctly rather than accidentally treating its contents as a tag.
            const size_t bracket = text.find('[', lt + 2);
            size_t end = text.find('>', lt + 2);
            if (bracket != std::string::npos && (end == std::string::npos || bracket < end)) {
                end = text.find("]>", bracket + 1);
                if (end != std::string::npos) {
                    end += 1;
                }
            }
            if (end == std::string::npos) {
                return false;
            }
            at = end + 1;
            continue;
        }
        size_t cursor = lt + 1;
        bool closing = false;
        if (cursor < text.size() && text[cursor] == '/') {
            closing = true;
            ++cursor;
        }
        if (cursor >= text.size() || !IsNameStart(text[cursor])) {
            at = lt + 1;
            continue;
        }
        const size_t nameStart = cursor++;
        while (cursor < text.size() && IsNameChar(text[cursor])) {
            ++cursor;
        }
        const std::string name = text.substr(nameStart, cursor - nameStart);
        size_t end = cursor;
        char quote = 0;
        while (end < text.size()) {
            const char c = text[end];
            if (quote) {
                if (c == quote) {
                    quote = 0;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                break;
            }
            ++end;
        }
        if (end >= text.size()) {
            return false;
        }
        size_t attrEnd = end;
        while (attrEnd > cursor && IsSpace(text[attrEnd - 1])) {
            --attrEnd;
        }
        bool selfClosing = false;
        if (!closing && attrEnd > cursor && text[attrEnd - 1] == '/') {
            selfClosing = true;
            --attrEnd;
        }
        Tag parsed;
        parsed.name = name;
        parsed.closing = closing;
        parsed.selfClosing = selfClosing;
        parsed.position = lt;
        if (!closing && !ParseAttributes(text, cursor, attrEnd, parsed.attributes)) {
            return false;
        }
        tag = std::move(parsed);
        at = end + 1;
        return true;
    }
    return false;
}

inline bool BuildTree(const std::string& text, Node& root)
{
    std::vector<Node> stack;
    bool haveRoot = false;
    size_t at = 0;
    Tag tag;
    while (NextTag(text, at, tag)) {
        if (tag.closing) {
            if (stack.empty() || stack.back().name != tag.name) {
                return false;
            }
            Node finished = std::move(stack.back());
            stack.pop_back();
            if (stack.empty()) {
                root = std::move(finished);
                haveRoot = true;
            } else {
                stack.back().children.push_back(std::move(finished));
            }
            continue;
        }
        if (haveRoot) {
            continue;
        }
        Node node;
        node.name = tag.name;
        node.attributes = std::move(tag.attributes);
        node.position = tag.position;
        if (tag.selfClosing) {
            if (stack.empty()) {
                root = std::move(node);
                haveRoot = true;
            } else {
                stack.back().children.push_back(std::move(node));
            }
        } else {
            stack.push_back(std::move(node));
        }
    }
    return haveRoot && stack.empty();
}

inline const Attribute* FindAttribute(const Node& node, const char* name)
{
    for (const Attribute& attribute : node.attributes) {
        if (attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

inline const Attribute* FindAnyAttribute(const Node& node, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (const Attribute* attribute = FindAttribute(node, name)) {
            return attribute;
        }
    }
    return nullptr;
}

inline bool ParseDouble(const std::string& value, double& out)
{
    const std::string text = Trim(value);
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (!end || end == text.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

inline bool ParseInt(const std::string& value, int& out)
{
    const std::string text = Trim(value);
    if (text.empty()) {
        return false;
    }
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (!end || end == text.c_str() || *end != '\0' || parsed < -1000000L || parsed > 1000000L) {
        return false;
    }
    out = static_cast<int>(parsed);
    return true;
}

inline bool ParseBool(const std::string& value, bool& out)
{
    const std::string text = Lower(Trim(value));
    if (text == "1" || text == "true" || text == "yes" || text == "on") {
        out = true;
        return true;
    }
    if (text == "0" || text == "false" || text == "no" || text == "off") {
        out = false;
        return true;
    }
    return false;
}

inline bool ToMilliseconds(double value, uint64_t& out)
{
    if (!std::isfinite(value) || value < 0.0 || value > kMaxMilliseconds) {
        return false;
    }
    out = static_cast<uint64_t>(std::llround(value));
    return true;
}

inline bool ParseEffectKind(const std::string& value, EffectKind& out)
{
    std::string key;
    for (char c : value) {
        if (IsSpace(c) || c == '_' || c == '-') {
            continue;
        }
        key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (key == "pin") {
        out = EffectKind::Pin;
    } else if (key == "suppress") {
        out = EffectKind::Suppress;
    } else if (key == "clearsuppression") {
        out = EffectKind::ClearSuppression;
    } else if (key == "stun") {
        out = EffectKind::Stun;
    } else if (key == "burn") {
        out = EffectKind::Burn;
    } else if (key == "knockbackright") {
        out = EffectKind::KnockbackRight;
    } else if (key == "knockbackdown") {
        out = EffectKind::KnockbackDown;
    } else if (key == "forcesurrender") {
        out = EffectKind::ForceSurrender;
    } else if (key == "forceunsurrender" || key == "forceunsurrendered") {
        out = EffectKind::ForceUnsurrender;
    } else if (key == "forcevipreached" || key == "vipreached") {
        out = EffectKind::ForceVipReached;
    } else if (key == "forcearrest") {
        out = EffectKind::ForceArrest;
    } else {
        return false;
    }
    return true;
}

inline size_t LineNumber(const std::string& text, size_t position)
{
    return 1 + static_cast<size_t>(std::count(text.begin(), text.begin() + static_cast<ptrdiff_t>(position), '\n'));
}

inline std::string Where(const std::string& source, const std::string& text, size_t position)
{
    return source + ":" + std::to_string(LineNumber(text, position)) + ": ";
}

} // namespace detail

struct ParsedDocument {
    bool document = false;
    int errors = 0;
    std::vector<Rule> rules;
    std::vector<std::string> messages;
};

inline int8_t SurrenderRequirementAfter(const EffectPhase& phase)
{
    int8_t want = -1;
    for (const EffectStep& step : phase.steps) {
        if (step.kind == EffectKind::ForceSurrender) {
            want = 1;
        } else if (step.kind == EffectKind::ForceUnsurrender) {
            want = 0;
        }
    }
    return want;
}

inline ParsedDocument ParseDocument(const std::string& text, const std::string& source)
{
    ParsedDocument result;
    detail::Node root;
    if (!detail::BuildTree(text, root)) {
        ++result.errors;
        result.messages.push_back(source + ": could not parse the XML element tree");
        return result;
    }
    if (root.name != kDocumentElement) {
        return result;
    }
    result.document = true;

    auto error = [&](size_t position, const std::string& message) {
        ++result.errors;
        if (result.messages.size() < 64) {
            result.messages.push_back(detail::Where(source, text, position) + message);
        }
    };

    for (const detail::Node& node : root.children) {
        if (node.name != "Ammo") {
            continue;
        }
        Rule rule;
        rule.source = source;
        const detail::Attribute* nameAttr = detail::FindAttribute(node, "name");
        if (!nameAttr || detail::Trim(nameAttr->value).empty()) {
            error(node.position, "Ammo is missing a non-empty name attribute");
            continue;
        }
        rule.ammo = detail::Trim(nameAttr->value);

        bool enabled = true;
        if (const detail::Attribute* enabledAttr = detail::FindAttribute(node, "enabled")) {
            if (!detail::ParseBool(enabledAttr->value, enabled)) {
                error(node.position, "Ammo " + rule.ammo + " has an invalid enabled value");
            }
        }
        if (!enabled) {
            continue;
        }
        if (const detail::Attribute* priorityAttr = detail::FindAttribute(node, "priority")) {
            if (!detail::ParseInt(priorityAttr->value, rule.priority)) {
                error(node.position, "Ammo " + rule.ammo + " has an invalid priority");
            }
        }

        auto parseFloat = [&](std::initializer_list<const char*> names, const char* label, double minimum,
                              double maximum, float& value, bool& present) {
            const detail::Attribute* attr = detail::FindAnyAttribute(node, names);
            if (!attr) {
                return;
            }
            double parsed = 0.0;
            if (!detail::ParseDouble(attr->value, parsed) || parsed < minimum || parsed > maximum) {
                error(node.position, "Ammo " + rule.ammo + " has an invalid " + label + " override");
                return;
            }
            value = static_cast<float>(parsed);
            present = true;
        };
        parseFloat({"damage"}, "damage", 0.0, 1.0e9, rule.damage, rule.hasDamage);
        // For all three stat overrides, 1 is an explicit "keep the template value" sentinel so a rule can zero a stat
        // with 0 and later restore the ammo's original curve without deleting the attribute. Other non-negative values
        // remain absolute overrides.
        if (rule.hasDamage && rule.damage == 1.0f) {
            rule.hasDamage = false;
            rule.damage = 0.0f;
        }
        parseFloat({"criticalChance", "criticalChancePercent", "critical", "crit", "critChance"}, "criticalChance", 0.0,
                   100.0, rule.criticalChance, rule.hasCriticalChance);
        parseFloat({"armorPenetration", "ap"}, "armorPenetration", 0.0, 1.0e9, rule.armorPenetration,
                   rule.hasArmorPenetration);
        if (rule.hasCriticalChance && rule.criticalChance == 1.0f) {
            rule.hasCriticalChance = false;
            rule.criticalChance = 0.0f;
        }
        if (rule.hasArmorPenetration && rule.armorPenetration == 1.0f) {
            rule.hasArmorPenetration = false;
            rule.armorPenetration = 0.0f;
        }
        if (const detail::Attribute* rangeAttr = detail::FindAttribute(node, "range")) {
            double parsed = 0.0;
            if (!detail::ParseDouble(rangeAttr->value, parsed) || parsed <= 0.0 || parsed > 1.0e6) {
                error(node.position, "Ammo " + rule.ammo + " has an invalid range (expected a positive number of meters)");
            } else {
                rule.range = static_cast<float>(parsed);
                rule.hasRange = true;
            }
        }

        bool havePhase = false;
        uint64_t previousDelay = 0;
        int validEffects = 0;
        for (const detail::Node& effect : node.children) {
            if (effect.name != "Effect") {
                continue;
            }
            bool effectEnabled = true;
            if (const detail::Attribute* attr = detail::FindAttribute(effect, "enabled")) {
                if (!detail::ParseBool(attr->value, effectEnabled)) {
                    error(effect.position, "Effect has an invalid enabled value");
                }
            }
            if (!effectEnabled) {
                continue;
            }
            const detail::Attribute* typeAttr = detail::FindAnyAttribute(effect, {"type", "effect"});
            if (!typeAttr) {
                error(effect.position, "Effect is missing its type attribute");
                continue;
            }
            EffectKind kind {};
            if (!detail::ParseEffectKind(typeAttr->value, kind)) {
                error(effect.position, "unknown Effect type '" + typeAttr->value + "'");
                continue;
            }

            double timeMs = 0.0;
            if (const detail::Attribute* attr = detail::FindAttribute(effect, "time")) {
                if (!detail::ParseDouble(attr->value, timeMs) || timeMs > kMaxMilliseconds) {
                    error(effect.position, "Effect has an invalid time value");
                    continue;
                }
            }
            if (timeMs < -1.0) {
                error(effect.position, "Effect time must be -1, 0, or a positive number of milliseconds");
                continue;
            }

            EffectStep step;
            step.kind = kind;
            if (kind == EffectKind::Stun || kind == EffectKind::Burn) {
                double durationValueMs = kind == EffectKind::Stun ? 1000.0 : 3000.0;
                if (const detail::Attribute* attr = detail::FindAttribute(effect, "duration")) {
                    if (!detail::ParseDouble(attr->value, durationValueMs) || durationValueMs <= 0.0 ||
                        durationValueMs > kMaxMilliseconds) {
                        error(effect.position, "Effect has an invalid duration value");
                        continue;
                    }
                }
                uint64_t durationMs = 0;
                if (!detail::ToMilliseconds(durationValueMs, durationMs) || durationMs > 2147483647ull) {
                    error(effect.position, "Effect duration is out of range");
                    continue;
                }
                step.durationMs = static_cast<int>(durationMs);
            }

            if (!havePhase) {
                uint64_t delay = 0;
                if (timeMs > 0.0 && !detail::ToMilliseconds(timeMs, delay)) {
                    error(effect.position, "Effect time is out of range");
                    continue;
                }
                EffectPhase phase;
                phase.delayMs = delay;
                phase.steps.push_back(step);
                rule.phases.push_back(std::move(phase));
                previousDelay = delay;
                havePhase = true;
            } else if (timeMs < 0.0) {
                rule.phases.back().steps.push_back(step);
            } else {
                uint64_t phaseDelay = previousDelay;
                if (timeMs > 0.0) {
                    uint64_t add = 0;
                    if (!detail::ToMilliseconds(timeMs, add)) {
                        error(effect.position, "Effect time is out of range");
                        continue;
                    }
                    phaseDelay += add;
                }
                EffectPhase phase;
                phase.delayMs = phaseDelay;
                phase.requireSurrender = SurrenderRequirementAfter(rule.phases.back());
                phase.steps.push_back(step);
                rule.phases.push_back(std::move(phase));
                previousDelay = phaseDelay;
            }
            ++validEffects;
        }

        if (validEffects == 0 && !rule.hasDamage && !rule.hasCriticalChance && !rule.hasArmorPenetration &&
            !rule.hasRange) {
            error(node.position, "Ammo " + rule.ammo + " has no valid effects and no stat overrides");
            continue;
        }
        result.rules.push_back(std::move(rule));
    }
    return result;
}

inline bool SameDefinition(const Rule& a, const Rule& b)
{
    if (a.hasDamage != b.hasDamage || a.damage != b.damage || a.hasCriticalChance != b.hasCriticalChance ||
        a.criticalChance != b.criticalChance || a.hasArmorPenetration != b.hasArmorPenetration ||
        a.armorPenetration != b.armorPenetration || a.hasRange != b.hasRange || a.range != b.range ||
        a.phases.size() != b.phases.size()) {
        return false;
    }
    for (size_t i = 0; i < a.phases.size(); ++i) {
        const EffectPhase& pa = a.phases[i];
        const EffectPhase& pb = b.phases[i];
        if (pa.delayMs != pb.delayMs || pa.steps.size() != pb.steps.size()) {
            return false;
        }
        for (size_t j = 0; j < pa.steps.size(); ++j) {
            if (pa.steps[j].kind != pb.steps[j].kind || pa.steps[j].durationMs != pb.steps[j].durationMs) {
                return false;
            }
        }
    }
    return true;
}

namespace detail {

inline std::string ReadFile(const std::filesystem::path& path)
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

inline void CollectEquipmentFiles(const std::filesystem::path& dir, std::vector<std::filesystem::path>& files)
{
    std::error_code ec;
    std::filesystem::directory_iterator it(dir, ec);
    const std::filesystem::directory_iterator end;
    if (ec) {
        return;
    }
    while (it != end) {
        const std::filesystem::directory_entry entry = *it;
        it.increment(ec);
        if (ec) {
            break;
        }
        std::error_code entryError;
        if (!entry.is_regular_file(entryError) || entryError) {
            continue;
        }
        std::string extension = Lower(entry.path().extension().string());
        if (extension == ".xml") {
            files.push_back(entry.path());
        }
    }
}

inline void CollectModEquipment(const std::filesystem::path& root, std::vector<std::filesystem::path>& files)
{
    std::error_code ec;
    std::filesystem::directory_iterator it(root, ec);
    const std::filesystem::directory_iterator end;
    if (ec) {
        return;
    }
    while (it != end) {
        const std::filesystem::directory_entry mod = *it;
        it.increment(ec);
        if (ec) {
            break;
        }
        std::error_code entryError;
        if (mod.is_directory(entryError) && !entryError) {
            CollectEquipmentFiles(mod.path() / L"equipment", files);
        }
    }
}

inline void AddMessage(LoadSummary& summary, const std::string& message)
{
    if (summary.messages.size() < 64) {
        summary.messages.push_back(message);
    }
}

} // namespace detail

inline LoadSummary LoadRules(const wchar_t* gameDir)
{
    LoadSummary summary;
    RuleTable().clear();
    if (!gameDir || !*gameDir) {
        return summary;
    }
    const std::filesystem::path game(gameDir);
    std::vector<std::filesystem::path> files;
    detail::CollectEquipmentFiles(game / L"data/equipment", files);
    detail::CollectModEquipment(game / L"mods", files);
    detail::CollectModEquipment(game / L"mods_upload", files);
    detail::CollectModEquipment(game.parent_path().parent_path() / L"workshop/content/1239080", files);
    std::sort(files.begin(), files.end());
    summary.filesScanned = static_cast<int>(files.size());

    for (const std::filesystem::path& file : files) {
        const std::string text = detail::ReadFile(file);
        if (text.empty() || text.find(kDocumentElement) == std::string::npos) {
            continue;
        }
        const std::string source = file.u8string();
        ParsedDocument parsed = ParseDocument(text, source);
        if (!parsed.document) {
            summary.errors += parsed.errors;
            for (const std::string& message : parsed.messages) {
                detail::AddMessage(summary, message);
            }
            continue;
        }
        ++summary.documents;
        summary.errors += parsed.errors;
        for (const std::string& message : parsed.messages) {
            detail::AddMessage(summary, message);
        }
        for (Rule& rule : parsed.rules) {
            auto& table = RuleTable();
            auto existing = table.find(rule.ammo);
            if (existing != table.end()) {
                ++summary.duplicates;
                const bool lowerPriority = rule.priority < existing->second.priority;
                const bool sameDefinition = SameDefinition(rule, existing->second);
                if (lowerPriority) {
                    if (!sameDefinition) {
                        detail::AddMessage(summary, source + ": ignored lower-priority rule for " + rule.ammo +
                                                        " (kept " + existing->second.source + ")");
                    }
                    continue;
                }
                if (!sameDefinition) {
                    detail::AddMessage(summary, source + ": replaces rule for " + rule.ammo + " from " +
                                                    existing->second.source);
                }
                existing->second = std::move(rule);
            } else {
                table.emplace(rule.ammo, std::move(rule));
            }
        }
    }

    const auto& table = RuleTable();
    summary.rules = static_cast<int>(table.size());
    for (const auto& entry : table) {
        summary.phases += static_cast<int>(entry.second.phases.size());
        for (const EffectPhase& phase : entry.second.phases) {
            summary.effects += static_cast<int>(phase.steps.size());
        }
    }
    return summary;
}

} // namespace bulletfx
