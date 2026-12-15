#pragma once
// MW2's Create-a-Class screen, the host's half: the class's slots and MW2's popups on them, as MW2's menus go.
// A slot opens its choices; a gun is picked by its group first (Assault Rifles, SMGs, ...), and picking a gun
// goes on to its attachments, the first and then the second (MW2's Bling, which CODV always grants). The class
// itself is the INI's values (main.cpp applies and saves what changed); the runtime draws the screen in MW2's
// look (cv_mw2_class_screen, CvClassScreen mirrors this). Pure: tested in tests/host_tests.cpp.
#include "perk_rules.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <vector>

namespace cac {

// The left list's rows (CvClassScreen::slot).
enum Slot : int {
    kPrimary = 0, kSecondary, kEquipment, kSpecial, kPerk1, kPerk2, kPerk3, kDeathstreak, kSniper, kLauncher,
    kFaction, // the soldier's faction (MW2's body by the class's guns: skins.rs)
    kSlots
};
// The rows top to bottom: MW2's, with CODV's keys 3 and 5 (the sniper rifle, the launcher) under the secondary.
constexpr Slot kRowOrder[kSlots] = {kPrimary, kSecondary, kSniper, kLauncher, kEquipment, kSpecial, kPerk1, kPerk2, kPerk3, kDeathstreak, kFaction};
// MW2's weapon groups for keys 3 and 5 (CvClassGroup): the sniper rifles, the launchers.
constexpr int kSniperGroup = 4, kLauncherGroup = 9;

// MW2's custom classes (Custom Class 1..5).
constexpr int kClasses = 5;

// The popups (CV_CLASS_POPUP_*).
enum Popup : std::uint32_t { kNone = 0, kGroups, kWeapons, kAttachments, kEquipmentList, kSpecials, kPerks, kCamo, kDeathstreaks, kFactions };

// MW2's factions (CV_OPT_SOLDIER_FACTION): Task Force 141, Rangers, SEALs, Militia, OpFor, Spetsnaz.
constexpr int kFactionCount = 6;

// MW2's camouflages (CV_OPT_CAMO: 1..kCamos; 0 none), in its popup's order (popup_cac_primary_camo): none,
// desert, arctic, woodland, digital, urban, blue tiger, red tiger, fall.
constexpr int kCamos = 8;
constexpr int kCamoOrder[] = {0, 2, 3, 1, 4, 5, 7, 6, 8};

// A choice the class cannot take as it stands (CV_CLASS_ITEM_DIM).
constexpr std::uint32_t kDim = 1;

// MW2's weapon groups (CvClassGroup): the primaries' and the secondaries', in MW2's order.
constexpr int kPrimaryGroups[] = {1, 2, 3, 4, 5};
constexpr int kSecondaryGroups[] = {6, 7, 8, 9};

// The class, as the options take it: guns by menu index (-1 none), attachments 0 none / 1.., the lethal,
// the special grenade (0 none), the perks (0 none).
struct Class {
    int primary = -1, secondary = -1;
    int sniper = -1, launcher = -1; // keys 3 and 5 (-1: the runtime's own)
    int attach[6] = {0, 0, 0, 0, 0, 0}; // two each: the primary's, the secondary's, key 3's sniper rifle's
    int camo = 0;       // the primary's
    int sniperCamo = 0; // key 3's
    int lethal = 0, tactical = 0;
    int perks[3] = {0, 0, 0};
    int deathstreak = 0; // deathstreak_rules.h's picks (0 none)
    int faction = 0;     // the soldier's faction (kFactionCount)
    bool operator==(const Class&) const = default;
};

// What a class can be made of.
struct Catalog {
    // Per menu gun: cv_mw2_gun_group's answer (its group in the low byte, 0 none; its place there next).
    std::vector<std::uint32_t> gunGroups;
    // The attachments menu gun `gun` takes (bit v for value v), cv_mw2_gun_attachments' answer.
    std::function<std::uint32_t(int)> takes;
    // The camouflages menu gun `gun` has (bit N for camouflage N), cv_mw2_gun_camos' answer.
    std::function<std::uint32_t(int)> camos;
    // The choices of the equipment, special grenade and perk popups, as their values in MW2's order.
    std::vector<int> lethals, specials;
    std::vector<int> perks[3];
    // The deathstreak popup's choices (0 none first).
    std::vector<int> deathstreaks;
    // The attachments' values run 1..attachments.
    int attachments = 0;

