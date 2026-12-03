module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string_view>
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

namespace vortex::sim {

    const char* ToString(SiegeMarkKind kind) {
        switch (kind) {
        case SiegeMarkKind::Clear: return "clear";
        case SiegeMarkKind::Breach: return "breach";
        case SiegeMarkKind::Spawn: return "spawn";
        case SiegeMarkKind::Ward: return "ward";
        case SiegeMarkKind::Gate: return "gate";
        case SiegeMarkKind::Plug: return "plug";
        case SiegeMarkKind::Digging: return "digging";
        case SiegeMarkKind::PointLost: return "point lost";
        }
        return "?";
    }

    namespace {
        CastleRoom RoomOf(const voxel::FortBox& b) { return {b.min, b.max}; }
        CastleRoom PlanRoom(const voxel::FortPlan& plan, glm::vec3 a, glm::vec3 b) {
            const glm::vec3 p = voxel::FortFramePoint(plan, a), q = voxel::FortFramePoint(plan, b);
            return {glm::min(p, q), glm::max(p, q)};
        }
        bool Meets(const CastleRoom& r, const glm::vec3& lo, const glm::vec3& hi) {
            return glm::all(glm::lessThanEqual(r.min, hi)) && glm::all(glm::greaterThanEqual(r.max, lo));
        }
        glm::vec2 Mid(const CastleRoom& r) { return {0.5f * (r.min.x + r.max.x), 0.5f * (r.min.z + r.max.z)}; }
        uint32_t Colliders(const voxel::World& w, const voxel::MaterialLibrary& m, const CastleRoom& r) {
            const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(r.min)), b = w.WorldToVoxel(glm::dvec3(r.max) - glm::dvec3(0.01));
            uint32_t n = 0;
            for (int y = a.y; y <= b.y; ++y)
                for (int z = a.z; z <= b.z; ++z)
                    for (int x = a.x; x <= b.x; ++x) {
                        const uint8_t id = w.GetVoxel({x, y, z});
                        n += id != 0 && (m.Get(voxel::kWorldPalette, id).flags & voxel::kNonColliderFlags) == 0 ? 1u : 0u;
                    }
            return n;
        }
        constexpr uint32_t kFreshTicks = 600, kSpawnTicks = 900, kWardAfterTicks = 300, kGateTicks = 600, kDigTicks = 600;
    }

    SiegeCompassPlan MakeSiegeCompassPlan(const voxel::FortPlan& plan) {
        SiegeCompassPlan out;
        // The breaches: the old gate's brick, the mine's bay, the jambs beside G2's and G3's grooves.
        for (const voxel::FortRoute& r : plan.routes) {
            const std::string_view name = r.name;
            if (name.starts_with("R2") && !r.open.empty()) out.breaches.push_back(RoomOf(r.open[0]));
            if (name.starts_with("R4") && r.open.size() > 1) out.breaches.push_back(RoomOf(r.open[1]));
            if (name.starts_with("R4") && !r.open.empty()) out.mine = RoomOf(r.open[0]);
            if (name.starts_with("R5") && !r.open.empty()) out.plug = RoomOf(r.open[0]);
        }
        out.breaches.push_back(PlanRoom(plan, {14.0f, 0.0f, 1.75f}, {16.0f, 2.25f, 2.75f}));
        out.breaches.push_back(PlanRoom(plan, {20.0f, 0.0f, 1.75f}, {22.0f, 2.25f, 2.75f}));
        out.breaches.push_back(PlanRoom(plan, {84.0f, 4.0f, 22.25f}, {86.0f, 6.25f, 23.25f}));
        for (const voxel::FortBox& b : plan.closed) out.gates.push_back(RoomOf(b));
        out.wards = {PlanRoom(plan, {1.0f, -2.0f, 1.0f}, {13.0f, 9.0f, 19.0f}), PlanRoom(plan, {14.0f, -1.0f, 0.0f}, {112.0f, 10.0f, 24.0f}),
                     PlanRoom(plan, {29.0f, 3.0f, 28.5f}, {90.0f, 14.0f, 49.0f}), PlanRoom(plan, {94.0f, 11.0f, 32.0f}, {110.0f, 35.0f, 48.0f}),
                     PlanRoom(plan, {90.0f, -20.0f, 44.0f}, {106.0f, 11.0f, 58.0f})};
        return out;
    }

    uint32_t SiegeCompass::Put(SiegeMarkKind kind, uint8_t place, uint8_t count, glm::vec2 at, uint32_t until, bool sticky, uint32_t tick) {
        const uint64_t key = (uint64_t(kind) << 32) | place;
        uint32_t free = kSiegeMarks, oldest = kSiegeMarks;
        for (uint32_t k = 0; k < kSiegeMarks; ++k) {
            if (m_Slots[k].key == key) {
                free = k;
                break;
            }
            if (m_Slots[k].key == 0 && free == kSiegeMarks) free = k;
            if (m_Slots[k].key != 0 && m_Slots[k].until != 0 && (oldest == kSiegeMarks || m_Slots[k].since < m_Slots[oldest].since)) oldest = k;
        }
        if (free == kSiegeMarks) free = oldest;   // over the cap the oldest mark that is not sticky goes
        if (free == kSiegeMarks) return kSiegeMarks;
        Slot& slot = m_Slots[free];
        if (slot.key != key) slot.since = tick;
        slot.key = key;
        slot.until = sticky ? 0 : until;
        const SiegeMarkView view{kind, place, count, at, tick - slot.since < kFreshTicks, sticky};
        if (!(m_Marks[free] == view)) {
            m_Marks[free] = view;
            m_Changed.push_back(free);
        }
        return free;
    }

    void SiegeCompass::Drop(uint64_t key) {
        for (uint32_t k = 0; k < kSiegeMarks; ++k)
            if (m_Slots[k].key == key) {
                m_Slots[k] = {};
                m_Marks[k] = {};
                m_Changed.push_back(k);
            }
    }

    void SiegeCompass::OnOperation(const glm::vec3& lo, const glm::vec3& hi, uint32_t tick) {
        if (m_BreachDirty.size() != m_Plan.breaches.size()) m_BreachDirty.assign(m_Plan.breaches.size(), 1);
        for (size_t k = 0; k < m_Plan.breaches.size(); ++k)
            if (Meets(m_Plan.breaches[k], lo, hi)) m_BreachDirty[k] = 1;
        if (Meets(m_Plan.plug, lo, hi)) m_PlugDirty = true;
        for (size_t k = 0; k < m_Plan.gates.size(); ++k)
            if (Meets(m_Plan.gates[k], lo, hi)) Put(SiegeMarkKind::Gate, uint8_t(k), 1, Mid(m_Plan.gates[k]), tick + kGateTicks, false, tick);
        if (Meets(m_Plan.mine, lo, hi)) Put(SiegeMarkKind::Digging, 0, 1, Mid(m_Plan.mine), tick + kDigTicks, false, tick);
    }

    void SiegeCompass::OnAttackerSpawn(uint32_t point, const glm::vec3& at, uint32_t tick) {
        uint8_t count = 1;
        for (uint32_t k = 0; k < kSiegeMarks; ++k)
            if (m_Slots[k].key == ((uint64_t(SiegeMarkKind::Spawn) << 32) | point)) count = uint8_t(std::min<uint32_t>(m_Marks[k].count + 1u, 255u));
        Put(SiegeMarkKind::Spawn, uint8_t(point), count, {at.x, at.z}, tick + kSpawnTicks, false, tick);
    }

    void SiegeCompass::OnPoint(uint32_t point, const glm::vec3& at, bool lost, uint32_t tick) {
        if (lost) Put(SiegeMarkKind::PointLost, uint8_t(point), 1, {at.x, at.z}, 0, true, tick);
        else Drop((uint64_t(SiegeMarkKind::PointLost) << 32) | point);
    }

    std::vector<uint32_t> SiegeCompass::Step(const voxel::World& world, const voxel::MaterialLibrary& materials, std::span<const glm::vec3> attackers,
                                             uint32_t tick) {
        if (m_BreachDirty.size() != m_Plan.breaches.size()) m_BreachDirty.assign(m_Plan.breaches.size(), 1);
        if (m_BreachStart.size() != m_Plan.breaches.size()) {
            m_BreachStart.assign(m_Plan.breaches.size(), 0);
            m_BreachOpen.assign(m_Plan.breaches.size(), false);
        }
        for (size_t k = 0; k < m_Plan.breaches.size(); ++k) {
            if (!m_BreachDirty[k]) continue;
            m_BreachDirty[k] = 0;
            const uint32_t n = Colliders(world, materials, m_Plan.breaches[k]);
            if (m_BreachStart[k] == 0) m_BreachStart[k] = n;
            const bool open = m_BreachStart[k] > 0 && n * 2 <= m_BreachStart[k];
            if (open && !m_BreachOpen[k]) Put(SiegeMarkKind::Breach, uint8_t(k), 1, Mid(m_Plan.breaches[k]), 0, true, tick);
            if (!open && m_BreachOpen[k]) Drop((uint64_t(SiegeMarkKind::Breach) << 32) | k);
            m_BreachOpen[k] = open;
        }
        if (m_PlugDirty) {
            m_PlugDirty = false;
            const uint32_t n = Colliders(world, materials, m_Plan.plug);
            if (m_PlugStart == 0) m_PlugStart = n;
            if (!m_PlugOpen && m_PlugStart > 0 && n * 2 <= m_PlugStart) {
                m_PlugOpen = true;
                Put(SiegeMarkKind::Plug, 0, 1, Mid(m_Plan.plug), 0, true, tick);
            }
        }
        if (tick % 30 == 0)
            for (size_t k = 0; k < m_Plan.wards.size(); ++k) {
                uint32_t n = 0;
                glm::vec2 sum(0.0f);
                for (const glm::vec3& a : attackers)
                    if (m_Plan.wards[k].Holds(a)) {
                        ++n;
                        sum += glm::vec2(a.x, a.z);
                    }
                if (n > 0) {
                    const glm::vec2 mean = glm::floor(sum / float(n) / 4.0f + 0.5f) * 4.0f;
                    Put(SiegeMarkKind::Ward, uint8_t(k), uint8_t(std::min<uint32_t>(n, 255u)), mean, tick + kWardAfterTicks, false, tick);
                }
            }
        for (uint32_t k = 0; k < kSiegeMarks; ++k) {
            if (m_Slots[k].key == 0) continue;
            if (m_Slots[k].until != 0 && tick >= m_Slots[k].until) {
                m_Slots[k] = {};
                m_Marks[k] = {};
                m_Changed.push_back(k);
            } else if (m_Marks[k].fresh && tick - m_Slots[k].since >= kFreshTicks) {
                m_Marks[k].fresh = false;
                m_Changed.push_back(k);
            }
        }
        std::vector<uint32_t> out;
        out.swap(m_Changed);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }
}
