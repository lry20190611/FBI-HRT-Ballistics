// WallPen_Editor.exe - edits penetration.ini for the FBI HRT WP plugin.
//
// Built with the .NET Framework compiler that ships with Windows (C# 5 syntax on purpose):
//   csc /target:winexe /platform:x64 /codepage:65001 /out:WallPen_Editor.exe
//       /r:System.Windows.Forms.dll /r:System.Drawing.dll Program.cs
//
// The file it writes is the one the plugin reads at start (the loader's settings folder), so a change applies after a
// full restart of the game.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace WallPenEditor
{
    internal sealed class CaliberRow
    {
        public string Name = "default";
        public string Wall = "0";
        public string Wood = "0";
        public string Metal = "0";
        public string Fence = "0";
        public string ThickMetal = "0,0,0,0";
        public string ArmorSteel = "0,0,0,0";
        public string Plastic = "0,0,0,0";
        public string Soil = "0,0,0,0";
        public string Glass = "100";
        public bool HasPlastic = false;
        public bool HasSoil = false;
        public bool HasGlass = false;
        public string WallBreak = "0";
        public string BreakShots = "0";
        public string Human = "vanilla";
        public string ArmorAp = "0";
        public int Limit = 2;
        public bool Enabled = true;
        public string RicochetScale = "100";
        // Keys this editor does not know yet: kept verbatim so a save never throws away a newer setting.
        public List<string> ExtraLines = new List<string>();

        public override string ToString()
        {
            return Name;
        }
    }

    internal sealed class SurfaceRow
    {
        public const string UnboundMaterial = "(unbound)";
        public string Name { get; set; }
        public string Material { get; set; }
    }

    internal sealed class AmmoRow
    {
        public string Match { get; set; }
        public string Caliber { get; set; }
    }

    internal sealed class Model
    {
        public bool Enabled = true;
        public bool Debug = false;
        public int HumanMode = 2;
        public bool FriendlyFire = true;
        public bool Effects = true;
        public bool NameFallback = true;
        public bool Options = true;
        public bool HookBullet = true;
        public bool HookDamage = true;
        public bool BreakWalls = false;
        public bool WallBreachArea = true;
        public int WallBreachRegionCm = 40;
        public int WallBreachRadiusCm = 80;
        public int WallBreakRadiusCm = 25;
        public int MaxObstacles = 2;
        public int AttenWall = 75;
        public int AttenWood = 85;
        public int AttenMetal = 60;
        public int AttenFence = 70;
        public int AttenThickMetal = 45;
        public int AttenArmorSteel = 20;
        public int AttenHuman = 50;
        public int AttenPlastic = 45;
        public int AttenSoil = 70;
        public int AttenGlass = 100;
        // The full per-layer lists as read from the file; the fields above only show the first value.
        public string AttenWallRaw = "";
        public string AttenWoodRaw = "";
        public string AttenMetalRaw = "";
        public string AttenFenceRaw = "";
        public string AttenThickMetalRaw = "";
        public string AttenArmorSteelRaw = "";
        public string AttenHumanRaw = "";
        public string AttenPlasticRaw = "";
        public string AttenSoilRaw = "";
        public string AttenGlassRaw = "";
        // Armor penetration kept after crossing a surface. Same shape as the damage attenuation above.
        public int PenAttenWall = 93;
        public int PenAttenWood = 100;
        public int PenAttenMetal = 93;
        public int PenAttenFence = 80;
        public int PenAttenThickMetal = 55;
        public int PenAttenArmorSteel = 0;
        public int PenAttenHuman = 95;
        public int PenAttenPlastic = 55;
        public int PenAttenSoil = 80;
        public int PenAttenGlass = 100;
        public string PenAttenWallRaw = "";
        public string PenAttenWoodRaw = "";
        public string PenAttenMetalRaw = "";
        public string PenAttenFenceRaw = "";
        public string PenAttenThickMetalRaw = "";
        public string PenAttenArmorSteelRaw = "";
        public string PenAttenHumanRaw = "";
        public string PenAttenPlasticRaw = "";
        public string PenAttenSoilRaw = "";
        public string PenAttenGlassRaw = "";
        public List<CaliberRow> Calibers = new List<CaliberRow>();
        public List<SurfaceRow> Surfaces = new List<SurfaceRow>();
        public List<AmmoRow> Ammo = new List<AmmoRow>();
        // Settings this editor has no widget for (ricochet, shield, breach, ...): written back unchanged.
        public List<string> GeneralExtras = new List<string>();
        public List<string> LimitExtras = new List<string>();
        public List<string> AttenuationExtras = new List<string>();
        public List<string> PenAttenuationExtras = new List<string>();
        // [armor] AP retention percentages; the other keys in that section are kept verbatim on save.
        public string ArmorApRetention = "95";
        public string ShieldApRetention = "90";
        public List<string> ArmorExtras = new List<string>();
        // Whole sections this editor has no widgets for (penetration_source, ui, sounds, ...); appended verbatim on save.
        public List<string> OtherSections = new List<string>();

        private static bool Eq(string a, string b)
        {
            return string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
        }

        private static int ToInt(string text, int fallback)
        {
            int value;
            if (int.TryParse(text.Trim(), out value))
            {
                return value;
            }
            return fallback;
        }

        // A per-layer list such as "40,20,10" is shown by its first value only.
        private static int FirstInt(string text, int fallback)
        {
            if (!string.IsNullOrEmpty(text))
            {
                string first = text.Split(',')[0].Trim();
                int value;
                if (int.TryParse(first, out value))
                {
                    return value;
                }
            }
            return fallback;
        }

        public CaliberRow FindCaliber(string name)
        {
            foreach (CaliberRow row in Calibers)
            {
                if (Eq(row.Name, name))
                {
                    return row;
                }
            }
            return null;
        }

        public static Model Load(string path)
        {
            Model model = new Model();
            if (!File.Exists(path))
            {
                CaliberRow first = new CaliberRow();
                first.Name = "default";
                model.Calibers.Add(first);
                return model;
            }

            string section = "";
            CaliberRow current = null;
            bool inOtherSection = false;
            foreach (string raw in File.ReadAllLines(path))
            {
                string line = raw.Trim();
                if (line.Length >= 2 && line[0] == '[' && line[line.Length - 1] == ']')
                {
                    string name = line.Substring(1, line.Length - 2).Trim();
                    current = null;
                    inOtherSection = false;
                    if (Eq(name, "general"))
                    {
                        section = "general";
                    }
                    else if (Eq(name, "limits"))
                    {
                        section = "limits";
                    }
                    else if (Eq(name, "attenuation"))
                    {
                        section = "attenuation";
                    }
                    else if (Eq(name, "penetration_attenuation"))
                    {
                        section = "penetration_attenuation";
                    }
                    else if (Eq(name, "armor"))
                    {
                        section = "armor";
                    }
                    else if (Eq(name, "surfaces"))
                    {
                        section = "surfaces";
                    }
                    else if (Eq(name, "ammo"))
                    {
                        section = "ammo";
                    }
                    else if (name.StartsWith("caliber.", StringComparison.OrdinalIgnoreCase))
                    {
                        section = "caliber";
                        current = new CaliberRow();
                        current.Name = name.Substring(8).Trim();
                        model.Calibers.Add(current);
                    }
                    else
                    {
                        section = "other";
                        inOtherSection = true;
                        model.OtherSections.Add(raw);
                    }
                    continue;
                }
                if (inOtherSection)
                {
                    model.OtherSections.Add(raw);
                    continue;
                }
                if (line.Length == 0 || line[0] == ';' || line[0] == '#')
                {
                    continue;
                }

                int equals = line.IndexOf('=');
                if (equals < 0)
                {
                    continue;
                }
                string key = line.Substring(0, equals).Trim();
                string value = line.Substring(equals + 1).Trim();
                switch (section)
                {
                    case "general":
                        if (Eq(key, "enabled")) { model.Enabled = value != "0"; }
                        else if (Eq(key, "debug")) { model.Debug = value != "0"; }
                        else if (Eq(key, "human_mode")) { model.HumanMode = ToInt(value, model.HumanMode); }
                        else if (Eq(key, "friendly_fire")) { model.FriendlyFire = value != "0"; }
                        else if (Eq(key, "effects")) { model.Effects = value != "0"; }
                        else if (Eq(key, "name_fallback")) { model.NameFallback = value != "0"; }
                        else if (Eq(key, "options")) { model.Options = value != "0"; }
                        else if (Eq(key, "hook_bullet")) { model.HookBullet = value != "0"; }
                        else if (Eq(key, "hook_damage")) { model.HookDamage = value != "0"; }
                        else if (Eq(key, "break_walls")) { model.BreakWalls = value != "0"; }
                        else if (Eq(key, "wall_breach_area")) { model.WallBreachArea = value != "0"; }
                        else if (Eq(key, "wall_breach_region_cm")) { model.WallBreachRegionCm = ToInt(value, model.WallBreachRegionCm); }
                        else if (Eq(key, "wall_breach_radius_cm")) { model.WallBreachRadiusCm = ToInt(value, model.WallBreachRadiusCm); }
                        else if (Eq(key, "wall_break_radius_cm")) { model.WallBreakRadiusCm = ToInt(value, model.WallBreakRadiusCm); }
                        else { model.GeneralExtras.Add(key + "=" + value); }
                        break;
                    case "limits":
                        if (Eq(key, "max_obstacles")) { model.MaxObstacles = ToInt(value, model.MaxObstacles); }
                        else { model.LimitExtras.Add(key + "=" + value); }
                        break;
                    case "attenuation":
                        if (Eq(key, "wall")) { model.AttenWall = FirstInt(value, model.AttenWall); model.AttenWallRaw = value; }
                        else if (Eq(key, "wood")) { model.AttenWood = FirstInt(value, model.AttenWood); model.AttenWoodRaw = value; }
                        else if (Eq(key, "metal")) { model.AttenMetal = FirstInt(value, model.AttenMetal); model.AttenMetalRaw = value; }
                        else if (Eq(key, "fence")) { model.AttenFence = FirstInt(value, model.AttenFence); model.AttenFenceRaw = value; }
                        else if (Eq(key, "thickmetal") || Eq(key, "thick_metal")) { model.AttenThickMetal = FirstInt(value, model.AttenThickMetal); model.AttenThickMetalRaw = value; }
                        else if (Eq(key, "armorsteel") || Eq(key, "armoursteel") || Eq(key, "armor_steel") || Eq(key, "armour_steel")) { model.AttenArmorSteel = FirstInt(value, model.AttenArmorSteel); model.AttenArmorSteelRaw = value; }
                        else if (Eq(key, "human")) { model.AttenHuman = FirstInt(value, model.AttenHuman); model.AttenHumanRaw = value; }
                        else if (Eq(key, "plastic")) { model.AttenPlastic = FirstInt(value, model.AttenPlastic); model.AttenPlasticRaw = value; }
                        else if (Eq(key, "soil")) { model.AttenSoil = FirstInt(value, model.AttenSoil); model.AttenSoilRaw = value; }
                        else if (Eq(key, "glass")) { model.AttenGlass = FirstInt(value, model.AttenGlass); model.AttenGlassRaw = value; }
                        else { model.AttenuationExtras.Add(key + "=" + value); }
                        break;
                    case "penetration_attenuation":
                        if (Eq(key, "wall")) { model.PenAttenWall = FirstInt(value, model.PenAttenWall); model.PenAttenWallRaw = value; }
                        else if (Eq(key, "wood")) { model.PenAttenWood = FirstInt(value, model.PenAttenWood); model.PenAttenWoodRaw = value; }
                        else if (Eq(key, "metal")) { model.PenAttenMetal = FirstInt(value, model.PenAttenMetal); model.PenAttenMetalRaw = value; }
                        else if (Eq(key, "fence")) { model.PenAttenFence = FirstInt(value, model.PenAttenFence); model.PenAttenFenceRaw = value; }
                        else if (Eq(key, "thickmetal") || Eq(key, "thick_metal")) { model.PenAttenThickMetal = FirstInt(value, model.PenAttenThickMetal); model.PenAttenThickMetalRaw = value; }
                        else if (Eq(key, "armorsteel") || Eq(key, "armoursteel") || Eq(key, "armor_steel") || Eq(key, "armour_steel")) { model.PenAttenArmorSteel = FirstInt(value, model.PenAttenArmorSteel); model.PenAttenArmorSteelRaw = value; }
                        else if (Eq(key, "human")) { model.PenAttenHuman = FirstInt(value, model.PenAttenHuman); model.PenAttenHumanRaw = value; }
                        else if (Eq(key, "plastic")) { model.PenAttenPlastic = FirstInt(value, model.PenAttenPlastic); model.PenAttenPlasticRaw = value; }
                        else if (Eq(key, "soil")) { model.PenAttenSoil = FirstInt(value, model.PenAttenSoil); model.PenAttenSoilRaw = value; }
                        else if (Eq(key, "glass")) { model.PenAttenGlass = FirstInt(value, model.PenAttenGlass); model.PenAttenGlassRaw = value; }
                        else { model.PenAttenuationExtras.Add(key + "=" + value); }
                        break;
                    case "armor":
                        if (Eq(key, "armor_ap_retention_percent"))
                        {
                            model.ArmorApRetention = value.Length == 0 ? "95" : value;
                        }
                        else if (Eq(key, "shield_ap_retention_percent"))
                        {
                            model.ShieldApRetention = value.Length == 0 ? "90" : value;
                        }
                        else
                        {
                            model.ArmorExtras.Add(key + "=" + value);
                        }
                        break;
                    case "surfaces":
                        SurfaceRow surface = new SurfaceRow();
                        surface.Name = key;
                        surface.Material = value;
                        model.Surfaces.Add(surface);
                        break;
                    case "ammo":
                        AmmoRow rule = new AmmoRow();
                        rule.Match = key;
                        rule.Caliber = value;
                        model.Ammo.Add(rule);
                        break;
                    case "caliber":
                        if (current != null)
                        {
                            if (Eq(key, "wall")) { current.Wall = value; }
                            else if (Eq(key, "wood")) { current.Wood = value; }
                            else if (Eq(key, "metal")) { current.Metal = value; }
                            else if (Eq(key, "fence")) { current.Fence = value; }
                            else if (Eq(key, "thickmetal")) { current.ThickMetal = value; }
                            else if (Eq(key, "armorsteel")) { current.ArmorSteel = value; }
                            else if (Eq(key, "plastic")) { current.Plastic = value; current.HasPlastic = true; }
                            else if (Eq(key, "soil")) { current.Soil = value; current.HasSoil = true; }
                            else if (Eq(key, "glass")) { current.Glass = value; current.HasGlass = true; }
                            else if (Eq(key, "wall_break")) { current.WallBreak = value; }
                            else if (Eq(key, "break_shots")) { current.BreakShots = value; }
                            else if (Eq(key, "human")) { current.Human = value; }
                            else if (Eq(key, "limit")) { current.Limit = ToInt(value, current.Limit); }
                            else if (Eq(key, "armor_ap")) { current.ArmorAp = value; }
                            else if (Eq(key, "ricochet_scale")) { current.RicochetScale = value; }
                            else if (Eq(key, "enabled")) { current.Enabled = value != "0"; }
                            else { current.ExtraLines.Add(key + "=" + value); }
                        }
                        break;
                }
            }

            if (model.FindCaliber("default") == null)
            {
                CaliberRow fallback = new CaliberRow();
                fallback.Name = "default";
                model.Calibers.Insert(0, fallback);
            }
            // Older files predate [penetration_attenuation]: use the loaded damage retention as the reference.
            if (string.IsNullOrEmpty(model.PenAttenWallRaw)) { model.PenAttenWall = model.AttenWall; model.PenAttenWallRaw = model.AttenWallRaw; }
            if (string.IsNullOrEmpty(model.PenAttenWoodRaw)) { model.PenAttenWood = model.AttenWood; model.PenAttenWoodRaw = model.AttenWoodRaw; }
            if (string.IsNullOrEmpty(model.PenAttenMetalRaw)) { model.PenAttenMetal = model.AttenMetal; model.PenAttenMetalRaw = model.AttenMetalRaw; }
            if (string.IsNullOrEmpty(model.PenAttenFenceRaw)) { model.PenAttenFence = model.AttenFence; model.PenAttenFenceRaw = model.AttenFenceRaw; }
            if (string.IsNullOrEmpty(model.PenAttenThickMetalRaw)) { model.PenAttenThickMetal = model.AttenThickMetal; model.PenAttenThickMetalRaw = model.AttenThickMetalRaw; }
            if (string.IsNullOrEmpty(model.PenAttenArmorSteelRaw)) { model.PenAttenArmorSteel = model.AttenArmorSteel; model.PenAttenArmorSteelRaw = model.AttenArmorSteelRaw; }
            if (string.IsNullOrEmpty(model.PenAttenHumanRaw)) { model.PenAttenHuman = model.AttenHuman; model.PenAttenHumanRaw = model.AttenHumanRaw; }
            // Older configs predate the new material columns: use the same reference profiles as the plugin.
            if (string.IsNullOrEmpty(model.AttenPlasticRaw)) { model.AttenPlastic = model.AttenThickMetal; model.AttenPlasticRaw = model.AttenThickMetalRaw; }
            if (string.IsNullOrEmpty(model.AttenSoilRaw)) { model.AttenSoil = model.AttenFence; model.AttenSoilRaw = model.AttenFenceRaw; }
            if (string.IsNullOrEmpty(model.AttenGlassRaw)) { model.AttenGlass = 100; model.AttenGlassRaw = "100"; }
            if (string.IsNullOrEmpty(model.PenAttenPlasticRaw)) { model.PenAttenPlastic = model.PenAttenThickMetal; model.PenAttenPlasticRaw = model.PenAttenThickMetalRaw; }
            if (string.IsNullOrEmpty(model.PenAttenSoilRaw)) { model.PenAttenSoil = model.PenAttenFence; model.PenAttenSoilRaw = model.PenAttenFenceRaw; }
            if (string.IsNullOrEmpty(model.PenAttenGlassRaw)) { model.PenAttenGlass = model.AttenGlass; model.PenAttenGlassRaw = model.AttenGlassRaw; }
            foreach (CaliberRow caliberRow in model.Calibers)
            {
                if (!caliberRow.HasPlastic) { caliberRow.Plastic = caliberRow.ThickMetal; }
                if (!caliberRow.HasSoil) { caliberRow.Soil = caliberRow.Fence; }
                if (!caliberRow.HasGlass) { caliberRow.Glass = "100"; }
            }
            return model;
        }

        private static bool CheckChances(string text, string what, List<string> errors)
        {
            string trimmed = (text == null ? "" : text.Trim());
            if (trimmed.Length == 0)
            {
                errors.Add(what + ": give at least one chance, e.g. 40,20");
                return false;
            }
            string[] parts = trimmed.Split(new char[] { ',', ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length == 0 || parts.Length > 8)
            {
                errors.Add(what + ": use 1 to 8 chances, e.g. 40,20");
                return false;
            }
            foreach (string part in parts)
            {
                int value;
                if (!int.TryParse(part, out value) || value < 0 || value > 100)
                {
                    errors.Add(what + ": \"" + part + "\" is not a percentage between 0 and 100");
                    return false;
                }
            }
            return true;
        }

        private static bool CheckPercent(string text, string what, List<string> errors)
        {
            float value;
            if (string.IsNullOrEmpty(text) ||
                !float.TryParse(text.Trim(), System.Globalization.NumberStyles.Float,
                                System.Globalization.CultureInfo.InvariantCulture, out value) ||
                !(value >= 0f && value <= 100f))
            {
                errors.Add(what + ": enter a percentage from 0 to 100");
                return false;
            }
            return true;
        }

        public bool Validate(List<string> errors)
        {
            if (MaxObstacles < 1 || MaxObstacles > 8)
            {
                errors.Add("Maximum obstacles must be 1 to 8");
            }
            if (WallBreachRegionCm < 5 || WallBreachRegionCm > 500)
            {
                errors.Add("Wall breach region tolerance must be 5 to 500 cm");
            }
            if (WallBreachRadiusCm < 5 || WallBreachRadiusCm > 500)
            {
                errors.Add("Wall breach blast radius must be 5 to 500 cm");
            }
            if (WallBreakRadiusCm < 5 || WallBreakRadiusCm > 500)
            {
                errors.Add("Wall breach hole radius must be 5 to 500 cm");
            }
            CheckChances(AttenWallRaw, "damage kept wall", errors);
            CheckChances(AttenWoodRaw, "damage kept wood", errors);
            CheckChances(AttenMetalRaw, "damage kept metal", errors);
            CheckChances(AttenFenceRaw, "damage kept fence", errors);
            CheckChances(AttenThickMetalRaw, "damage kept thick metal", errors);
            CheckChances(AttenArmorSteelRaw, "damage kept armor steel", errors);
            CheckChances(AttenHumanRaw, "damage kept human", errors);
            CheckChances(AttenPlasticRaw, "damage kept plastic", errors);
            CheckChances(AttenSoilRaw, "damage kept soil", errors);
            CheckChances(AttenGlassRaw, "damage kept glass", errors);
            CheckChances(PenAttenWallRaw, "penetration kept wall", errors);
            CheckChances(PenAttenWoodRaw, "penetration kept wood", errors);
            CheckChances(PenAttenMetalRaw, "penetration kept metal", errors);
            CheckChances(PenAttenFenceRaw, "penetration kept fence", errors);
            CheckChances(PenAttenThickMetalRaw, "penetration kept thick metal", errors);
            CheckChances(PenAttenArmorSteelRaw, "penetration kept armor steel", errors);
            CheckChances(PenAttenHumanRaw, "penetration kept human", errors);
            CheckChances(PenAttenPlasticRaw, "penetration kept plastic", errors);
            CheckChances(PenAttenSoilRaw, "penetration kept soil", errors);
            CheckChances(PenAttenGlassRaw, "penetration kept glass", errors);
            CheckPercent(ArmorApRetention, "body armor / helmet AP retention", errors);
            CheckPercent(ShieldApRetention, "shield AP retention", errors);
            if (Calibers.Count == 0)
            {
                errors.Add("There is no caliber group");
            }
            HashSet<string> seenNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (CaliberRow row in Calibers)
            {
                string label = "Caliber " + row.Name;
                if (row.Name == null || row.Name.Trim().Length == 0)
                {
                    errors.Add("A caliber group has no name");
                    continue;
                }
                if (!seenNames.Add(row.Name.Trim()))
                {
                    errors.Add(label + ": a caliber group with this name already exists");
                }
                if (row.Limit < 1 || row.Limit > 8)
                {
                    errors.Add(label + ": the limit must be 1 to 8");
                }
                CheckChances(row.Wall, label + " wall", errors);
                CheckChances(row.Wood, label + " wood", errors);
                CheckChances(row.Metal, label + " metal", errors);
                CheckChances(row.Fence, label + " fence", errors);
                CheckChances(row.Plastic, label + " plastic", errors);
                CheckChances(row.Soil, label + " soil", errors);
                CheckChances(row.Glass, label + " glass", errors);
                int wallBreak;
                if (!int.TryParse(row.WallBreak == null ? "" : row.WallBreak.Trim(), out wallBreak) || wallBreak < 0)
                {
                    errors.Add(label + ": wall break must be a whole number of hits (0 disables it)");
                }
                int breakShots;
                if (!int.TryParse(row.BreakShots == null ? "" : row.BreakShots.Trim(), out breakShots) || breakShots < 0)
                {
                    errors.Add(label + ": break_shots must be a whole number of hits (0 disables it)");
                }
                if (!Eq(row.Human, "vanilla"))
                {
                    CheckChances(row.Human, label + " human (one chance per body)", errors);
                }
                float armorAp;
                if (!string.IsNullOrEmpty(row.ArmorAp) &&
                    (!float.TryParse(row.ArmorAp.Trim(), System.Globalization.NumberStyles.Float,
                                     System.Globalization.CultureInfo.InvariantCulture, out armorAp) || armorAp < 0f))
                {
                    errors.Add(label + ": armor_ap must be a number (0 disables the gate)");
                }
                float ricochetScale;
                if (!float.TryParse(row.RicochetScale == null ? "" : row.RicochetScale.Trim(),
                                    System.Globalization.NumberStyles.Float,
                                    System.Globalization.CultureInfo.InvariantCulture, out ricochetScale) ||
                    ricochetScale < 0f || ricochetScale > 1000f)
                {
                    errors.Add(label + ": ricochet_scale must be a number from 0 to 1000 (percent)");
                }
            }
            foreach (SurfaceRow surface in Surfaces)
            {
                if (surface.Name == null || surface.Name.Trim().Length == 0)
                {
                    errors.Add("A surface has no entity template name");
                    continue;
                }
                string material = (surface.Material == null ? "" : surface.Material.Trim().ToLowerInvariant());
                if (material == SurfaceRow.UnboundMaterial)
                {
                    continue; // shown for editing only; Save does not write it
                }
                if (material != "wall" && material != "wood" && material != "metal" && material != "fence" &&
                    material != "thickmetal" && material != "armorsteel" && material != "armoursteel" &&
                    material != "human" && material != "plastic" && material != "soil" &&
                    material != "glass" && material != "block" && material != "pass")
                {
                    errors.Add("Surface " + surface.Name + ": material must be wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass, block or pass");
                }
            }
            foreach (AmmoRow rule in Ammo)
            {
                if (rule.Match == null || rule.Match.Trim().Length == 0)
                {
                    errors.Add("An ammo rule has no name part");
                    continue;
                }
                if (FindCaliber(rule.Caliber) == null)
                {
                    errors.Add("Ammo " + rule.Match + ": there is no caliber group named \"" + rule.Caliber + "\"");
                }
            }
            return errors.Count == 0;
        }

        // The attenuation fields show only the first value of a list; the rest of the list survives a save.
        private static string WithFirst(string raw, int value)
        {
            if (string.IsNullOrEmpty(raw))
            {
                return value.ToString();
            }
            string[] parts = raw.Split(',');
            parts[0] = value.ToString();
            return string.Join(",", parts);
        }

        public void Save(string path)
        {
            StringBuilder text = new StringBuilder();
            text.AppendLine("; FBI HRT WP - wall penetration settings. Written by WallPen_Editor.exe.");
            text.AppendLine("; The game reads this once at start: fully quit and relaunch after changing it.");
            text.AppendLine();
            text.AppendLine("[general]");
            text.AppendLine("enabled=" + (Enabled ? "1" : "0"));
            text.AppendLine("debug=" + (Debug ? "1" : "0"));
            text.AppendLine("; 0 = no human pass-through, 1 = the game's own flag (one body), 2 = per-body rolls");
            text.AppendLine("human_mode=" + HumanMode.ToString());
            text.AppendLine("; Bullets from a trooper also damage teammates on the same side (friendly fire)");
            text.AppendLine("friendly_fire=" + (FriendlyFire ? "1" : "0"));
            text.AppendLine("effects=" + (Effects ? "1" : "0"));
            text.AppendLine("name_fallback=" + (NameFallback ? "1" : "0"));
            text.AppendLine("options=" + (Options ? "1" : "0"));
            text.AppendLine("hook_bullet=" + (HookBullet ? "1" : "0"));
            text.AppendLine("hook_damage=" + (HookDamage ? "1" : "0"));
            text.AppendLine("break_walls=" + (BreakWalls ? "1" : "0"));
            text.AppendLine("wall_breach_area=" + (WallBreachArea ? "1" : "0"));
            text.AppendLine("wall_breach_region_cm=" + WallBreachRegionCm.ToString());
            text.AppendLine("wall_breach_radius_cm=" + WallBreachRadiusCm.ToString());
            text.AppendLine("wall_break_radius_cm=" + WallBreakRadiusCm.ToString());
            foreach (string extra in GeneralExtras)
            {
                text.AppendLine(extra);
            }
            text.AppendLine();
            text.AppendLine("[limits]");
            text.AppendLine("max_obstacles=" + MaxObstacles.ToString());
            foreach (string extra in LimitExtras)
            {
                text.AppendLine(extra);
            }
            text.AppendLine();
            text.AppendLine("[attenuation]");
            text.AppendLine("; damage kept after crossing one surface, percent");
            text.AppendLine("wall=" + WithFirst(AttenWallRaw, AttenWall));
            text.AppendLine("wood=" + WithFirst(AttenWoodRaw, AttenWood));
            text.AppendLine("metal=" + WithFirst(AttenMetalRaw, AttenMetal));
            text.AppendLine("fence=" + WithFirst(AttenFenceRaw, AttenFence));
            text.AppendLine("thickmetal=" + WithFirst(AttenThickMetalRaw, AttenThickMetal));
            text.AppendLine("armorsteel=" + WithFirst(AttenArmorSteelRaw, AttenArmorSteel));
            text.AppendLine("human=" + WithFirst(AttenHumanRaw, AttenHuman));
            text.AppendLine("plastic=" + WithFirst(AttenPlasticRaw, AttenPlastic));
            text.AppendLine("soil=" + WithFirst(AttenSoilRaw, AttenSoil));
            text.AppendLine("glass=" + WithFirst(AttenGlassRaw, AttenGlass));
            foreach (string extra in AttenuationExtras)
            {
                text.AppendLine(extra);
            }
            text.AppendLine();
            text.AppendLine("[penetration_attenuation]");
            text.AppendLine("; armor penetration kept after crossing one surface, percent (shipped defaults are independent)");
            text.AppendLine("wall=" + WithFirst(PenAttenWallRaw, PenAttenWall));
            text.AppendLine("wood=" + WithFirst(PenAttenWoodRaw, PenAttenWood));
            text.AppendLine("metal=" + WithFirst(PenAttenMetalRaw, PenAttenMetal));
            text.AppendLine("fence=" + WithFirst(PenAttenFenceRaw, PenAttenFence));
            text.AppendLine("thickmetal=" + WithFirst(PenAttenThickMetalRaw, PenAttenThickMetal));
            text.AppendLine("armorsteel=" + WithFirst(PenAttenArmorSteelRaw, PenAttenArmorSteel));
            text.AppendLine("human=" + WithFirst(PenAttenHumanRaw, PenAttenHuman));
            text.AppendLine("plastic=" + WithFirst(PenAttenPlasticRaw, PenAttenPlastic));
            text.AppendLine("soil=" + WithFirst(PenAttenSoilRaw, PenAttenSoil));
            text.AppendLine("glass=" + WithFirst(PenAttenGlassRaw, PenAttenGlass));
            foreach (string extra in PenAttenuationExtras)
            {
                text.AppendLine(extra);
            }
            text.AppendLine();
            text.AppendLine("[surfaces]");
            text.AppendLine("; entity template name = material (wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass, block, pass)");
            foreach (SurfaceRow surface in Surfaces)
            {
                string material = (surface.Material == null ? "wall" : surface.Material.Trim().ToLowerInvariant());
                if (material == SurfaceRow.UnboundMaterial)
                {
                    continue; // unresolved entities are editor-only hints until a material is assigned
                }
                text.AppendLine(surface.Name.Trim() + "=" + material);
            }
            text.AppendLine();
            text.AppendLine("[ammo]");
            text.AppendLine("; ammo template name part = caliber group (the longest matching part wins)");
            foreach (AmmoRow rule in Ammo)
            {
                text.AppendLine(rule.Match.Trim() + "=" + rule.Caliber.Trim());
            }
            text.AppendLine();
            foreach (CaliberRow row in Calibers)
            {
                text.AppendLine("[caliber." + row.Name.Trim() + "]");
                text.AppendLine("wall=" + row.Wall.Trim());
                text.AppendLine("wood=" + row.Wood.Trim());
                text.AppendLine("metal=" + row.Metal.Trim());
                text.AppendLine("fence=" + row.Fence.Trim());
                text.AppendLine("thickmetal=" + (row.ThickMetal == null ? "0,0,0,0" : row.ThickMetal.Trim()));
                text.AppendLine("armorsteel=" + (row.ArmorSteel == null ? "0,0,0,0" : row.ArmorSteel.Trim()));
                text.AppendLine("wall_break=" + row.WallBreak.Trim());
                text.AppendLine("break_shots=" + (row.BreakShots == null ? "0" : row.BreakShots.Trim()));
                text.AppendLine("human=" + row.Human.Trim());
                text.AppendLine("plastic=" + (row.Plastic == null ? "0,0,0,0" : row.Plastic.Trim()));
                text.AppendLine("soil=" + (row.Soil == null ? "0,0,0,0" : row.Soil.Trim()));
                text.AppendLine("glass=" + (row.Glass == null ? "100" : row.Glass.Trim()));
                text.AppendLine("limit=" + row.Limit.ToString());
                text.AppendLine("armor_ap=" + (row.ArmorAp == null ? "0" : row.ArmorAp.Trim()));
                text.AppendLine("ricochet_scale=" + (row.RicochetScale == null ? "100" : row.RicochetScale.Trim()));
                if (!row.Enabled)
                {
                    text.AppendLine("enabled=0");
                }
                foreach (string extra in row.ExtraLines)
                {
                    text.AppendLine(extra);
                }
                text.AppendLine();
            }
            text.AppendLine("[armor]");
            text.AppendLine("; armor penetration retained after penetrating body armor/helmet or a shield, percent");
            text.AppendLine("armor_ap_retention_percent=" + (ArmorApRetention == null ? "95" : ArmorApRetention.Trim()));
            text.AppendLine("shield_ap_retention_percent=" + (ShieldApRetention == null ? "90" : ShieldApRetention.Trim()));
            foreach (string extra in ArmorExtras)
            {
                text.AppendLine(extra);
            }
            text.AppendLine();
            if (OtherSections.Count > 0)
            {
                text.AppendLine();
                foreach (string raw in OtherSections)
                {
                    text.AppendLine(raw);
                }
            }
            File.WriteAllText(path, text.ToString(), new UTF8Encoding(false));
        }
    }

    internal sealed class EditorForm : Form
    {
        private readonly string _settingsDir;
        private string _path;
        private Model _model;
        private bool _loading;
        private readonly ToolTip _scanTip = new ToolTip();

        private readonly Label _pathLabel = new Label();
        private readonly ListBox _caliberList = new ListBox();
        private readonly TextBox _caliberName = new TextBox();
        private readonly TextBox _wallChances = new TextBox();
        private readonly TextBox _woodChances = new TextBox();
        private readonly TextBox _metalChances = new TextBox();
        private readonly TextBox _fenceChances = new TextBox();
        private readonly TextBox _thickMetalChances = new TextBox();
        private readonly TextBox _armorSteelChances = new TextBox();
        private readonly TextBox _plasticChances = new TextBox();
        private readonly TextBox _soilChances = new TextBox();
        private readonly TextBox _glassChances = new TextBox();
        private readonly TextBox _wallBreak = new TextBox();
        private readonly TextBox _breakShots = new TextBox();
        private readonly TextBox _humanChances = new TextBox();
        private readonly NumericUpDown _limit = new NumericUpDown();
        private readonly TextBox _armorAp = new TextBox();
        private readonly TextBox _ricochetScale = new TextBox();
        private readonly NumericUpDown _humanMode = new NumericUpDown();
        private readonly CheckBox _effects = new CheckBox();
        private readonly CheckBox _friendlyFire = new CheckBox();
        private readonly CheckBox _caliberEnabled = new CheckBox();
        private readonly DataGridView _surfaceGrid = new DataGridView();
        private readonly DataGridView _ammoGrid = new DataGridView();
        private readonly BindingList<SurfaceRow> _surfaceRows = new BindingList<SurfaceRow>();
        private readonly TextBox _surfaceSearch = new TextBox();
        private readonly ComboBox _surfaceMaterialFilter = new ComboBox();
        private readonly Label _surfaceCount = new Label();
        private readonly BindingList<AmmoRow> _ammoRows = new BindingList<AmmoRow>();
        private readonly TextBox _ammoSearch = new TextBox();
        private readonly ComboBox _ammoCategory = new ComboBox();
        private readonly Label _ammoCount = new Label();
        private readonly CheckBox _enabled = new CheckBox();
        private readonly CheckBox _debug = new CheckBox();
        private readonly CheckBox _breakWalls = new CheckBox();
        private readonly CheckBox _wallBreachArea = new CheckBox();
        private readonly NumericUpDown _wallBreachRegionCm = new NumericUpDown();
        private readonly NumericUpDown _wallBreachRadiusCm = new NumericUpDown();
        private readonly NumericUpDown _wallBreakRadiusCm = new NumericUpDown();
        private readonly NumericUpDown _maxObstacles = new NumericUpDown();
        private readonly TextBox _attenWall = new TextBox();
        private readonly TextBox _attenWood = new TextBox();
        private readonly TextBox _attenMetal = new TextBox();
        private readonly TextBox _attenFence = new TextBox();
        private readonly TextBox _attenThickMetal = new TextBox();
        private readonly TextBox _attenArmorSteel = new TextBox();
        private readonly TextBox _attenHuman = new TextBox();
        private readonly TextBox _attenPlastic = new TextBox();
        private readonly TextBox _attenSoil = new TextBox();
        private readonly TextBox _attenGlass = new TextBox();
        private readonly TextBox _penAttenWall = new TextBox();
        private readonly TextBox _penAttenWood = new TextBox();
        private readonly TextBox _penAttenMetal = new TextBox();
        private readonly TextBox _penAttenFence = new TextBox();
        private readonly TextBox _penAttenThickMetal = new TextBox();
        private readonly TextBox _penAttenArmorSteel = new TextBox();
        private readonly TextBox _penAttenHuman = new TextBox();
        private readonly TextBox _penAttenPlastic = new TextBox();
        private readonly TextBox _penAttenSoil = new TextBox();
        private readonly TextBox _penAttenGlass = new TextBox();
        private readonly TextBox _armorApRetention = new TextBox();
        private readonly TextBox _shieldApRetention = new TextBox();
        private readonly Label _status = new Label();

        private const string HelpText =
            "FBI HRT Ballistics - settings editor help\r\n" +
            "For Door Kickers 2 1.16 with dk2ml v2.1.0.\r\n" +
            "\r\n" +
            "Tabs\r\n" +
            "  Calibers & chances - per-caliber penetration, breakage and ricochet multiplier\r\n" +
            "  Surfaces           - bind entity template names to materials\r\n" +
            "  Ammo mapping       - map ammunition template names to caliber groups\r\n" +
            "  Damage & general   - global switches, layer retention, armor/shield AP retention and limits\r\n" +
            "\r\n" +
            "Materials\r\n" +
            "  Every surface is an entity template name, bound to one material:\r\n" +
            "    wall       - masonry and concrete\r\n" +
            "    wood       - wooden doors, planks and furniture (wooden doors can break)\r\n" +
            "    metal      - thin metal doors, gates, grates and metal fences\r\n" +
            "    fence      - thick walls and barriers, stone/concrete barriers and most pillars\r\n" +
            "    thickmetal - metal barricades, ordinary vehicles and garage doors\r\n" +
            "    armorsteel - tanks, armoured vehicles and helicopters (normally never penetrated)\r\n" +
            "    human      - bodies with their own pass-through chance (see Human)\r\n" +
            "    plastic    - fridges and plastic furniture; thick-metal ballistics, wall-style FX\r\n" +
            "    soil       - sandbags; fence ballistics, wall-style FX\r\n" +
            "    glass      - reserved: 100% penetration, no damage/AP loss, no FX and never ricochets\r\n" +
            "    block      - stops bullets and is never penetrated\r\n" +
            "    pass       - removed from the hit list (window frames, trim, non-blocking decoration)\r\n" +
            "  Any entity the game builds can be listed, not only walls and doors. No entities are mapped\r\n" +
            "  to glass by default. The name must match game data exactly, including spaces and case.\r\n" +
            "  Search name/Material filters the list. Load unbound scans game and mod entities that are\r\n" +
            "  not in the list; Human entities are auto-classified as human.\r\n" +
            "\r\n" +
            "Calibers & chances\r\n" +
            "  Each caliber group has its own chances for Wall, Wood, Metal, Fence, Thick metal,\r\n" +
            "  Armor steel, Plastic, Soil and Glass, plus the Human chance, in percent.\r\n" +
            "  \"40,20\" means 40% at the first surface of that material and 20% at the second.\r\n" +
            "  The last value repeats when the limit allows more surfaces than listed.\r\n" +
            "  A 0% stage stops the bullet there. Use Enabled to disable one group without deleting it.\r\n" +
            "  Limit (1-8): how many surfaces one bullet of that caliber may cross. It overrides the\r\n" +
            "  general default maximum for this group.\r\n" +
            "  Armor AP gate: a body is not pierced while the ammunition's armour penetration is below\r\n" +
            "  this number; 0 disables the check.\r\n" +
            "  Wall breach hits: shots needed to open a wall for this caliber; 0 means this caliber cannot\r\n" +
            "  breach walls. Turn on Enabled (break_walls) in Damage & general first (default off).\r\n" +
            "  Wood break shots: shots needed to break a wooden door; 0 means it never breaks for this\r\n" +
            "  caliber. The native breacher-shotgun action is left to the game.\r\n" +
            "  Ricochet scale (%): multiplies the final ricochet chance after the angle and material\r\n" +
            "  adjustments. 100 = unchanged, 120 = 1.2x, 30 = 30% of normal, 0 = this group never ricochets.\r\n" +
            "\r\n" +
            "Human\r\n" +
            "  Human chance is the chance to pass through each body, nearest first: \"80,55,35\" means\r\n" +
            "  80% through the first body, 55% through the second, then 35%. \"vanilla\" keeps the game's\r\n" +
            "  own behaviour. Damage behind each crossed body is scaled by the human attenuation.\r\n" +
            "  Human pass-through in Damage & general selects the mode: 0 = off, 1 = the game's own flag\r\n" +
            "  (one body), 2 = per-body chances using the values above.\r\n" +
            "\r\n" +
            "Damage & general\r\n" +
            "  Enabled switches the core penetration/ricochet module. Debug log writes detailed decisions\r\n" +
            "  to the dk2ml log. Effects controls FHB impact dust/sparks; the native centre hit particles\r\n" +
            "  are suppressed when FHB replaces them.\r\n" +
            "  Friendly fire lets teammates be hit; civilians/hostages/HVTs are separate settings in the\r\n" +
            "  in-game panel / penetration.ini.\r\n" +
            "  Default maximum obstacles: fallback limit for caliber groups without their own Limit.\r\n" +
            "  Wall breaching requires both Enabled (break_walls) and Area-based hits below. If either is\r\n" +
            "  off, FHB does not accumulate wall hits or breach walls at all; the old immediate per-wall\r\n" +
            "  fallback has been removed. With both on, hits are grouped by wall and local region; each hit\r\n" +
            "  adds 1/effective wall_break for its caliber and mixed calibers add up to 1.00 progress.\r\n" +
            "  Wall breach hits is the Realistic base table. In-game Wall breach shot table selects Realistic\r\n" +
            "  (default) or Destruction (about half, rounded up: 4->2, 12->6, 24->12, 60->30, 100->50, 120->60).\r\n" +
            "  AP and non-AP rounds of the same caliber class use the same count. The in-game Enable wall\r\n" +
            "  breaching switch sets break_walls and wall_breach_area together. Region tolerance (cm)\r\n" +
            "  merges nearby hits on the wall plane; blast radius (cm) also selects neighboring wall segments.\r\n" +
            "  Native hole radius (cm) maps to Damage.radius and controls how large a hole Wall_Server cuts\r\n" +
            "  (default25 = 0.25 m; 0 gives no hole). Explosive amount/type/force stay in\r\n" +
            "  wall_break_damage / wall_break_type / wall_break_force; radius is wall_break_radius_cm.\r\n" +
            "  Damage kept: share of damage a bullet keeps after each crossed layer. 75,55,35 in wall\r\n" +
            "  means 75% behind one wall, 55% behind two and 35% behind three.\r\n" +
            "  Penetration attenuation: share of armour-penetration value kept after each layer; it feeds\r\n" +
            "  later armour and shield rolls. Both lists accept up to 8 comma-separated percentages.\r\n" +
            "  Armor / shield AP retention: share of AP kept after penetrating body armor or a helmet\r\n" +
            "  (default 95%) and after a shield (default 90%). 100 = no AP loss.\r\n" +
            "\r\n" +
            "Ammo mapping\r\n" +
            "  Ammo template names are matched by part: the longest matching rule wins. Unmatched ammo\r\n" +
            "  uses the \"default\" group. Search name filters Match; Category filters Caliber.\r\n" +
            "  Add creates a new group (custom1, custom2, ...). Scan ammo saves the config, scans game and\r\n" +
            "  Workshop XML and adds missing ammo mappings and groups (needs Python 3 on PATH).\r\n" +
            "\r\n" +
            "More settings (not on these tabs)\r\n" +
            "  The in-game Modloader > FBI HRT Ballistics panel and penetration.ini expose the full set.\r\n" +
            "  - Ricochet: angle 45-85 degrees from the surface normal, per-material modifiers, damage/AP\r\n" +
            "    fractions (50%/50%), 1% crit chance, 2 degree scatter and the ricochet tracer switch.\r\n" +
            "  - Armour: armour penetration curve, blunt damage, torso/helmet arcs and limb fallback.\r\n" +
            "  - Friendly fire categories, AI reactions, impact/near-miss sounds and tuning values.\r\n" +
            "    Hit feedback and near-miss sounds have separate camera-attenuation switches in the game panel.\r\n" +
            "  - Replay: FHB records its sound and FX events into new replay files. Existing replays do\r\n" +
            "    not contain them; native hit particles remain available in replays.\r\n" +
            "  The editor keeps keys and sections it does not edit verbatim when saving.\r\n" +
            "\r\n" +
            "Saving, backups and logs\r\n" +
            "  Save writes the open penetration.ini. Reload discards unsaved changes. Restore defaults\r\n" +
            "  backs up the current file to the backups folder and restores the shipped defaults.\r\n" +
            "  Fully quit and relaunch the game after edits via DoorKickers2_sandbox.exe (or the Sandbox\r\n" +
            "  prompt).\r\n" +
            "  Logs: %LOCALAPPDATA%\\KillHouseGames\\DoorKickers2\\dk2ml\\dk2ml.log (also in sandbox;\r\n" +
            "  game folder dk2ml.log is no longer used by v2.1.0). Tail it while testing.\r\n" +
            "  In v2.1.0, replacing a DLL changes its authorisation fingerprint: choose Continue at the\r\n" +
            "  next start, or remove the mod's allow: line in dk2ml.ini to be asked again.\r\n" +
            "\r\n" +
            "Compatibility\r\n" +
            "  Wall Penetrating can run alongside FHB. When detected, WallPen owns enemy AI and enemy-side\r\n" +
            "  penetration; FHB keeps player-side penetration, friendly fire and its FX/sound layer.\r\n" +
            "  With Triview Assault loaded, FHB switches to surface penetration and sound-only hit feedback.\r\n" +
            "  Other dk2ml plugins are left alone. Full option reference: the project README or Workshop page.";

        // Where the editor reads when it is started on its own: the plugin's real settings file first, then the defaults
        // shipped next to the editor. Opening the editor must never show an empty screen.
        public static string ResolvePath(string settingsDir, string file)
        {
            if (!string.IsNullOrEmpty(file))
            {
                return file;
            }
            string settingsCandidate = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                Path.Combine("KillHouseGames", "DoorKickers2", "dk2ml", "FHB_Ballistics", "penetration.ini"));
            if (!string.IsNullOrEmpty(settingsDir))
            {
                settingsCandidate = Path.Combine(settingsDir, "penetration.ini");
            }
            string exeDir = Path.GetDirectoryName(Application.ExecutablePath);
            string shipped = string.IsNullOrEmpty(exeDir)
                                 ? ""
                                 : Path.Combine(Path.Combine(exeDir, "defaults"), "penetration.ini");
            if (File.Exists(settingsCandidate))
            {
                return settingsCandidate;
            }
            if (shipped.Length > 0 && File.Exists(shipped))
            {
                return shipped;
            }
            return settingsCandidate;
        }

        public EditorForm(string settingsDir, string file)
        {
            _settingsDir = settingsDir;
            _path = ResolvePath(settingsDir, file);

            Text = "FBI HRT Ballistics - FHB Editor";
            Rectangle area = Screen.PrimaryScreen != null
                                 ? Screen.PrimaryScreen.WorkingArea
                                 : new Rectangle(0, 0, 1280, 820);
            Width = Math.Min(1280, area.Width - 32);
            Height = Math.Min(820, area.Height - 48);
            MinimumSize = new Size(Math.Min(1040, Width), Math.Min(680, Height));
            StartPosition = FormStartPosition.CenterScreen;
            Font = new Font("Segoe UI", 9F);

            BuildLayout();
            Reload();
        }

        private void BuildLayout()
        {
            Panel top = new Panel();
            top.Dock = DockStyle.Top;
            top.Height = 46;

            Button open = new Button();
            open.Text = "Open...";
            open.Width = 90;
            open.Left = 8;
            open.Top = 8;
            open.Click += delegate { OpenAnother(); };
            top.Controls.Add(open);

            Button reload = new Button();
            reload.Text = "Reload";
            reload.Width = 90;
            reload.Left = 104;
            reload.Top = 8;
            reload.Click += delegate { Reload(); };
            top.Controls.Add(reload);

            Button save = new Button();
            save.Text = "Save";
            save.Width = 110;
            save.Left = 200;
            save.Top = 8;
            save.Font = new Font(Font, FontStyle.Bold);
            save.Click += delegate { SaveFile(); };
            top.Controls.Add(save);

            Button scan = new Button();
            scan.Text = "Scan ammo";
            scan.Width = 130;
            scan.Left = 316;
            scan.Top = 8;
            scan.Click += delegate { ScanMissingAmmo(); };
            top.Controls.Add(scan);
            _scanTip.SetToolTip(scan, "Scan the game and Workshop XML, then add missing ammunition rules to the open config");

            Button restore = new Button();
            restore.Text = "Restore defaults";
            restore.Width = 140;
            restore.Left = 456;
            restore.Top = 8;
            restore.Click += delegate { RestoreDefaults(); };
            top.Controls.Add(restore);
            _scanTip.SetToolTip(restore, "Back up the current settings, then restore the shipped defaults");

            _pathLabel.AutoSize = false;
            _pathLabel.Left = 606;
            _pathLabel.Top = 13;
            _pathLabel.Width = 640;
            _pathLabel.Height = 20;
            _pathLabel.AutoEllipsis = true;
            _pathLabel.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            top.Controls.Add(_pathLabel);
            top.Resize += delegate { _pathLabel.Width = Math.Max(120, top.ClientSize.Width - _pathLabel.Left - 12); };

            Controls.Add(top);

            StatusStrip strip = new StatusStrip();
            ToolStripStatusLabel label = new ToolStripStatusLabel();
            label.Text = "";
            label.Spring = true;
            label.TextAlign = ContentAlignment.MiddleLeft;
            _status.Text = "";
            label.Text = "";
            strip.Items.Add(label);
            _statusLabel = label;
            Controls.Add(strip);
            strip.Dock = DockStyle.Bottom;

            TabControl tabs = new TabControl();
            tabs.Dock = DockStyle.Fill;
            tabs.Padding = new Point(14, 6);
            Controls.Add(tabs);
            tabs.BringToFront();

            tabs.TabPages.Add(BuildCaliberPage());
            tabs.TabPages.Add(BuildSurfacePage());
            tabs.TabPages.Add(BuildAmmoPage());
            tabs.TabPages.Add(BuildDamagePage());
            tabs.TabPages.Add(BuildHelpPage());
        }

        private ToolStripStatusLabel _statusLabel;

        private void SetStatus(string text)
        {
            if (_statusLabel != null)
            {
                _statusLabel.Text = text;
            }
        }

        private TabPage BuildCaliberPage()
        {
            TabPage page = new TabPage("Calibers & chances");

            // Two panes in a table: the list keeps a fixed width, the fields always get the rest. A SplitContainer
            // sets its splitter before it has a real width, so on the first layout it collapses the field pane.
            TableLayoutPanel pageLayout = new TableLayoutPanel();
            pageLayout.Dock = DockStyle.Fill;
            pageLayout.ColumnCount = 2;
            pageLayout.RowCount = 1;
            pageLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 280));
            pageLayout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            pageLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            pageLayout.Margin = new Padding(0);

            Panel left = new Panel();
            left.Dock = DockStyle.Fill;
            left.Padding = new Padding(6);
            left.Margin = new Padding(0);

            Panel listButtons = new Panel();
            listButtons.Dock = DockStyle.Bottom;
            listButtons.Height = 36;

            Button add = new Button();
            add.Text = "Add";
            add.Width = 100;
            add.Left = 4;
            add.Top = 4;
            add.Click += delegate
            {
                // A fresh group gets a name of its own, so two clicks never create the same [caliber.x] twice.
                int index = 1;
                string name = "custom" + index.ToString();
                while (_model.FindCaliber(name) != null)
                {
                    ++index;
                    name = "custom" + index.ToString();
                }
                CaliberRow row = new CaliberRow();
                row.Name = name;
                row.Limit = _model.MaxObstacles;
                _model.Calibers.Add(row);
                _caliberList.Items.Add(row);
                _caliberList.SelectedItem = row;
            };
            listButtons.Controls.Add(add);

            Button remove = new Button();
            remove.Text = "Remove";
            remove.Width = 100;
            remove.Left = 110;
            remove.Top = 4;
            remove.Click += delegate
            {
                CaliberRow row = _caliberList.SelectedItem as CaliberRow;
                if (row == null)
                {
                    return;
                }
                if (string.Equals(row.Name, "default", StringComparison.OrdinalIgnoreCase))
                {
                    MessageBox.Show("The \"default\" group cannot be removed: unmatched ammo uses it.", "WallPen_Editor");
                    return;
                }
                _model.Calibers.Remove(row);
                _caliberList.Items.Remove(row);
            };
            listButtons.Controls.Add(remove);

            _caliberList.Dock = DockStyle.Fill;
            _caliberList.IntegralHeight = false;
            _caliberList.HorizontalScrollbar = true;
            _caliberList.SelectedIndexChanged += delegate { LoadCaliberFields(); };
            left.Controls.Add(_caliberList);
            left.Controls.Add(listButtons);

            Panel right = new Panel();
            right.Dock = DockStyle.Fill;
            right.Padding = new Padding(8);
            right.AutoScroll = true;
            right.Margin = new Padding(0);

            TableLayoutPanel grid = new TableLayoutPanel();
            grid.Dock = DockStyle.Fill;
            grid.Padding = new Padding(4);
            grid.ColumnCount = 4;
            grid.RowCount = 11;
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 150));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 150));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 50));
            for (int row = 0; row < 10; ++row)
            {
                grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 36));
            }
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 96));

            AddCaliberField(grid, "Group name", _caliberName, 0, 0, 3);
            _caliberName.TextChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Wall chances", _wallChances, 0, 1, 1);
            AddCaliberField(grid, "Wood chances", _woodChances, 2, 1, 1);
            _wallChances.TextChanged += delegate { PushCaliberFields(); };
            _woodChances.TextChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Metal chances", _metalChances, 0, 2, 1);
            AddCaliberField(grid, "Fence chances", _fenceChances, 2, 2, 1);
            _metalChances.TextChanged += delegate { PushCaliberFields(); };
            _fenceChances.TextChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Thick metal chances", _thickMetalChances, 0, 3, 1);
            AddCaliberField(grid, "Armor steel chances", _armorSteelChances, 2, 3, 1);
            _thickMetalChances.TextChanged += delegate { PushCaliberFields(); };
            _armorSteelChances.TextChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Human chance", _humanChances, 0, 4, 1);
            AddCaliberField(grid, "Limit (1-8)", _limit, 2, 4, 1);
            _humanChances.TextChanged += delegate { PushCaliberFields(); };
            _limit.Minimum = 1;
            _limit.Maximum = 8;
            _limit.ValueChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Armor AP gate", _armorAp, 0, 5, 1);
            _armorAp.TextChanged += delegate { PushCaliberFields(); };
            _caliberEnabled.Text = "Enabled";
            AddCaliberField(grid, "Enabled", _caliberEnabled, 2, 5, 1);
            _caliberEnabled.CheckedChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Wall breach hits", _wallBreak, 0, 6, 1);
            _wallBreak.TextChanged += delegate { PushCaliberFields(); };
            Label breachHint = new Label();
            breachHint.Text = "0 = this caliber cannot breach a wall";
            breachHint.Dock = DockStyle.Fill;
            breachHint.TextAlign = ContentAlignment.MiddleLeft;
            breachHint.ForeColor = Color.DimGray;
            grid.Controls.Add(breachHint, 2, 6);
            grid.SetColumnSpan(breachHint, 2);

            AddCaliberField(grid, "Wood break shots", _breakShots, 0, 7, 1);
            _breakShots.TextChanged += delegate { PushCaliberFields(); };
            Label breakHint = new Label();
            breakHint.Text = "0 = wooden doors never break for this caliber";
            breakHint.Dock = DockStyle.Fill;
            breakHint.TextAlign = ContentAlignment.MiddleLeft;
            breakHint.ForeColor = Color.DimGray;
            grid.Controls.Add(breakHint, 2, 7);
            grid.SetColumnSpan(breakHint, 2);

            AddCaliberField(grid, "Plastic chances", _plasticChances, 0, 8, 1);
            AddCaliberField(grid, "Soil chances", _soilChances, 2, 8, 1);
            _plasticChances.TextChanged += delegate { PushCaliberFields(); };
            _soilChances.TextChanged += delegate { PushCaliberFields(); };

            AddCaliberField(grid, "Glass chances", _glassChances, 0, 9, 1);
            _glassChances.TextChanged += delegate { PushCaliberFields(); };
            AddCaliberField(grid, "Ricochet scale (%)", _ricochetScale, 2, 9, 1);
            _ricochetScale.TextChanged += delegate { PushCaliberFields(); };

            Label hint = new Label();
            hint.AutoSize = false;
            hint.Dock = DockStyle.Fill;
            hint.Text = "Chances are per crossed surface of that material, e.g. 40,20 = 40% at the first surface, then 20% at the second.\r\n" +
                        "Human: a percentage per body, or \"vanilla\" to keep the game's own behavior. Plastic mirrors thick metal; soil mirrors fence; glass defaults to 100% penetration with no loss.\r\n" +
                        "Wall breach hits / wood break shots: shots needed to cut a wall hole or break a wooden door; 0 disables it.\r\n" +
                        "Ricochet scale: percent multiplier after angle + material chance (100 = unchanged, 120 = AP boost, 30 = 30% of normal).";
            hint.ForeColor = Color.DimGray;
            grid.Controls.Add(hint, 0, 10);
            grid.SetColumnSpan(hint, 4);

            right.Controls.Add(grid);
            pageLayout.Controls.Add(left, 0, 0);
            pageLayout.Controls.Add(right, 1, 0);
            page.Controls.Add(pageLayout);
            return page;
        }

        // Adds a caption and its field to a four-column table. The control goes into the column after the caption;
        // span lets the group name use the whole row.
        private static void AddCaliberField(TableLayoutPanel grid, string caption, Control control, int column, int row,
                                            int span)
        {
            grid.Controls.Add(Caption(caption), column, row);
            control.Dock = DockStyle.Fill;
            control.Margin = new Padding(3);
            grid.Controls.Add(control, column + 1, row);
            if (span > 1)
            {
                grid.SetColumnSpan(control, span);
            }
        }

        private static Label Caption(string text)
        {
            Label label = new Label();
            label.Text = text;
            label.AutoSize = false;
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.TopLeft;
            return label;
        }

        private TabPage BuildSurfacePage()
        {
            TabPage page = new TabPage("Surfaces");

            TableLayoutPanel layout = new TableLayoutPanel();
            layout.Dock = DockStyle.Fill;
            layout.ColumnCount = 1;
            layout.RowCount = 3;
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 38));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 44));

            Panel filter = new Panel();
            filter.Dock = DockStyle.Fill;
            filter.Margin = new Padding(8, 4, 8, 0);

            Label nameLabel = new Label();
            nameLabel.Text = "Search name:";
            nameLabel.AutoSize = false;
            nameLabel.Left = 4;
            nameLabel.Top = 7;
            nameLabel.Width = 82;
            filter.Controls.Add(nameLabel);

            _surfaceSearch.Left = 88;
            _surfaceSearch.Top = 4;
            _surfaceSearch.Width = 220;
            _surfaceSearch.TextChanged += delegate { ApplySurfaceFilter(); };
            filter.Controls.Add(_surfaceSearch);

            Label materialLabel = new Label();
            materialLabel.Text = "Material:";
            materialLabel.AutoSize = false;
            materialLabel.Left = 326;
            materialLabel.Top = 7;
            materialLabel.Width = 60;
            filter.Controls.Add(materialLabel);

            _surfaceMaterialFilter.Left = 390;
            _surfaceMaterialFilter.Top = 3;
            _surfaceMaterialFilter.Width = 140;
            _surfaceMaterialFilter.DropDownStyle = ComboBoxStyle.DropDownList;
            _surfaceMaterialFilter.SelectedIndexChanged += delegate { ApplySurfaceFilter(); };
            filter.Controls.Add(_surfaceMaterialFilter);

            Button loadUnbound = new Button();
            loadUnbound.Text = "Load unbound";
            loadUnbound.Left = 540;
            loadUnbound.Top = 3;
            loadUnbound.Width = 130;
            loadUnbound.Click += delegate { LoadUnboundEntities(); };
            filter.Controls.Add(loadUnbound);

            Button clear = new Button();
            clear.Text = "Clear";
            clear.Left = 680;
            clear.Top = 3;
            clear.Width = 70;
            clear.Click += delegate
            {
                _surfaceSearch.Text = "";
                if (_surfaceMaterialFilter.Items.Count > 0)
                {
                    _surfaceMaterialFilter.SelectedIndex = 0;
                }
                ApplySurfaceFilter();
            };
            filter.Controls.Add(clear);

            _surfaceCount.AutoSize = false;
            _surfaceCount.Left = 760;
            _surfaceCount.Top = 7;
            _surfaceCount.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            filter.Controls.Add(_surfaceCount);
            filter.Resize += delegate { _surfaceCount.Width = Math.Max(60, filter.ClientSize.Width - _surfaceCount.Left - 8); };

            _surfaceGrid.Dock = DockStyle.Fill;
            _surfaceGrid.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
            _surfaceGrid.AllowUserToAddRows = true;
            _surfaceGrid.AllowUserToDeleteRows = true;
            _surfaceGrid.RowHeadersWidth = 24;
            _surfaceGrid.Margin = new Padding(8, 4, 8, 0);
            _surfaceGrid.DataSource = _surfaceRows;
            _surfaceGrid.DataBindingComplete += delegate { ApplySurfaceFilter(); };
            _surfaceGrid.RowsAdded += delegate { ApplySurfaceFilter(); };
            _surfaceGrid.RowsRemoved += delegate { ApplySurfaceFilter(); };

            Label hint = new Label();
            hint.Dock = DockStyle.Fill;
            hint.Margin = new Padding(8, 0, 8, 0);
            hint.Text = "Name = the game's entity template name (for example Wall, door_wood_01, door_metal_sheet, or a human template).\r\n" +
                        "Material = wall, wood, metal, fence, thickmetal, armorsteel, human, plastic, soil, glass, block (never penetrated) or pass (removed from the hit list).";

            layout.Controls.Add(filter, 0, 0);
            layout.Controls.Add(_surfaceGrid, 0, 1);
            layout.Controls.Add(hint, 0, 2);
            page.Controls.Add(layout);
            return page;
        }

        private void PopulateSurfaceMaterials()
        {
            string selected = _surfaceMaterialFilter.SelectedItem as string;
            string[] materials = {
                "All materials", "wall", "wood", "metal", "fence", "thickmetal", "armorsteel",
                "human", "plastic", "soil", "glass", "block", "pass", SurfaceRow.UnboundMaterial
            };
            _surfaceMaterialFilter.BeginUpdate();
            _surfaceMaterialFilter.Items.Clear();
            foreach (string material in materials)
            {
                _surfaceMaterialFilter.Items.Add(material);
            }
            _surfaceMaterialFilter.EndUpdate();
            int selectedIndex = selected == null ? -1 : _surfaceMaterialFilter.FindStringExact(selected);
            _surfaceMaterialFilter.SelectedIndex = selectedIndex >= 0 ? selectedIndex : 0;
        }

        private void ApplySurfaceFilter()
        {
            if (_surfaceGrid == null || _surfaceGrid.Rows == null)
            {
                return;
            }
            string query = _surfaceSearch.Text.Trim();
            string material = _surfaceMaterialFilter.SelectedItem as string;
            bool allMaterials = string.IsNullOrEmpty(material) ||
                                string.Equals(material, "All materials", StringComparison.OrdinalIgnoreCase);
            int shown = 0;
            int total = 0;
            if (_surfaceGrid.IsCurrentCellInEditMode)
            {
                _surfaceGrid.EndEdit();
            }
            _surfaceGrid.CurrentCell = null;
            foreach (DataGridViewRow gridRow in _surfaceGrid.Rows)
            {
                if (gridRow.IsNewRow)
                {
                    gridRow.Visible = true;
                    continue;
                }
                SurfaceRow row = gridRow.DataBoundItem as SurfaceRow;
                if (row == null)
                {
                    continue;
                }
                ++total;
                string name = row.Name ?? "";
                bool nameMatch = query.Length == 0 ||
                                 name.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0;
                bool materialMatch = allMaterials ||
                                     string.Equals(row.Material ?? "", material, StringComparison.OrdinalIgnoreCase);
                bool visible = nameMatch && materialMatch;
                gridRow.Visible = visible;
                if (visible)
                {
                    ++shown;
                }
            }
            _surfaceCount.Text = shown + " of " + total + " shown";
        }

        private static string FindGameRoot()
        {
            DirectoryInfo directory = new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory);
            while (directory != null)
            {
                if (File.Exists(Path.Combine(directory.FullName, "DoorKickers2.exe")) ||
                    Directory.Exists(Path.Combine(directory.FullName, "data", "entities")) ||
                    Directory.Exists(Path.Combine(directory.FullName, "mods_upload")))
                {
                    return directory.FullName;
                }
                if (string.Equals(directory.Name, "steamapps", StringComparison.OrdinalIgnoreCase))
                {
                    string common = Path.Combine(directory.FullName, "common", "DoorKickers2");
                    if (Directory.Exists(common))
                    {
                        return common;
                    }
                }
                directory = directory.Parent;
            }
            return null;
        }

        private static string FindWorkshopRoot(string gameRoot)
        {
            if (string.IsNullOrEmpty(gameRoot))
            {
                return null;
            }
            DirectoryInfo directory = new DirectoryInfo(gameRoot);
            while (directory != null)
            {
                if (string.Equals(directory.Name, "steamapps", StringComparison.OrdinalIgnoreCase))
                {
                    string workshop = Path.Combine(directory.FullName, "workshop", "content", "1239080");
                    return Directory.Exists(workshop) ? workshop : null;
                }
                directory = directory.Parent;
            }
            return null;
        }

        private static void CollectEntityNames(string root, bool includeRoot, HashSet<string> names,
                                               HashSet<string> humanNames)
        {
            if (!Directory.Exists(root))
            {
                return;
            }
            List<string> directories = new List<string>();
            if (includeRoot)
            {
                directories.Add(root);
            }
            try
            {
                foreach (string directory in Directory.GetDirectories(root, "entities", SearchOption.AllDirectories))
                {
                    directories.Add(directory);
                }
            }
            catch (Exception)
            {
            }
            foreach (string directory in directories)
            {
                string[] files;
                try
                {
                    files = Directory.GetFiles(directory, "*.xml", SearchOption.TopDirectoryOnly);
                }
                catch (Exception)
                {
                    continue;
                }
                foreach (string file in files)
                {
                    string text;
                    try
                    {
                        text = File.ReadAllText(file);
                    }
                    catch (Exception)
                    {
                        continue;
                    }
                    foreach (Match match in Regex.Matches(text, "<Entity\\b([^>]*)>"))
                    {
                        string attributes = match.Groups[1].Value;
                        Match nameMatch = Regex.Match(attributes, "\\bname=\"([^\"]+)\"");
                        if (!nameMatch.Success)
                        {
                            continue;
                        }
                        string name = nameMatch.Groups[1].Value
                            .Replace("&amp;", "&").Replace("&quot;", "\"")
                            .Replace("&lt;", "<").Replace("&gt;", ">");
                        if (name.Trim().Length == 0)
                        {
                            continue;
                        }
                        names.Add(name);
                        if (Regex.IsMatch(attributes, "\\btype=\"Human\"", RegexOptions.IgnoreCase))
                        {
                            humanNames.Add(name);
                        }
                    }
                }
            }
        }

        private void LoadUnboundEntities()
        {
            string gameRoot = FindGameRoot();
            if (string.IsNullOrEmpty(gameRoot))
            {
                MessageBox.Show("Cannot find the DoorKickers2 game folder next to this editor or in the Steam library.",
                                "Load unbound entities", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            Cursor previous = Cursor.Current;
            Cursor.Current = Cursors.WaitCursor;
            SetStatus("Scanning entity templates ...");
            try
            {
                HashSet<string> existing = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach (SurfaceRow row in _surfaceRows)
                {
                    if (!string.IsNullOrEmpty(row.Name))
                    {
                        existing.Add(row.Name);
                    }
                }
                HashSet<string> names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                HashSet<string> humanNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                CollectEntityNames(Path.Combine(gameRoot, "data", "entities"), true, names, humanNames);
                CollectEntityNames(Path.Combine(gameRoot, "mods"), false, names, humanNames);
                string workshop = FindWorkshopRoot(gameRoot);
                if (!string.IsNullOrEmpty(workshop))
                {
                    CollectEntityNames(workshop, false, names, humanNames);
                }
                int autoHumans = 0;
                foreach (SurfaceRow row in _surfaceRows)
                {
                    if (string.Equals(row.Material, SurfaceRow.UnboundMaterial, StringComparison.OrdinalIgnoreCase) &&
                        row.Name != null && humanNames.Contains(row.Name))
                    {
                        row.Material = "human";
                        ++autoHumans;
                    }
                }
                List<string> unbound = new List<string>();
                foreach (string name in names)
                {
                    if (!existing.Contains(name))
                    {
                        unbound.Add(name);
                    }
                }
                unbound.Sort(StringComparer.OrdinalIgnoreCase);
                foreach (string name in unbound)
                {
                    SurfaceRow row = new SurfaceRow();
                    row.Name = name;
                    if (humanNames.Contains(name))
                    {
                        row.Material = "human";
                        ++autoHumans;
                    }
                    else
                    {
                        row.Material = SurfaceRow.UnboundMaterial;
                    }
                    _surfaceRows.Add(row);
                }
                PopulateSurfaceMaterials();
                ApplySurfaceFilter();
                SetStatus("Loaded " + unbound.Count.ToString() + " entities, " +
                          autoHumans.ToString() + " human auto-classified");
                if (unbound.Count == 0)
                {
                    MessageBox.Show("No unbound entities found.", "Load unbound entities", MessageBoxButtons.OK,
                                    MessageBoxIcon.Information);
                }
            }
            catch (Exception exception)
            {
                MessageBox.Show(exception.Message, "Load unbound entities", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
            finally
            {
                Cursor.Current = previous;
            }
        }

        private TabPage BuildAmmoPage()
        {
            TabPage page = new TabPage("Ammo mapping");

            TableLayoutPanel layout = new TableLayoutPanel();
            layout.Dock = DockStyle.Fill;
            layout.ColumnCount = 1;
            layout.RowCount = 3;
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 38));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 44));

            Panel filter = new Panel();
            filter.Dock = DockStyle.Fill;
            filter.Margin = new Padding(8, 4, 8, 0);

            Label nameLabel = new Label();
            nameLabel.Text = "Search name:";
            nameLabel.AutoSize = false;
            nameLabel.Left = 4;
            nameLabel.Top = 7;
            nameLabel.Width = 82;
            filter.Controls.Add(nameLabel);

            _ammoSearch.Left = 88;
            _ammoSearch.Top = 4;
            _ammoSearch.Width = 220;
            _ammoSearch.TextChanged += delegate { ApplyAmmoFilter(); };
            _ammoSearch.Margin = new Padding(3);
            filter.Controls.Add(_ammoSearch);

            Label categoryLabel = new Label();
            categoryLabel.Text = "Category:";
            categoryLabel.AutoSize = false;
            categoryLabel.Left = 326;
            categoryLabel.Top = 7;
            categoryLabel.Width = 64;
            filter.Controls.Add(categoryLabel);

            _ammoCategory.Left = 392;
            _ammoCategory.Top = 3;
            _ammoCategory.Width = 230;
            _ammoCategory.DropDownStyle = ComboBoxStyle.DropDownList;
            _ammoCategory.SelectedIndexChanged += delegate { ApplyAmmoFilter(); };
            filter.Controls.Add(_ammoCategory);

            Button clear = new Button();
            clear.Text = "Clear";
            clear.Left = 630;
            clear.Top = 3;
            clear.Width = 70;
            clear.Click += delegate
            {
                _ammoSearch.Text = "";
                if (_ammoCategory.Items.Count > 0)
                {
                    _ammoCategory.SelectedIndex = 0;
                }
                ApplyAmmoFilter();
            };
            filter.Controls.Add(clear);

            _ammoCount.AutoSize = false;
            _ammoCount.Left = 710;
            _ammoCount.Top = 7;
            _ammoCount.Width = 220;
            _ammoCount.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
            filter.Controls.Add(_ammoCount);
            filter.Resize += delegate { _ammoCount.Width = Math.Max(60, filter.ClientSize.Width - _ammoCount.Left - 8); };

            _ammoGrid.Dock = DockStyle.Fill;
            _ammoGrid.AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.Fill;
            _ammoGrid.AllowUserToAddRows = true;
            _ammoGrid.AllowUserToDeleteRows = true;
            _ammoGrid.RowHeadersWidth = 24;
            _ammoGrid.Margin = new Padding(8, 4, 8, 0);
            _ammoGrid.DataSource = _ammoRows;
            _ammoGrid.DataBindingComplete += delegate { ApplyAmmoFilter(); };
            _ammoGrid.RowsAdded += delegate { ApplyAmmoFilter(); };
            _ammoGrid.RowsRemoved += delegate { ApplyAmmoFilter(); };

            Label hint = new Label();
            hint.Dock = DockStyle.Fill;
            hint.Margin = new Padding(8, 0, 8, 0);
            hint.Text = "Match = a part of the ammo template name (for example 556); Caliber = a group on the first tab.\r\n" +
                        "The longest matching part wins; ammo that matches nothing uses the \"default\" group.";

            layout.Controls.Add(filter, 0, 0);
            layout.Controls.Add(_ammoGrid, 0, 1);
            layout.Controls.Add(hint, 0, 2);
            page.Controls.Add(layout);
            return page;
        }

        private void PopulateAmmoCategories()
        {
            string selected = _ammoCategory.SelectedItem as string;
            List<string> categories = new List<string>();
            foreach (AmmoRow row in _ammoRows)
            {
                if (row == null || string.IsNullOrEmpty(row.Caliber))
                {
                    continue;
                }
                if (!categories.Contains(row.Caliber))
                {
                    categories.Add(row.Caliber);
                }
            }
            categories.Sort(StringComparer.OrdinalIgnoreCase);
            _ammoCategory.BeginUpdate();
            _ammoCategory.Items.Clear();
            _ammoCategory.Items.Add("All categories");
            foreach (string category in categories)
            {
                _ammoCategory.Items.Add(category);
            }
            _ammoCategory.EndUpdate();
            int selectedIndex = selected == null ? -1 : _ammoCategory.FindStringExact(selected);
            _ammoCategory.SelectedIndex = selectedIndex >= 0 ? selectedIndex : 0;
        }

        private void ApplyAmmoFilter()
        {
            if (_ammoGrid == null || _ammoGrid.Rows == null)
            {
                return;
            }
            string query = _ammoSearch.Text.Trim();
            string category = _ammoCategory.SelectedItem as string;
            bool allCategories = string.IsNullOrEmpty(category) ||
                                 string.Equals(category, "All categories", StringComparison.OrdinalIgnoreCase);
            int shown = 0;
            int total = 0;
            // A bound row that is the current row cannot be hidden: end edit and clear the current cell first.
            if (_ammoGrid.IsCurrentCellInEditMode)
            {
                _ammoGrid.EndEdit();
            }
            _ammoGrid.CurrentCell = null;
            foreach (DataGridViewRow gridRow in _ammoGrid.Rows)
            {
                if (gridRow.IsNewRow)
                {
                    gridRow.Visible = true;
                    continue;
                }
                AmmoRow row = gridRow.DataBoundItem as AmmoRow;
                if (row == null)
                {
                    continue;
                }
                ++total;
                string match = row.Match ?? "";
                bool nameMatch = query.Length == 0 ||
                                 match.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0;
                bool categoryMatch = allCategories ||
                                     string.Equals(row.Caliber ?? "", category, StringComparison.OrdinalIgnoreCase);
                bool visible = nameMatch && categoryMatch;
                gridRow.Visible = visible;
                if (visible)
                {
                    ++shown;
                }
            }
            _ammoCount.Text = shown + " of " + total + " shown";
        }

        private TabPage BuildDamagePage()
        {
            TabPage page = new TabPage("Damage & general");
            TableLayoutPanel grid = new TableLayoutPanel();
            grid.Dock = DockStyle.Fill;
            grid.AutoScroll = true;
            grid.Padding = new Padding(16, 16, 16, 8);
            grid.ColumnCount = 4;
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 35));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 15));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 35));
            grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 15));

            _enabled.Text = "Wall penetration enabled";
            _debug.Text = "Write penetration details to dk2ml.log";
            _maxObstacles.Minimum = 1; _maxObstacles.Maximum = 8;

            _humanMode.Minimum = 0;
            _humanMode.Maximum = 2;
            _friendlyFire.Text = "Friendly fire hits teammates";
            _effects.Text = "Penetration spark and dust effects";
            _breakWalls.Text = "Wall breaching enabled";
            _wallBreachArea.Text = "Enable wall breaching (area mode)";
            _wallBreachRegionCm.Minimum = 5;
            _wallBreachRegionCm.Maximum = 500;
            _wallBreachRadiusCm.Minimum = 5;
            _wallBreachRadiusCm.Maximum = 500;
            _wallBreakRadiusCm.Minimum = 5;
            _wallBreakRadiusCm.Maximum = 500;
            _breakWalls.CheckedChanged += delegate
            {
                _wallBreachArea.Enabled = _breakWalls.Checked;
                _wallBreachRegionCm.Enabled = _breakWalls.Checked && _wallBreachArea.Checked;
                _wallBreachRadiusCm.Enabled = _breakWalls.Checked && _wallBreachArea.Checked;
                _wallBreakRadiusCm.Enabled = _breakWalls.Checked;
            };
            _wallBreachArea.CheckedChanged += delegate
            {
                _wallBreachRegionCm.Enabled = _breakWalls.Checked && _wallBreachArea.Checked;
                _wallBreachRadiusCm.Enabled = _breakWalls.Checked && _wallBreachArea.Checked;
            };

            AddHeaderRow(grid, "General");
            AddPairRow(grid, "Enabled", _enabled, "Debug log", _debug);
            AddPairRow(grid, "Default maximum obstacles", _maxObstacles,
                       "Human pass-through (0 off / 1 flag / 2 per body)", _humanMode);
            AddPairRow(grid, "Friendly fire", _friendlyFire, "Effects", _effects);
            AddHeaderRow(grid, "Wall breaching");
            AddPairRow(grid, "Enabled (break_walls)", _breakWalls, "Area-based hits", _wallBreachArea);
            AddPairRow(grid, "Region tolerance (cm)", _wallBreachRegionCm, "Blast radius (cm)", _wallBreachRadiusCm);
            AddPairRow(grid, "Native hole radius (cm)", _wallBreakRadiusCm, "", null);
            AddHeaderRow(grid, "Damage kept");
            AddPairRow(grid, "wall (%)", _attenWall, "wood (%)", _attenWood);
            AddPairRow(grid, "metal (%)", _attenMetal, "fence (%)", _attenFence);
            AddPairRow(grid, "thick metal (%)", _attenThickMetal, "armor steel (%)", _attenArmorSteel);
            AddPairRow(grid, "human (%)", _attenHuman, "plastic (%)", _attenPlastic);
            AddPairRow(grid, "soil (%)", _attenSoil, "glass (%)", _attenGlass);
            AddHeaderRow(grid, "Penetration attenuation");
            AddPairRow(grid, "wall (%)", _penAttenWall, "wood (%)", _penAttenWood);
            AddPairRow(grid, "metal (%)", _penAttenMetal, "fence (%)", _penAttenFence);
            AddPairRow(grid, "thick metal (%)", _penAttenThickMetal, "armor steel (%)", _penAttenArmorSteel);
            AddPairRow(grid, "human (%)", _penAttenHuman, "plastic (%)", _penAttenPlastic);
            AddPairRow(grid, "soil (%)", _penAttenSoil, "glass (%)", _penAttenGlass);
            AddHeaderRow(grid, "Armor & shield AP retention");
            AddPairRow(grid, "body armor / helmet (%)", _armorApRetention, "shield (%)", _shieldApRetention);
            // Keep a filler row at the bottom; TableLayoutPanel otherwise stretches the last real row and moves
            // its centred label far below its numeric field.
            grid.RowCount = grid.RowStyles.Count + 1;
            grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));

            Label hint = new Label();
            hint.AutoSize = false;
            hint.Dock = DockStyle.Fill;
            hint.Padding = new Padding(16, 0, 16, 4);
            hint.Text = "Damage kept / Penetration kept: comma-separated percentages by crossed layer.\r\n" +
                        "Example 75,55,35: first layer keeps 75%, second 55%, third 35%; the last value repeats.\r\n" +
                        "Values are percentages kept; enter up to 8 values per material.\r\n" +
                        "Armor / shield AP retention: AP kept after penetrating body armor/helmet or a shield (100 = no loss).";
            TableLayoutPanel outer = new TableLayoutPanel();
            outer.Dock = DockStyle.Fill;
            outer.ColumnCount = 1;
            outer.RowCount = 2;
            outer.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            outer.RowStyles.Add(new RowStyle(SizeType.Absolute, 96));
            outer.Controls.Add(grid, 0, 0);
            outer.Controls.Add(hint, 0, 1);
            page.Controls.Add(outer);
            return page;
        }

        private static void AddHeaderRow(TableLayoutPanel grid, string text)
        {
            int row = grid.RowCount;
            grid.RowCount = row + 1;
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
            Label label = new Label();
            label.Text = text;
            label.AutoSize = false;
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.MiddleLeft;
            label.Font = new Font(label.Font, FontStyle.Bold);
            grid.Controls.Add(label, 0, row);
            grid.SetColumnSpan(label, 4);
        }

        private static void AddPairRow(TableLayoutPanel grid, string leftText, Control leftControl,
                                       string rightText, Control rightControl)
        {
            int row = grid.RowCount;
            grid.RowCount = row + 1;
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
            AddPairCell(grid, leftText, leftControl, 0, row);
            AddPairCell(grid, rightText, rightControl, 2, row);
        }

        private static void AddPairCell(TableLayoutPanel grid, string text, Control control, int column, int row)
        {
            Label label = new Label();
            label.Text = text;
            label.AutoSize = false;
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.MiddleLeft;
            grid.Controls.Add(label, column, row);
            if (control != null)
            {
                control.Dock = DockStyle.Fill;
                control.Margin = new Padding(3);
                grid.Controls.Add(control, column + 1, row);
            }
        }

        private static void AddRow(TableLayoutPanel grid, string text, Control control, bool header)
        {
            int row = grid.RowCount;
            grid.RowCount = row + 1;
            grid.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
            Label label = new Label();
            label.Text = text;
            label.AutoSize = false;
            label.Dock = DockStyle.Fill;
            label.TextAlign = ContentAlignment.MiddleLeft;
            if (header)
            {
                label.Font = new Font(label.Font, FontStyle.Bold);
            }
            grid.Controls.Add(label, 0, row);
            if (control != null)
            {
                control.Dock = DockStyle.Left;
                control.Width = 140;
                grid.Controls.Add(control, 1, row);
            }
        }

        private static void SetListField(TextBox box, string raw, int first)
        {
            box.Text = string.IsNullOrEmpty(raw) ? first.ToString() : raw;
        }

        private static void ReadListField(TextBox box, out string raw, out int first)
        {
            raw = box.Text.Trim();
            first = 0;
            if (raw.Length > 0)
            {
                int.TryParse(raw.Split(',')[0].Trim(), out first);
            }
        }

        private TabPage BuildHelpPage()
        {
            TabPage page = new TabPage("Help");
            TextBox box = new TextBox();
            box.Multiline = true;
            box.ReadOnly = true;
            box.ScrollBars = ScrollBars.Vertical;
            box.Dock = DockStyle.Fill;
            box.Text = HelpText;
            box.Font = new Font("Consolas", 9.5F);
            page.Controls.Add(box);
            return page;
        }

        private void RestoreDefaults()
        {
            string defaults = Path.Combine(Path.GetDirectoryName(Application.ExecutablePath) ?? "", "defaults", "penetration.ini");
            if (!File.Exists(defaults))
            {
                MessageBox.Show("Default penetration.ini was not found next to the editor.", "Restore defaults");
                return;
            }
            if (MessageBox.Show(this, "Back up the current settings and restore the shipped defaults?", "Restore defaults",
                                MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
            {
                return;
            }
            try
            {
                string directory = Path.GetDirectoryName(_path) ?? ".";
                string backupDir = Path.Combine(directory, "backups");
                Directory.CreateDirectory(backupDir);
                string backup = Path.Combine(backupDir, "penetration-" + DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".ini");
                if (File.Exists(_path))
                {
                    File.Copy(_path, backup, true);
                }
                File.Copy(defaults, _path, true);
                Reload();
                SetStatus("Restored defaults; previous settings backed up to " + backupDir);
            }
            catch (Exception exception)
            {
                MessageBox.Show(exception.Message, "Could not restore defaults");
            }
        }

        private void OpenAnother()
        {
            using (OpenFileDialog dialog = new OpenFileDialog())
            {
                dialog.Filter = "Settings (penetration.ini)|penetration.ini|All files (*.*)|*.*";
                dialog.Title = "Open penetration.ini";
                if (Directory.Exists(Path.GetDirectoryName(_path)))
                {
                    dialog.InitialDirectory = Path.GetDirectoryName(_path);
                }
                if (dialog.ShowDialog(this) == DialogResult.OK)
                {
                    _path = dialog.FileName;
                    Reload();
                }
            }
        }

        private void Reload()
        {
            try
            {
                _model = Model.Load(_path);
            }
            catch (Exception exception)
            {
                MessageBox.Show(exception.Message, "Could not read the settings file");
                _model = new Model();
            }

            _loading = true;
            _pathLabel.Text = _path + (File.Exists(_path) ? "" : "   (not created yet: Save writes it)");
            _enabled.Checked = _model.Enabled;
            _debug.Checked = _model.Debug;
            _breakWalls.Checked = _model.BreakWalls;
            _wallBreachArea.Checked = _model.WallBreachArea;
            _wallBreachRegionCm.Value = Clamp(_model.WallBreachRegionCm, 5, 500);
            _wallBreachRadiusCm.Value = Clamp(_model.WallBreachRadiusCm, 5, 500);
            _wallBreakRadiusCm.Value = Clamp(_model.WallBreakRadiusCm, 5, 500);
            _wallBreachArea.Enabled = _model.BreakWalls;
            _wallBreachRegionCm.Enabled = _model.BreakWalls && _model.WallBreachArea;
            _wallBreachRadiusCm.Enabled = _model.BreakWalls && _model.WallBreachArea;
            _wallBreakRadiusCm.Enabled = _model.BreakWalls;
            _maxObstacles.Value = Clamp(_model.MaxObstacles, 1, 8);
            _humanMode.Value = Clamp(_model.HumanMode, 0, 2);
            _friendlyFire.Checked = _model.FriendlyFire;
            _effects.Checked = _model.Effects;
            SetListField(_attenWall, _model.AttenWallRaw, _model.AttenWall);
            SetListField(_attenWood, _model.AttenWoodRaw, _model.AttenWood);
            SetListField(_attenMetal, _model.AttenMetalRaw, _model.AttenMetal);
            SetListField(_attenFence, _model.AttenFenceRaw, _model.AttenFence);
            SetListField(_attenThickMetal, _model.AttenThickMetalRaw, _model.AttenThickMetal);
            SetListField(_attenArmorSteel, _model.AttenArmorSteelRaw, _model.AttenArmorSteel);
            SetListField(_attenHuman, _model.AttenHumanRaw, _model.AttenHuman);
            SetListField(_attenPlastic, _model.AttenPlasticRaw, _model.AttenPlastic);
            SetListField(_attenSoil, _model.AttenSoilRaw, _model.AttenSoil);
            SetListField(_attenGlass, _model.AttenGlassRaw, _model.AttenGlass);
            SetListField(_penAttenWall, _model.PenAttenWallRaw, _model.PenAttenWall);
            SetListField(_penAttenWood, _model.PenAttenWoodRaw, _model.PenAttenWood);
            SetListField(_penAttenMetal, _model.PenAttenMetalRaw, _model.PenAttenMetal);
            SetListField(_penAttenFence, _model.PenAttenFenceRaw, _model.PenAttenFence);
            SetListField(_penAttenThickMetal, _model.PenAttenThickMetalRaw, _model.PenAttenThickMetal);
            SetListField(_penAttenArmorSteel, _model.PenAttenArmorSteelRaw, _model.PenAttenArmorSteel);
            SetListField(_penAttenHuman, _model.PenAttenHumanRaw, _model.PenAttenHuman);
            SetListField(_penAttenPlastic, _model.PenAttenPlasticRaw, _model.PenAttenPlastic);
            SetListField(_penAttenSoil, _model.PenAttenSoilRaw, _model.PenAttenSoil);
            SetListField(_penAttenGlass, _model.PenAttenGlassRaw, _model.PenAttenGlass);
            _armorApRetention.Text = _model.ArmorApRetention;
            _shieldApRetention.Text = _model.ShieldApRetention;

            _caliberList.Items.Clear();
            foreach (CaliberRow row in _model.Calibers)
            {
                _caliberList.Items.Add(row);
            }
            if (_caliberList.Items.Count > 0)
            {
                _caliberList.SelectedIndex = 0;
            }

            _surfaceRows.Clear();
            foreach (SurfaceRow row in _model.Surfaces)
            {
                _surfaceRows.Add(row);
            }
            PopulateSurfaceMaterials();
            ApplySurfaceFilter();
            _ammoRows.Clear();
            foreach (AmmoRow row in _model.Ammo)
            {
                _ammoRows.Add(row);
            }
            PopulateAmmoCategories();
            ApplyAmmoFilter();
            _loading = false;
            LoadCaliberFields();
            SetStatus("Loaded " + _path);
        }

        private static decimal Clamp(int value, int low, int high)
        {
            if (value < low)
            {
                return low;
            }
            if (value > high)
            {
                return high;
            }
            return value;
        }

        private void LoadCaliberFields()
        {
            CaliberRow row = _caliberList.SelectedItem as CaliberRow;
            bool has = row != null;
            _caliberName.Enabled = has;
            _wallChances.Enabled = has;
            _woodChances.Enabled = has;
            _metalChances.Enabled = has;
            _fenceChances.Enabled = has;
            _thickMetalChances.Enabled = has;
            _armorSteelChances.Enabled = has;
            _plasticChances.Enabled = has;
            _soilChances.Enabled = has;
            _glassChances.Enabled = has;
            _wallBreak.Enabled = has;
            _breakShots.Enabled = has;
            _humanChances.Enabled = has;
            _limit.Enabled = has;
            _armorAp.Enabled = has;
            _ricochetScale.Enabled = has;
            _caliberEnabled.Enabled = has;
            if (!has)
            {
                return;
            }
            bool previous = _loading;
            _loading = true;
            _caliberName.Text = row.Name;
            _wallChances.Text = row.Wall;
            _woodChances.Text = row.Wood;
            _metalChances.Text = row.Metal;
            _fenceChances.Text = row.Fence;
            _thickMetalChances.Text = row.ThickMetal;
            _armorSteelChances.Text = row.ArmorSteel;
            _plasticChances.Text = row.Plastic;
            _soilChances.Text = row.Soil;
            _glassChances.Text = row.Glass;
            _wallBreak.Text = row.WallBreak;
            _breakShots.Text = row.BreakShots;
            _humanChances.Text = row.Human;
            _limit.Value = Clamp(row.Limit, 1, 8);
            _armorAp.Text = row.ArmorAp;
            _ricochetScale.Text = row.RicochetScale;
            _caliberEnabled.Checked = row.Enabled;
            _loading = previous;
        }

        private void PushCaliberFields()
        {
            if (_loading)
            {
                return;
            }
            CaliberRow row = _caliberList.SelectedItem as CaliberRow;
            if (row == null)
            {
                return;
            }
            row.Name = _caliberName.Text;
            row.Wall = _wallChances.Text;
            row.Wood = _woodChances.Text;
            row.Metal = _metalChances.Text;
            row.Fence = _fenceChances.Text;
            row.ThickMetal = _thickMetalChances.Text;
            row.ArmorSteel = _armorSteelChances.Text;
            row.Plastic = _plasticChances.Text;
            row.Soil = _soilChances.Text;
            row.Glass = _glassChances.Text;
            row.WallBreak = _wallBreak.Text;
            row.BreakShots = _breakShots.Text;
            row.Human = _humanChances.Text;
            row.Limit = (int)_limit.Value;
            row.ArmorAp = _armorAp.Text;
            row.RicochetScale = _ricochetScale.Text;
            row.Enabled = _caliberEnabled.Checked;
            // Keep the list entry in step with a renamed group.
            int index = _caliberList.SelectedIndex;
            if (index >= 0)
            {
                _loading = true;
                _caliberList.Items[index] = row;
                _caliberList.SelectedIndex = index;
                _loading = false;
            }
        }

        private sealed class PythonCommand
        {
            public string FileName;
            public string Prefix;
        }

        private void ScanMissingAmmo()
        {
            if (!SaveFile())
            {
                return;
            }

            string exeDir = Path.GetDirectoryName(Application.ExecutablePath);
            string script = Path.Combine(Path.Combine(exeDir, "tools"), "classify_ammo.py");
            if (!File.Exists(script))
            {
                MessageBox.Show("Cannot find tools\\classify_ammo.py next to FHB_WallPen_Editor.exe.",
                                "Scan ammo", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            PythonCommand python = FindPython();
            if (python == null)
            {
                MessageBox.Show("Python 3 was not found on PATH.\r\n\r\n" +
                                "Install Python 3 and tick \"Add Python to PATH\", then reopen the editor.\r\n" +
                                "The same scanner is tools\\classify_ammo.py.",
                                "Scan ammo", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            string game = Path.GetFullPath(Path.Combine(exeDir, "..", ".."));
            bool hasGame = Directory.Exists(Path.Combine(Path.Combine(game, "data"), "equipment"));
            string arguments = python.Prefix + Quote(script) + " --apply --config " + Quote(_path);
            if (hasGame)
            {
                arguments += " --game " + Quote(game);
            }

            Cursor previousCursor = Cursor;
            Cursor = Cursors.WaitCursor;
            SetStatus("Scanning game and Workshop ammo ...");
            try
            {
                ProcessStartInfo info = new ProcessStartInfo();
                info.FileName = python.FileName;
                info.Arguments = arguments;
                info.UseShellExecute = false;
                info.CreateNoWindow = true;
                info.RedirectStandardOutput = true;
                info.RedirectStandardError = true;
                info.WorkingDirectory = exeDir;

                string output;
                string error;
                int exitCode;
                using (Process process = Process.Start(info))
                {
                    output = process.StandardOutput.ReadToEnd();
                    error = process.StandardError.ReadToEnd();
                    process.WaitForExit();
                    exitCode = process.ExitCode;
                }

                if (exitCode != 0)
                {
                    MessageBox.Show("Scan failed (exit " + exitCode + "):\r\n\r\n" +
                                    (string.IsNullOrEmpty(error) ? output : error),
                                    "Scan ammo", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    return;
                }

                Reload();
                string missing = FindLine(output, "missing ammo:");
                string groups = FindLine(output, "new caliber groups:");
                string newGroups = FindLine(output, "new groups:");
                string wrote = FindLine(output, "wrote ");
                string summary;
                if (missing != null && missing.EndsWith(": 0", StringComparison.Ordinal))
                {
                    summary = "No missing ammunition. The config already covers the scanned game and Workshop mods.";
                }
                else
                {
                    summary = "Scan complete.\r\n\r\n" +
                              (missing ?? "") + "\r\n" +
                              (groups ?? "") + "\r\n" +
                              (newGroups ?? "") + "\r\n" +
                              (wrote ?? "") + "\r\n\r\n" +
                              "Saved " + _path + ".\r\nFully quit and relaunch the game.";
                }
                SetStatus("Ammo scan complete");
                MessageBox.Show(summary, "Scan ammo", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception exception)
            {
                MessageBox.Show(exception.Message, "Scan ammo", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
            finally
            {
                Cursor = previousCursor;
            }
        }

        private static string FindLine(string text, string prefix)
        {
            if (string.IsNullOrEmpty(text))
            {
                return null;
            }
            string[] lines = text.Split('\n');
            foreach (string line in lines)
            {
                string trimmed = line.Trim();
                if (trimmed.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
                {
                    return trimmed;
                }
            }
            return null;
        }

        private static string Quote(string value)
        {
            return "\"" + (value ?? "").Replace("\"", "\\\"") + "\"";
        }

        private static PythonCommand FindPython()
        {
            PythonCommand command = TryPython("python.exe", "");
            if (command != null)
            {
                return command;
            }
            return TryPython("py.exe", "-3 ");
        }

        private static PythonCommand TryPython(string fileName, string prefix)
        {
            try
            {
                ProcessStartInfo info = new ProcessStartInfo(fileName, prefix + "--version");
                info.UseShellExecute = false;
                info.CreateNoWindow = true;
                info.RedirectStandardOutput = true;
                info.RedirectStandardError = true;
                using (Process process = Process.Start(info))
                {
                    string output = process.StandardOutput.ReadToEnd();
                    string error = process.StandardError.ReadToEnd();
                    if (!process.WaitForExit(3000))
                    {
                        try
                        {
                            process.Kill();
                        }
                        catch
                        {
                        }
                        return null;
                    }
                    string version = output + "\n" + error;
                    if (version.IndexOf("Python 3.", StringComparison.Ordinal) >= 0)
                    {
                        PythonCommand command = new PythonCommand();
                        command.FileName = fileName;
                        command.Prefix = prefix;
                        return command;
                    }
                }
            }
            catch
            {
            }
            return null;
        }

        private bool SaveFile()
        {
            _model.Enabled = _enabled.Checked;
            _model.Debug = _debug.Checked;
            _model.MaxObstacles = (int)_maxObstacles.Value;
            _model.HumanMode = (int)_humanMode.Value;
            _model.FriendlyFire = _friendlyFire.Checked;
            _model.Effects = _effects.Checked;
            _model.BreakWalls = _breakWalls.Checked;
            _model.WallBreachArea = _wallBreachArea.Checked;
            _model.WallBreachRegionCm = (int)_wallBreachRegionCm.Value;
            _model.WallBreachRadiusCm = (int)_wallBreachRadiusCm.Value;
            _model.WallBreakRadiusCm = (int)_wallBreakRadiusCm.Value;
            ReadListField(_attenWall, out _model.AttenWallRaw, out _model.AttenWall);
            ReadListField(_attenWood, out _model.AttenWoodRaw, out _model.AttenWood);
            ReadListField(_attenMetal, out _model.AttenMetalRaw, out _model.AttenMetal);
            ReadListField(_attenFence, out _model.AttenFenceRaw, out _model.AttenFence);
            ReadListField(_attenThickMetal, out _model.AttenThickMetalRaw, out _model.AttenThickMetal);
            ReadListField(_attenArmorSteel, out _model.AttenArmorSteelRaw, out _model.AttenArmorSteel);
            ReadListField(_attenHuman, out _model.AttenHumanRaw, out _model.AttenHuman);
            ReadListField(_attenPlastic, out _model.AttenPlasticRaw, out _model.AttenPlastic);
            ReadListField(_attenSoil, out _model.AttenSoilRaw, out _model.AttenSoil);
            ReadListField(_attenGlass, out _model.AttenGlassRaw, out _model.AttenGlass);
            ReadListField(_penAttenWall, out _model.PenAttenWallRaw, out _model.PenAttenWall);
            ReadListField(_penAttenWood, out _model.PenAttenWoodRaw, out _model.PenAttenWood);
            ReadListField(_penAttenMetal, out _model.PenAttenMetalRaw, out _model.PenAttenMetal);
            ReadListField(_penAttenFence, out _model.PenAttenFenceRaw, out _model.PenAttenFence);
            ReadListField(_penAttenThickMetal, out _model.PenAttenThickMetalRaw, out _model.PenAttenThickMetal);
            ReadListField(_penAttenArmorSteel, out _model.PenAttenArmorSteelRaw, out _model.PenAttenArmorSteel);
            ReadListField(_penAttenHuman, out _model.PenAttenHumanRaw, out _model.PenAttenHuman);
            ReadListField(_penAttenPlastic, out _model.PenAttenPlasticRaw, out _model.PenAttenPlastic);
            ReadListField(_penAttenSoil, out _model.PenAttenSoilRaw, out _model.PenAttenSoil);
            ReadListField(_penAttenGlass, out _model.PenAttenGlassRaw, out _model.PenAttenGlass);
            _model.ArmorApRetention = _armorApRetention.Text.Trim();
            _model.ShieldApRetention = _shieldApRetention.Text.Trim();
            _model.Surfaces = new List<SurfaceRow>(_surfaceRows);
            _model.Ammo = new List<AmmoRow>(_ammoRows);

            List<string> errors = new List<string>();
            if (!_model.Validate(errors))
            {
                MessageBox.Show(string.Join(Environment.NewLine, errors.ToArray()), "Fix these first", MessageBoxButtons.OK,
                                MessageBoxIcon.Warning);
                return false;
            }
            try
            {
                string directory = Path.GetDirectoryName(_path);
                if (!string.IsNullOrEmpty(directory) && !Directory.Exists(directory))
                {
                    Directory.CreateDirectory(directory);
                }
                _model.Save(_path);
                SetStatus("Saved " + _path + " - fully quit and relaunch the game");
                return true;
            }
            catch (Exception exception)
            {
                MessageBox.Show(exception.Message, "Could not save");
                return false;
            }
        }
    }

    internal static class Program
    {
        // --selftest <file>: load, validate, write a copy, load it back and validate again. Exit code 0 means the file
        // round-trips, which is all a machine without a desktop can check.
        private static int SelfTest(string file)
        {
            try
            {
                if (string.IsNullOrEmpty(file))
                {
                    file = EditorForm.ResolvePath(null, null);
                }
                Model model = Model.Load(file);
                if (model.Surfaces.Count == 0 && model.Ammo.Count == 0)
                {
                    File.WriteAllText(Path.Combine(Path.GetTempPath(), "wallpen_selftest_errors.txt"),
                                      "no data loaded from: " + file);
                    return 7;
                }
                List<string> errors = new List<string>();
                if (!model.Validate(errors))
                {
                    File.WriteAllLines(Path.Combine(Path.GetTempPath(), "wallpen_selftest_errors.txt"), errors.ToArray());
                    return 2;
                }
                string copy = Path.Combine(Path.GetTempPath(), "wallpen_selftest.ini");
                model.Save(copy);
                Model again = Model.Load(copy);
                List<string> errorsAgain = new List<string>();
                if (!again.Validate(errorsAgain))
                {
                    File.WriteAllLines(Path.Combine(Path.GetTempPath(), "wallpen_selftest_errors.txt"), errorsAgain.ToArray());
                    return 3;
                }
                if (again.Calibers.Count != model.Calibers.Count)
                {
                    return 4;
                }
                if (again.Surfaces.Count != model.Surfaces.Count)
                {
                    return 5;
                }
                if (again.Ammo.Count != model.Ammo.Count)
                {
                    return 6;
                }
                return 0;
            }
            catch (Exception exception)
            {
                File.WriteAllText(Path.Combine(Path.GetTempPath(), "wallpen_selftest_errors.txt"),
                                  exception.ToString());
                return 1;
            }
        }

        [STAThread]
        private static void Main(string[] args)
        {
            string settings = null;
            string file = null;
            for (int i = 0; i + 1 < args.Length; ++i)
            {
                if (string.Equals(args[i], "--settings", StringComparison.OrdinalIgnoreCase))
                {
                    settings = args[++i];
                }
                else if (string.Equals(args[i], "--file", StringComparison.OrdinalIgnoreCase))
                {
                    file = args[++i];
                }
            }
            if (args.Length > 0 && string.Equals(args[0], "--selftest", StringComparison.OrdinalIgnoreCase))
            {
                Environment.Exit(SelfTest(args.Length > 1 ? args[1] : null));
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new EditorForm(settings, file));
        }
    }
}