    int GroupOf(int gun) const {
        return gun >= 0 && gun < static_cast<int>(gunGroups.size()) ? static_cast<int>(gunGroups[static_cast<std::size_t>(gun)] & 0xff) : 0;
    }
    // Any group at all (none: an import from before MW2's Create-a-Class catalogue).
    bool Grouped() const {
        return std::any_of(gunGroups.begin(), gunGroups.end(), [](std::uint32_t g) { return (g & 0xff) != 0; });
    }
    // The guns of group `group` in MW2's order.
    std::vector<int> Guns(int group) const {
        std::vector<int> out;
        for (int i = 0; i < static_cast<int>(gunGroups.size()); ++i)
            if (group != 0 && GroupOf(i) == group) out.push_back(i);
        std::stable_sort(out.begin(), out.end(), [this](int a, int b) {
            return (gunGroups[static_cast<std::size_t>(a)] >> 8) < (gunGroups[static_cast<std::size_t>(b)] >> 8);
        });
        return out;
    }
    // The groups of the primary (false) or the secondary (true) that hold a gun.
    std::vector<int> Groups(bool secondary) const {
        std::vector<int> out;
        const auto add = [&](const int* from, const int* to) {
            for (const int* g = from; g != to; ++g)
                if (!Guns(*g).empty()) out.push_back(*g);
        };
        if (secondary)
            add(std::begin(kSecondaryGroups), std::end(kSecondaryGroups));
        else
            add(std::begin(kPrimaryGroups), std::end(kPrimaryGroups));
        return out;
    }
    std::uint32_t Takes(int gun) const { return gun >= 0 && takes ? takes(gun) : 0; }
    // "None" and the camouflages `gun` has, in MW2's order (just "none": the gun has none).
    std::vector<int> Camos(int gun) const {
        const std::uint32_t has = gun >= 0 && camos ? camos(gun) : 0;
        std::vector<int> out;
        for (int c : kCamoOrder)
            if (c == 0 || (has >> c & 1u) != 0) out.push_back(c);
        return out;
    }
};

// One popup open: its kind, its argument (CvClassScreen::popup_arg), its choices and the cursor.
struct Level {
    Popup kind = kNone;
    std::uint32_t arg = 0;
    std::vector<int> items;
    std::vector<std::uint32_t> flags;
    int cursor = 0;
};

enum class Key { Up, Down, Accept, Back };

// The screen: first MW2's list of the five custom classes (`cls` under the cursor), then the class picked
// (`picked`, for the caller to equip) with the slot under the cursor and the popups open on it (innermost
// last). Back goes a popup back, then to the list, then out.
struct Screen {
    bool list = true;
    int cls = 0;
    int picked = -1;
    int slot = kPrimary;
    std::vector<Level> stack;

    const Level* Top() const { return stack.empty() ? nullptr : &stack.back(); }

    // One key. Changes `c` as MW2's menus do; false when Back leaves the screen (close it).
    bool Press(Key key, Class& c, const Catalog& cat) {
        if (list) {
            if (key == Key::Back) return false;
            if (key == Key::Accept) {
                list = false;
                picked = cls;
                slot = kPrimary;
                stack.clear();
            } else {
                cls = (cls + (key == Key::Up ? -1 : 1) + kClasses) % kClasses;
            }
            return true;
        }
        if (key == Key::Back) {
            if (stack.empty())
                list = true;
            else
                stack.pop_back();
            return true;
        }
        if (key == Key::Up || key == Key::Down) {
            const int dir = key == Key::Up ? -1 : 1;
            if (stack.empty()) {
                int row = 0;
                while (row < kSlots && kRowOrder[row] != slot) ++row;
                slot = kRowOrder[(row + dir + kSlots) % kSlots];
            } else {
                Level& l = stack.back();
                const int n = static_cast<int>(l.items.size());
                if (n > 0) l.cursor = (l.cursor + dir + n) % n;
            }
            return true;
        }
        if (stack.empty()) {
            Open(c, cat);
            return true;
        }
        Level& l = stack.back();
        if (l.items.empty()) return true;
        const int v = l.items[static_cast<std::size_t>(std::clamp(l.cursor, 0, static_cast<int>(l.items.size()) - 1))];
        switch (l.kind) {
        case kGroups: {
            const std::vector<int> guns = cat.Guns(v);
            if (guns.size() == 1) {
                PickGun(guns[0], c, cat); // a group of one (the Riot Shield) is its gun
            } else {
                const int gun = slot == kSecondary ? c.secondary : c.primary;
                Push(kWeapons, static_cast<std::uint32_t>(v), guns, gun);
            }
            break;
        }
        case kWeapons: PickGun(v, c, cat); break;
        case kAttachments: {
            const int which = static_cast<int>(l.arg);
            c.attach[which] = v;
            // The second attachment only with Bling (MW2's second row is Bling's): without it the first is all.
            const bool bling = c.perks[0] == perks::kBling;
            if (!bling && which % 2 == 0) c.attach[which + 1] = 0;
            if (which % 2 == 0 && v != 0 && bling) {
                // The first attachment again as the second is no second attachment.
                if (c.attach[which + 1] == v) c.attach[which + 1] = 0;
                Push(kAttachments, static_cast<std::uint32_t>(which + 1), Attachments(GunOf(c), cat, v), c.attach[which + 1]);
            } else {
                if (v == 0 && which % 2 == 0) c.attach[which + 1] = 0;
                stack.clear();
                if (which < 2 || which >= 4) PushCamo(c, cat, which >= 4); // the camouflage next, as MW2's primary's
            }
            break;
        }
        case kCamo: (l.arg ? c.sniperCamo : c.camo) = v, stack.clear(); break;
        case kEquipmentList: c.lethal = v, stack.clear(); break;
        case kSpecials: c.tactical = v, stack.clear(); break;
        case kPerks: c.perks[l.arg] = v, stack.clear(); break;
        case kDeathstreaks: c.deathstreak = v, stack.clear(); break;
        case kFactions: c.faction = v, stack.clear(); break;
        case kNone: break;
        }
        return true;
    }

private:
    int GunOf(const Class& c) const { return slot == kSecondary ? c.secondary : slot == kSniper ? c.sniper : c.primary; }

