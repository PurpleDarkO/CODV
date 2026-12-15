#pragma once
// MW2's One Man Army rule for a class picked mid-life (pure; perk_effects.h has the perks' game side).

namespace perkfx {

inline constexpr float kGraceSeconds = 5.0f; // a class change still applies on the spot this early in a life

enum class Change { Now, AfterBag, NextLife };
// CODV: GTA has no spawn rhythm (a life can last the whole session), so a class picked mid-life always comes
// in on the spot; MW2's wait for the next life is left out (NextLife stays for the rule's record).
inline Change WhenClassChanges(bool alive, float lifeSeconds, bool oneManArmy) {
    (void)alive, (void)lifeSeconds, (void)oneManArmy;
    return Change::Now;
}

} // namespace perkfx
