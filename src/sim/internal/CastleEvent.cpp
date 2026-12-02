module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <vector>

module vortex.sim;

import vortex.voxel;
import :castle;

namespace vortex::sim {

    const char* ToString(CastlePhase phase) {
        switch (phase) {
        case CastlePhase::Open: return "open";
        case CastlePhase::Muster: return "muster";
        case CastlePhase::Live: return "live";
        case CastlePhase::Ended: return "ended";
        }
        return "?";
    }

    namespace {
        CastleRoom FrameRoom(const voxel::FortPlan& plan, glm::vec3 a, glm::vec3 b) {
            const glm::vec3 p = voxel::FortFramePoint(plan, a), q = voxel::FortFramePoint(plan, b);
            return {glm::min(p, q), glm::max(p, q)};
        }
        float Flat(const glm::vec3& a, const glm::vec3& b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }
    }

    CastleEventPlan MakeCastleEventPlan(const voxel::FortPlan& plan) {
        CastleEventPlan out;
        const glm::vec3 c = voxel::FortFramePoint(plan, {59.0f, 0.0f, 32.0f});
        out.domeCentre = {c.x, c.z};
        // The hall's ground floor (D1's room), the outer curtain's inside, the 4 points of castle-siege.md "Spawn points".
        out.hall = FrameRoom(plan, {58.0f, 3.5f, 36.0f}, {70.0f, 7.0f, 44.0f});
        out.curtain = FrameRoom(plan, {-1.0f, -2.0f, -0.5f}, {116.0f, 40.0f, 54.0f});
        out.defenders = {{voxel::FortFramePoint(plan, {64.0f, 4.0f, 40.0f}), out.hall},
                         {voxel::FortFramePoint(plan, {100.0f, 17.25f, 42.0f}), FrameRoom(plan, {95.0f, 16.5f, 33.0f}, {109.0f, 21.0f, 47.0f})},
                         {voxel::FortFramePoint(plan, {21.0f, 13.0f, 38.0f}), FrameRoom(plan, {17.5f, 12.5f, 35.0f}, {24.5f, 16.5f, 42.0f})},
                         {voxel::FortFramePoint(plan, {18.0f, 8.8f, 4.0f}), FrameRoom(plan, {14.5f, 8.0f, 0.0f}, {23.5f, 12.0f, 8.5f})}};
        for (const glm::vec2 a : {glm::vec2(56.0f, -12.0f), glm::vec2(-16.0f, 36.0f), glm::vec2(20.0f, 60.0f), glm::vec2(124.0f, 74.0f), glm::vec2(126.0f, 12.0f)})
            out.attackers.push_back(voxel::FortFramePoint(plan, {a.x, 0.0f, a.y}));
        return out;
    }

    bool InDome(const CastleEventPlan& plan, const glm::vec3& feet) {
        return glm::length(glm::vec2(feet.x, feet.z) - plan.domeCentre) <= plan.domeRadius;
    }

    int32_t CastleTickets(uint32_t defenders, uint32_t sideSize) { return int32_t(4 * defenders + 2 * sideSize); }