    // The camouflage popup of the primary (or key 3's sniper rifle), when its gun has any.
    void PushCamo(const Class& c, const Catalog& cat, bool sniper = false) {
        std::vector<int> camos = cat.Camos(sniper ? c.sniper : c.primary);
        if (camos.size() > 1) Push(kCamo, sniper ? 1u : 0u, std::move(camos), sniper ? c.sniperCamo : c.camo);
    }

    void Push(Popup kind, std::uint32_t arg, std::vector<int> items, int current) {
        Level l;
        l.kind = kind;
        l.arg = arg;
        l.flags.assign(items.size(), 0);
        const auto at = std::find(items.begin(), items.end(), current);
        l.cursor = at == items.end() ? 0 : static_cast<int>(at - items.begin());
        l.items = std::move(items);
        stack.push_back(std::move(l));
    }

    // "None" and what `gun` takes alongside `first` (the other attachment already on it): MW2's pairs only
    // (no two sights, cv_mw2_gun_attachments with `first` in bits 16..).
    static std::vector<int> Attachments(int gun, const Catalog& cat, int first) {
        std::vector<int> out{0};
        const std::uint32_t takes = first > 0 && gun >= 0 ? cat.Takes(gun | first << 16) : cat.Takes(gun);
        for (int v = 1; v <= cat.attachments && v < 32; ++v)
            if ((takes >> v & 1u) != 0 && v != first) out.push_back(v);
        return out;
    }

    // The slot's popup.
    void Open(const Class& c, const Catalog& cat) {
        switch (slot) {
        case kPrimary:
        case kSecondary: {
            const bool secondary = slot == kSecondary;
            Push(kGroups, secondary ? 1u : 0u, cat.Groups(secondary), cat.GroupOf(GunOf(c)));
            break;
        }
        case kEquipment: Push(kEquipmentList, 0, cat.lethals, c.lethal); break;
        case kSpecial: Push(kSpecials, 0, cat.specials, c.tactical); break;
        case kDeathstreak: Push(kDeathstreaks, 0, cat.deathstreaks, c.deathstreak); break;
        case kFaction: {
            std::vector<int> all;
            for (int f = 0; f < kFactionCount; ++f) all.push_back(f);
            Push(kFactions, 0, std::move(all), c.faction);
            break;
        }
        case kSniper: Push(kWeapons, kSniperGroup, cat.Guns(kSniperGroup), c.sniper); break;
        case kLauncher: Push(kWeapons, kLauncherGroup, cat.Guns(kLauncherGroup), c.launcher); break;
        default: {
            const int tier = std::clamp(slot - kPerk1, 0, 2);
            Push(kPerks, static_cast<std::uint32_t>(tier), cat.perks[tier], c.perks[tier]);
            break;
        }
        }
    }

    // The slot's gun picked: a new gun comes bare (MW2's), then its attachments when it takes any.
    void PickGun(int gun, Class& c, const Catalog& cat) {
        // Key 5: the launcher alone (MW2's launchers take nothing).
        if (slot == kLauncher) {
            c.launcher = gun;
            stack.clear();
            return;
        }
        // The primary and key 3's sniper rifle: attachments, then a camouflage; the secondary: attachments.
        const bool sniper = slot == kSniper;
        const int first = slot == kSecondary ? 2 : sniper ? 4 : 0;
        int& slotGun = slot == kSecondary ? c.secondary : sniper ? c.sniper : c.primary;
        if (slotGun != gun) {
            c.attach[first] = c.attach[first + 1] = 0;
            if (slot != kSecondary) (sniper ? c.sniperCamo : c.camo) = 0;
        }
        slotGun = gun;
        if ((cat.Takes(gun) & ~1u) == 0) {
            stack.clear();
            if (slot != kSecondary) PushCamo(c, cat, sniper);
            return;
        }
        Push(kAttachments, static_cast<std::uint32_t>(first), Attachments(gun, cat, 0), c.attach[first]);
    }
};

} // namespace cac