    CastleStep StepCastleEvent(CastleEventState& s, const CastleEventPlan& plan, std::span<const CastlePlayer> players, uint32_t tick,
                               const CastleEventRules& rules) {
        CastleStep out;
        if (s.pointLost.size() != plan.defenders.size()) {
            s.pointLost.assign(plan.defenders.size(), false);
            s.pointTurning.assign(plan.defenders.size(), 0);
        }
        for (const CastlePlayer& p : players) {
            if (!InDome(plan, p.feet)) continue;
            s.slotSide.try_emplace(p.slot, p.side);
            s.entryTick.try_emplace(p.side, tick);
        }
        const auto sideOf = [&](const CastlePlayer& p) {
            const auto it = s.slotSide.find(p.slot);
            return it != s.slotSide.end() ? it->second : p.side;
        };
        if (s.phase == CastlePhase::Open) {
            std::set<uint32_t> inHall, inside;
            for (const CastlePlayer& p : players) {
                if (!p.alive) continue;
                if (plan.hall.Holds(p.feet)) inHall.insert(sideOf(p));
                if (plan.curtain.Holds(p.feet)) inside.insert(sideOf(p));
            }
            if (inHall.empty()) {
                s.claimSide = 0;
                s.claimTicks = s.contestTicks = 0;
                return out;
            }
            // The claimant: the side that holds the claim already, else the one in the hall that came first.
            uint32_t claimant = 0;
            if (s.claimSide != 0 && inHall.count(s.claimSide) != 0) claimant = s.claimSide;
            else {
                uint32_t best = std::numeric_limits<uint32_t>::max();
                for (const uint32_t side : inHall) {
                    const uint32_t at = s.entryTick.count(side) != 0 ? s.entryTick[side] : tick;
                    if (at < best || (at == best && side < claimant)) {
                        best = at;
                        claimant = side;
                    }
                }
            }
            if (claimant != s.claimSide) {
                s.claimSide = claimant;
                s.claimTicks = s.contestTicks = 0;
            }
            const bool contested = inside.size() > 1 || (inside.size() == 1 && *inside.begin() != claimant);
            bool claim = false;
            if (!contested) {
                if (++s.claimTicks >= rules.claimTicks) claim = true;
            } else if (++s.contestTicks >= rules.tieBreakTicks) {
                // The tie-break: the side in the hall whose first member crossed the dome first.
                uint32_t first = 0, best = std::numeric_limits<uint32_t>::max();
                for (const uint32_t side : inHall) {
                    const uint32_t at = s.entryTick.count(side) != 0 ? s.entryTick[side] : tick;
                    if (at < best || (at == best && side < first)) {
                        best = at;
                        first = side;
                    }
                }
                s.claimSide = first;
                claim = true;
                out.tieBreak = true;
                for (const CastlePlayer& p : players)
                    if (p.alive && plan.curtain.Holds(p.feet) && sideOf(p) != first) out.moveOut.push_back(p.slot);
            }
            if (claim) {
                s.defenders = s.claimSide;
                s.phase = CastlePhase::Muster;
                s.phaseTick = tick;
                s.lastAttackerTick = tick;
                out.claimed = true;
            }
            return out;
        }
        if (s.phase == CastlePhase::Muster) {
            bool attackers = false;
            for (const CastlePlayer& p : players) attackers = attackers || (sideOf(p) != s.defenders && InDome(plan, p.feet));
            if (attackers) s.lastAttackerTick = tick;
            if (attackers && tick - s.phaseTick >= rules.musterTicks) {
                s.phase = CastlePhase::Live;
                s.phaseTick = tick;
                out.live = true;
            } else if (!attackers && tick - s.lastAttackerTick >= rules.idleMusterTicks) {
                s = CastleEventState{};
                s.phaseTick = tick;
                out.reopened = true;
            }
        }
        if (s.phase == CastlePhase::Live || s.phase == CastlePhase::Muster) {
            // The defenders' points: lost after pointTicks with an attacker alive in the room and no defender; regained the
            // other way.
            for (size_t k = 0; k < plan.defenders.size(); ++k) {
                bool att = false, def = false;
                for (const CastlePlayer& p : players) {
                    if (!p.alive || !plan.defenders[k].room.Holds(p.feet)) continue;
                    (sideOf(p) == s.defenders ? def : att) = true;
                }
                const bool turning = s.pointLost[k] ? (def && !att) : (att && !def);
                s.pointTurning[k] = turning ? s.pointTurning[k] + 1 : 0;
                if (s.pointTurning[k] >= rules.pointTicks) {
                    s.pointLost[k] = !s.pointLost[k];
                    s.pointTurning[k] = 0;
                    out.pointsChanged.push_back(uint32_t(k));
                }
            }
        }
        return out;
    }

    int32_t DefaultDefenderPoint(const CastleEventState& s, const CastleEventPlan& plan, std::span<const CastlePlayer> players, const glm::vec3& deathAt,
                                 const CastleEventRules& rules) {
        int32_t best = -1;
        float bestD = std::numeric_limits<float>::max();
        for (size_t k = 0; k < plan.defenders.size(); ++k) {
            if (k < s.pointLost.size() && s.pointLost[k]) continue;
            bool enemy = false;
            for (const CastlePlayer& p : players) {
                const auto it = s.slotSide.find(p.slot);
                const uint32_t side = it != s.slotSide.end() ? it->second : p.side;
                enemy = enemy || (p.alive && side != s.defenders && glm::length(p.feet - plan.defenders[k].at) < rules.enemyNearPoint);
            }
            if (enemy) continue;
            const float d = glm::length(plan.defenders[k].at - deathAt);
            if (d < bestD) {
                bestD = d;
                best = int32_t(k);
            }
        }
        return best;
    }

    int32_t DefaultAttackerPoint(const CastleEventState& s, const CastleEventPlan& plan, std::span<const CastlePlayer> players, uint32_t side,
                                 const CastleEventRules& rules) {
        struct Score {
            bool enemy;
            uint32_t own;
            float far;
        };
        std::vector<Score> scores;
        for (const glm::vec3& at : plan.attackers) {
            Score sc{false, 0, std::numeric_limits<float>::max()};
            for (const CastlePlayer& p : players) {
                if (!p.alive) continue;
                const auto it = s.slotSide.find(p.slot);
                const uint32_t ps = it != s.slotSide.end() ? it->second : p.side;
                const float d = Flat(p.feet, at);
                if (ps == side) sc.own += d < rules.ownNearPoint ? 1u : 0u;
                else if (d < rules.enemyNearPoint) sc.enemy = true;
                if (ps == s.defenders) sc.far = std::min(sc.far, d);
            }
            scores.push_back(sc);
        }
        const bool anyFree = std::any_of(scores.begin(), scores.end(), [](const Score& sc) { return !sc.enemy; });
        int32_t best = -1;
        for (size_t k = 0; k < scores.size(); ++k) {
            if (anyFree && scores[k].enemy) continue;
            if (best < 0) {
                best = int32_t(k);
                continue;
            }
            const Score& a = scores[k];
            const Score& b = scores[size_t(best)];
            if (a.own < b.own || (a.own == b.own && a.far > b.far)) best = int32_t(k);
        }
        return best;
    }
}
