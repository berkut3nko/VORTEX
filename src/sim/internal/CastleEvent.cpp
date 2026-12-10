module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <span>
#include <string>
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
        {
            // The wards stand on terraces (castle-siege.md "The castle on its hill"): the box reaches from 2 m under the
            // design's floor with the lowest ward's lift (the barbican's court) to 40 m with the highest (the keep's roof).
            constexpr float kDesign[5] = {-1.0f, 0.0f, 4.0f, 10.0f, 12.0f};   // voxel::kFortWardDesign
            float lowLift = 0.0f, highLift = 0.0f;
            for (size_t w = 0; w < 5; ++w) {
                lowLift = std::min(lowLift, plan.terraces[w] - kDesign[w]);
                highLift = std::max(highLift, plan.terraces[w] - kDesign[w]);
            }
            out.curtain.min.y = plan.base - 2.0f + lowLift;
            out.curtain.max.y = plan.base + 40.0f + highLift;
        }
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

    uint32_t CastleSideOf(const CastleEventState& s, uint8_t slot, uint32_t fallback) {
        const auto it = s.slotSide.find(slot);
        return it != s.slotSide.end() ? it->second : fallback;
    }

    uint8_t CastleSideTag(CastleEventState& s, uint32_t side) {
        if (side == 0) return 0;
        if (const auto it = s.sideTag.find(side); it != s.sideTag.end()) return it->second;
        // The lowest free tag of 1-255. When all are taken, the tags of sides with no member, not the defenders and not the
        // claimant are freed first (a server that runs for days sees many sides come and go).
        if (s.sideTag.size() >= 255) {
            std::set<uint32_t> live{s.defenders, s.claimSide};
            for (const auto& [slot, kept] : s.slotSide) live.insert(kept);
            std::erase_if(s.sideTag, [&](const auto& e) { return live.count(e.first) == 0; });
        }
        std::array<bool, 256> used{};
        for (const auto& [kept, t] : s.sideTag) used[t] = true;
        uint8_t tag = 255;
        for (uint32_t t = 1; t <= 255; ++t)
            if (!used[t]) {
                tag = uint8_t(t);
                break;
            }
        s.sideTag.emplace(side, tag);
        return tag;
    }

    bool CastleCastHeld(const CastleEventState& s, const CastleEventPlan& plan, uint32_t side, const glm::vec3& at) {
        if (!plan.curtain.Holds(at)) return false;
        if (s.phase == CastlePhase::Open) return true;
        return s.phase == CastlePhase::Muster && side != s.defenders;
    }

    uint32_t CastleHoldTicks(const CastleEventState& s, uint32_t holdTicks, const CastleEventRules& rules) {
        return s.abandoned ? std::min(holdTicks, rules.abandonedHoldTicks) : holdTicks;
    }

    std::vector<uint32_t> CastleSidesIn(const CastleEventState& s, std::span<const CastlePlayer> players, const std::vector<bool>& inSanctum) {
        std::set<uint32_t> sides;
        for (size_t k = 0; k < players.size() && k < inSanctum.size(); ++k) {
            const CastlePlayer& p = players[k];
            if (!p.alive || !inSanctum[k]) continue;
            const uint32_t side = CastleSideOf(s, p.slot, p.side);
            if (side != s.defenders) sides.insert(side);
        }
        return {sides.begin(), sides.end()};
    }

    uint32_t CastleForfeitWinner(const CastleEventState& s, std::span<const CastlePlayer> players, const std::map<uint32_t, uint32_t>& kills) {
        uint32_t best = 0, bestKills = 0, bestEntry = 0;
        for (const CastlePlayer& p : players) {
            const auto kept = s.slotSide.find(p.slot);
            if (kept == s.slotSide.end() || kept->second == s.defenders) continue;
            const uint32_t side = kept->second;
            const auto k = kills.find(side);
            const uint32_t n = k != kills.end() ? k->second : 0;
            const auto e = s.entryTick.find(side);
            const uint32_t entry = e != s.entryTick.end() ? e->second : std::numeric_limits<uint32_t>::max();
            if (best == 0 || n > bestKills || (n == bestKills && (entry < bestEntry || (entry == bestEntry && side < best)))) {
                best = side;
                bestKills = n;
                bestEntry = entry;
            }
        }
        return best;
    }

    uint32_t CastleRespawnTicks(uint32_t ownCount, uint32_t largestEnemyCount) {
        const uint32_t own = std::max(ownCount, 1u), enemy = std::max(largestEnemyCount, 1u);
        return std::clamp(180u * own / enemy, 120u, 600u);
    }

    CastleEventView MakeCastleEventView(CastleEventState& s, const CastleEventPlan& plan, const std::map<uint32_t, int32_t>& tickets,
                                        const CastleEventRules& rules) {
        CastleEventView v;
        v.flags = CastleEventView::kEvent;
        if (s.phase == CastlePhase::Muster && s.waiting) v.flags |= CastleEventView::kWaiting;
        if (s.phase == CastlePhase::Live && s.abandoned) v.flags |= CastleEventView::kAbandoned;
        v.defenders = CastleSideTag(s, s.defenders);
        if (s.phase == CastlePhase::Open && s.claimSide != 0) {
            v.claimSide = CastleSideTag(s, s.claimSide);
            v.claimTicks = uint16_t(std::min<uint32_t>(s.claimTicks, 0xFFFF));
            v.contest = uint8_t(std::min<uint32_t>(s.contest, 255));
        }
        v.claimNeed = uint16_t(std::min<uint32_t>(rules.claimTicks, 0xFFFF));
        for (size_t k = 0; k < s.pointLost.size() && k < 8; ++k)
            if (s.pointLost[k]) v.pointsLost = uint8_t(v.pointsLost | (1u << k));
        v.domeX = int16_t(std::clamp(std::lround(plan.domeCentre.x), -32768l, 32767l));
        v.domeZ = int16_t(std::clamp(std::lround(plan.domeCentre.y), -32768l, 32767l));
        v.domeRadius = uint8_t(std::clamp(std::lround(plan.domeRadius), 0l, 255l));
        for (const auto& [side, left] : tickets) {
            if (v.tickets.size() >= kMaxCastleSides) break;
            v.tickets.push_back({CastleSideTag(s, side), uint16_t(std::clamp(left, 0, 0xFFFF))});
        }
        return v;
    }

    bool InDome(const CastleEventView& v, const glm::vec3& feet) {
        const glm::vec2 d(feet.x - float(v.domeX), feet.z - float(v.domeZ));
        return v.Active() && glm::dot(d, d) <= float(v.domeRadius) * float(v.domeRadius);
    }

    namespace {
        const char* PhaseWord(RoundPhase phase) {
            switch (phase) {
            case RoundPhase::Warmup: return "OPEN";
            case RoundPhase::Muster: return "MUSTER";
            case RoundPhase::Live: return "LIVE";
            case RoundPhase::Ended: return "ENDED";
            case RoundPhase::Countdown: break;
            }
            return "OPEN";
        }
        // Whole seconds left, rounded up, in integers: a float tick length (1/60 is not exact) must not add a second.
        int Seconds(uint32_t ticks, float tickSeconds) {
            const uint32_t perSecond = tickSeconds > 0.0f ? std::max(1u, uint32_t(std::lround(1.0 / double(tickSeconds)))) : 60u;
            return int((uint64_t(ticks) + perSecond - 1) / perSecond);
        }
        std::string Clock(uint32_t ticks, float tickSeconds) {
            const int secs = Seconds(ticks, tickSeconds);
            return std::to_string(secs / 60) + ":" + (secs % 60 < 10 ? "0" : "") + std::to_string(secs % 60);
        }
    }

    CastleHudText MakeCastleHudText(const CastleHudInput& in) {
        CastleHudText t;
        const CastleEventView& v = in.view;
        if (!v.Active()) return t;
        const uint32_t left = in.phaseEndTick > in.serverTick ? in.phaseEndTick - in.serverTick : 0;
        const bool open = in.phase == RoundPhase::Warmup;
        const bool defend = !open && v.defenders != 0 && in.ownSide == v.defenders;
        t.role = open ? "OPEN - THE FIRST GROUP IN THE HALL DEFENDS" : defend ? "YOU DEFEND" : "YOU ATTACK";
        t.crossing = std::string("HOLLOWKEEP - ") + PhaseWord(in.phase) + "   " + t.role;
        switch (in.phase) {
        case RoundPhase::Warmup:
            if (v.claimSide != 0 && v.contest > 0)
                t.banner = "CLAIM CONTESTED - " + std::to_string(v.contest) + (v.contest == 1 ? " OTHER INSIDE" : " OTHERS INSIDE");
            else if (v.claimSide != 0)
                t.banner = "CLAIMING HOLLOWKEEP " + std::to_string(Seconds(v.claimNeed > v.claimTicks ? v.claimNeed - v.claimTicks : 0, in.tickSeconds)) + " S";
            else
                t.banner = "HOLLOWKEEP - OPEN";
            break;
        case RoundPhase::Muster:
            t.banner = (v.flags & CastleEventView::kWaiting) != 0 ? std::string("MUSTER - WAITING FOR ATTACKERS")
                                                                  : "MUSTER " + Clock(left, in.tickSeconds);
            break;
        case RoundPhase::Live: {
            t.banner = "LIVE " + Clock(left, in.tickSeconds) + "   TICKETS";
            for (const CastleSideTickets& k : v.tickets)
                t.banner += (k.side == in.ownSide ? "  YOU " : "  S") + (k.side == in.ownSide ? std::string() : std::to_string(k.side) + " ") +
                            std::to_string(k.tickets);
            if ((v.flags & CastleEventView::kAbandoned) != 0) t.notice = "HOLLOWKEEP ABANDONED - THE HOLD NEEDS 10 S";
            break;
        }
        case RoundPhase::Ended: {
            const bool defendersWon = in.winner == kSiegeDefenders;
            const bool noWinner = in.winner != kSiegeDefenders && in.winner != kSiegeAttackers;
            const bool ownWon = defendersWon ? defend : (in.ownSide != 0 && !defend && (v.winnerSide == 0 || v.winnerSide == in.ownSide));
            t.banner = "HOLLOWKEEP - ENDED";
            t.result = std::string(noWinner ? "NO WINNER - " : ownWon ? "VICTORY - " : "DEFEAT - ") +
                       (in.end == RoundEnd::Held     ? (v.winnerSide != 0 ? "SIDE " + std::to_string(v.winnerSide) + " HELD THE SANCTUM" : std::string("THE SANCTUM HELD"))
                        : in.end == RoundEnd::Time   ? std::string("THE KEEP HELD OUT")
                        : in.end == RoundEnd::Broken ? std::string("THE ATTACKERS ARE BROKEN")
                        : in.end == RoundEnd::Forfeit
                            ? (v.winnerSide != 0 ? "SIDE " + std::to_string(v.winnerSide) + " WINS - THE DEFENDERS LEFT" : std::string("THE DEFENDERS LEFT"))
                            : std::string("THE EVENT IS OVER"));
            if (in.end == RoundEnd::Held && v.escaped > 0)
                t.result += "   " + std::to_string(v.escaped) + (v.escaped == 1 ? " DEFENDER ESCAPED" : " DEFENDERS ESCAPED");
            break;
        }
        case RoundPhase::Countdown: break;
        }
        if (v.resetTick != 0) {
            const uint32_t reset = v.resetTick > in.serverTick ? v.resetTick - in.serverTick : 0;
            t.notice = "HOLLOWKEEP RESETS IN " + std::to_string(Seconds(reset, in.tickSeconds)) + " S - LEAVE THE WALLS";
        }
        if (in.dead && in.noSpawn) t.notice = "NO SPAWN - RETAKE A HALL";
        return t;
    }

    CastleGuide MakeCastleGuide(const CastleGuideInput& in) {
        CastleGuide g;
        const CastleEventView& v = in.view;
        if (!v.Active()) return g;
        const bool inDome = InDome(v, in.feet);
        const uint32_t left = in.phaseEndTick > in.serverTick ? in.phaseEndTick - in.serverTick : 0;
        switch (in.phase) {
        case RoundPhase::Warmup: {
            const int claim = Seconds(v.claimNeed, in.tickSeconds);
            g.pin = true;
            g.pinAt = {0.5f * (in.hall.min.x + in.hall.max.x), in.hall.min.y + 1.0f, 0.5f * (in.hall.min.z + in.hall.max.z)};
            g.pinText = "START THE EVENT HERE - THE HALL";
            if (in.hall.Holds(in.feet)) {
                // The contest counts the claimant's rivals: a rival reads of the claim, not of itself.
                if (v.claimSide != 0 && v.claimSide != in.ownSide)
                    g.prompt = "ANOTHER GROUP IS CLAIMING HOLLOWKEEP. STAY HERE: THE FIRST GROUP IN WINS";
                else if (v.claimSide != 0 && v.contest > 0)
                    g.prompt = "CLAIM CONTESTED - " + std::to_string(v.contest) + (v.contest == 1 ? " OTHER" : " OTHERS") +
                               " INSIDE THE WALLS. STAY HERE: THE FIRST GROUP IN WINS";
                else if (v.claimSide != 0)
                    g.prompt = "CLAIMING HOLLOWKEEP - STAY IN THE HALL " +
                               std::to_string(Seconds(v.claimNeed > v.claimTicks ? v.claimNeed - v.claimTicks : 0, in.tickSeconds)) + " S";
                else
                    g.prompt = "STAND IN THE HALL " + std::to_string(claim) + " S TO CLAIM HOLLOWKEEP AND DEFEND IT";
                g.pin = false;
            }
            if (inDome && g.prompt.empty()) {
                g.hints = {"CASTLE EVENT: ONE GROUP DEFENDS HOLLOWKEEP, THE OTHERS ATTACK IT",
                           "TO START: GO TO THE HALL (THE MARKER) AND STAND IN IT FOR " + std::to_string(claim) + " S",
                           "NO MAGIC INSIDE THE WALLS UNTIL A GROUP CLAIMS THE HALL"};
            }
            break;
        }
        case RoundPhase::Muster: {
            if (!inDome) break;
            const bool waiting = (v.flags & CastleEventView::kWaiting) != 0;
            const std::string when = waiting ? std::string("WHEN AN ATTACKER COMES") : "IN " + std::to_string(Seconds(left, in.tickSeconds)) + " S";
            if (v.defenders != 0 && in.ownSide == v.defenders)
                g.hints = {"YOUR GROUP HOLDS HOLLOWKEEP - GET READY", "THE ATTACK STARTS " + when};
            else
                g.hints = {"HOLLOWKEEP IS CLAIMED - YOU ATTACK", "YOUR MAGIC INSIDE THE WALLS COMES BACK " + when,
                           "TO WIN: HOLD THE SANCTUM IN THE KEEP"};
            break;
        }
        case RoundPhase::Live:
        case RoundPhase::Ended:
        case RoundPhase::Countdown: break;
        }
        return g;
    }

    std::string CastleHeldReason(const CastleGuideInput& in) {
        const uint32_t left = in.phaseEndTick > in.serverTick ? in.phaseEndTick - in.serverTick : 0;
        if (in.phase == RoundPhase::Muster) {
            if ((in.view.flags & CastleEventView::kWaiting) != 0) return "NO MAGIC INSIDE THE WALLS UNTIL THE ATTACK STARTS";
            return "NO MAGIC INSIDE THE WALLS FOR " + std::to_string(Seconds(left, in.tickSeconds)) + " S - THE ATTACK STARTS THEN";
        }
        return "NO MAGIC INSIDE THE WALLS UNTIL A GROUP CLAIMS THE HALL";
    }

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
        // The leave rule's crossing: a member whose feet left the dome since the last tick (Muster and Live).
        for (const CastlePlayer& p : players) {
            const bool in = InDome(plan, p.feet);
            const auto it = s.inDome.find(p.slot);
            if (it != s.inDome.end() && it->second && !in && (s.phase == CastlePhase::Muster || s.phase == CastlePhase::Live))
                out.left.push_back(p.slot);
            s.inDome[p.slot] = in;
            if (in) CastleSideTag(s, sideOf(p));
        }
        if (s.phase == CastlePhase::Open) {
            std::set<uint32_t> inHall, inside;
            for (const CastlePlayer& p : players) {
                if (!p.alive) continue;
                if (plan.hall.Holds(p.feet)) inHall.insert(sideOf(p));
                if (plan.curtain.Holds(p.feet)) inside.insert(sideOf(p));
            }
            s.contest = 0;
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
            for (const CastlePlayer& p : players)
                s.contest += p.alive && plan.curtain.Holds(p.feet) && sideOf(p) != claimant ? 1u : 0u;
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
            s.waiting = !attackers;
            if (attackers && tick - s.phaseTick >= rules.musterTicks) {
                s.phase = CastlePhase::Live;
                s.phaseTick = tick;
                s.waiting = false;
                out.live = true;
            } else if (!attackers && tick - s.lastAttackerTick >= rules.idleMusterTicks) {
                // Open again: the claim and the sides go; the tags stay (a side keeps its tag for the server's life).
                std::map<uint32_t, uint8_t> tags = std::move(s.sideTag);
                std::map<uint8_t, bool> inDome = std::move(s.inDome);
                s = CastleEventState{};
                s.sideTag = std::move(tags);
                s.inDome = std::move(inDome);
                s.phaseTick = tick;
                out.reopened = true;
            }
        }
        if (s.phase == CastlePhase::Live && !out.live) {
            // The Abandoned rule: no living defender inside the curtain for abandonTicks; one coming back ends it.
            bool inside = false;
            for (const CastlePlayer& p : players) inside = inside || (p.alive && sideOf(p) == s.defenders && plan.curtain.Holds(p.feet));
            s.emptyTicks = inside ? 0 : s.emptyTicks + 1;
            const bool abandoned = s.emptyTicks >= rules.abandonTicks;
            if (abandoned != s.abandoned) {
                s.abandoned = abandoned;
                out.abandonedChanged = true;
            }
            // Forfeit (win condition 5): no defender, alive or dead, in the dome for forfeitTicks.
            bool inDome = false;
            for (const CastlePlayer& p : players) inDome = inDome || (sideOf(p) == s.defenders && InDome(plan, p.feet));
            s.noDefenderTicks = inDome ? 0 : s.noDefenderTicks + 1;
            out.forfeit = s.noDefenderTicks >= rules.forfeitTicks;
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
        constexpr float kGateReach = 2.0f;   ///< metres round a gate's box: its mechanism's body and its hinge column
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
        out.breaches.push_back(PlanRoom(plan, {14.0f, 0.0f, 1.75f}, {16.5f, 2.25f, 3.0f}));
        out.breaches.push_back(PlanRoom(plan, {20.0f, 0.0f, 1.75f}, {22.5f, 2.25f, 3.0f}));
        out.breaches.push_back(PlanRoom(plan, {84.0f, 4.0f, 22.25f}, {86.0f, 6.25f, 23.5f}));
        for (const voxel::FortBox& b : plan.closed) out.gates.push_back(RoomOf(b));
        // The wall bays: each wall run of the curtain, the barbican and the core cut into 4 m pieces; a piece that meets the
        // run's gap (a gate) is left out. The lines run from the inner face to past the batter on the outer side.
        for (size_t i = 0; i < plan.records.size(); ++i) {
            const voxel::FortRecord& r = plan.records[i];
            if (r.shape != voxel::FortShape::Wall) continue;
            if (r.part != voxel::FortPart::Curtain && r.part != voxel::FortPart::Barbican && r.part != voxel::FortPart::InnerWall) continue;
            const float len = glm::length(r.b - r.a);
            if (len < 2.0f) continue;
            const glm::vec2 d = (r.b - r.a) / len;
            glm::vec2 n(d.y, -d.x);
            if (glm::dot(n, r.out) < 0.0f) n = -n;
            const int pieces = std::max(1, int(std::floor(len / 4.0f + 0.5f)));
            const float step = len / float(pieces);
            for (int k = 0; k < pieces; ++k) {
                const float t0 = float(k) * step, t1 = t0 + step;
                if (r.gapHi >= r.gapLo && t1 > r.gapLo && t0 < r.gapHi) continue;
                WallBay bay;
                bay.a = r.a + d * t0;
                bay.along = d;
                bay.out = n;
                bay.length = step;
                bay.inner = r.half + 0.25f;
                bay.outer = r.half + 2.5f;
                bay.top = std::max(voxel::FortWalk(r, t0), voxel::FortWalk(r, t1));
                const glm::vec2 b = bay.a + d * step;
                const glm::vec2 lo = glm::min(glm::min(bay.a - n * bay.inner, bay.a + n * bay.outer), glm::min(b - n * bay.inner, b + n * bay.outer));
                const glm::vec2 hi = glm::max(glm::max(bay.a - n * bay.inner, bay.a + n * bay.outer), glm::max(b - n * bay.inner, b + n * bay.outer));
                // Down to 16 m under the walk: a mine far under the wall does not test the bay.
                bay.box = {{lo.x, bay.top - 16.0f, lo.y}, {hi.x, bay.top + 4.0f, hi.y}};
                // A bay over a door, a gate or a weak spot is left out: an open doorway is no breach, and a weak spot
                // has its own test.
                const auto meets = [&](const CastleRoom& o) {
                    return o.min.x < hi.x && o.max.x > lo.x && o.min.z < hi.y && o.max.z > lo.y && o.min.y < bay.top + 4.0f;
                };
                if (std::any_of(out.gates.begin(), out.gates.end(), meets) || std::any_of(out.breaches.begin(), out.breaches.end(), meets)) continue;
                out.bays.push_back(bay);
            }
        }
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
        if (slot.key != key) {
            slot.since = tick;
            ++m_Made[size_t(kind)];
        }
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

    void SiegeCompass::OnOperation(const glm::vec3& lo, const glm::vec3& hi, uint32_t tick, uint8_t player) {
        if (m_BreachDirty.size() != m_Plan.breaches.size()) m_BreachDirty.assign(m_Plan.breaches.size(), 1);
        if (m_BreachOpener.size() != m_Plan.breaches.size()) m_BreachOpener.assign(m_Plan.breaches.size(), 0);
        for (size_t k = 0; k < m_Plan.breaches.size(); ++k)
            if (Meets(m_Plan.breaches[k], lo, hi)) {
                m_BreachDirty[k] = 1;
                if (player != 0) m_BreachOpener[k] = player;
            }
        if (m_BayDirty.size() != m_Plan.bays.size()) {
            m_BayDirty.assign(m_Plan.bays.size(), 0);
            m_BayOpener.assign(m_Plan.bays.size(), 0);
        }
        for (size_t k = 0; k < m_Plan.bays.size(); ++k)
            if (Meets(m_Plan.bays[k].box, lo, hi)) {
                m_BayDirty[k] = 1;
                if (player != 0) m_BayOpener[k] = player;
            }
        if (Meets(m_Plan.plug, lo, hi)) m_PlugDirty = true;
        for (size_t k = 0; k < m_Plan.gates.size(); ++k)
            if (Meets(m_Plan.gates[k], lo, hi)) Put(SiegeMarkKind::Gate, uint8_t(k), 1, Mid(m_Plan.gates[k]), tick + kGateTicks, false, tick);
        if (Meets(m_Plan.mine, lo, hi)) Put(SiegeMarkKind::Digging, 0, 1, Mid(m_Plan.mine), tick + kDigTicks, false, tick);
    }

    void SiegeCompass::OnGateTouch(const glm::vec3& at, uint32_t tick) {
        for (size_t k = 0; k < m_Plan.gates.size(); ++k) {
            const CastleRoom& g = m_Plan.gates[k];
            if (glm::all(glm::greaterThanEqual(at, g.min - kGateReach)) && glm::all(glm::lessThanEqual(at, g.max + kGateReach)))
                Put(SiegeMarkKind::Gate, uint8_t(k), 1, Mid(g), tick + kGateTicks, false, tick);
        }
    }

    void SiegeCompass::OnBell(uint32_t tick) { m_BellUntil = tick + kBellTicks; }

    uint32_t BayLinesThrough(const voxel::World& w, const voxel::MaterialLibrary& m, const WallBay& bay, float floor, uint64_t* voxelsRead) {
        const float vs = w.VoxelSize();
        const int across = std::max(1, int(bay.length / vs)), up = int(1.75f / vs);
        const int depth = int((bay.inner + bay.outer) / vs) + 1;
        uint32_t lines = 0;
        uint64_t reads = 0;
        for (int i = 0; i < across; ++i) {
            const glm::vec2 base = bay.a + bay.along * ((float(i) + 0.5f) * vs);
            for (int j = 0; j < up; ++j) {
                const double y = double(floor) + (double(j) + 0.5) * double(vs);
                bool through = true;
                for (int k = 0; k < depth && through; ++k) {
                    const glm::vec2 p = base + bay.out * (-bay.inner + (float(k) + 0.5f) * vs);
                    const uint8_t id = w.GetVoxel(w.WorldToVoxel(glm::dvec3(p.x, y, p.y)));
                    ++reads;
                    through = id == 0 || (m.Get(voxel::kWorldPalette, id).flags & voxel::kNonColliderFlags) != 0;
                }
                lines += through ? 1u : 0u;
            }
        }
        if (voxelsRead) *voxelsRead += reads;
        return lines;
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
            if (open && !m_BreachOpen[k]) {
                const uint32_t slot = Put(SiegeMarkKind::Breach, uint8_t(k), 1, Mid(m_Plan.breaches[k]), 0, true, tick);
                if (slot < kSiegeMarks && k < m_BreachOpener.size()) m_Marks[slot].opener = m_BreachOpener[k];
            }
            if (!open && m_BreachOpen[k]) Drop((uint64_t(SiegeMarkKind::Breach) << 32) | k);
            m_BreachOpen[k] = open;
        }
        // The wall bays an operation met: the through-line test (a breach is kBreachLines lines through).
        if (m_BayDirty.size() != m_Plan.bays.size()) {
            m_BayDirty.assign(m_Plan.bays.size(), 0);
            m_BayOpener.assign(m_Plan.bays.size(), 0);
        }
        if (m_BayOpen.size() != m_Plan.bays.size()) {
            m_BayOpen.assign(m_Plan.bays.size(), false);
            m_BayFloor.assign(m_Plan.bays.size(), std::numeric_limits<float>::quiet_NaN());
        }
        const size_t firstBay = m_Plan.breaches.size();
        for (size_t k = 0; k < m_Plan.bays.size(); ++k) {
            if (!m_BayDirty[k]) continue;
            m_BayDirty[k] = 0;
            const WallBay& bay = m_Plan.bays[k];
            if (std::isnan(m_BayFloor[k])) {
                // The floor on the inner side of the bay's middle: the first collider under the walk.
                const glm::vec2 mid = bay.a + bay.along * (0.5f * bay.length) - bay.out * (bay.inner + 0.5f);
                const voxel::WorldRayHit hit = world.Raycast(glm::dvec3(mid.x, double(bay.top) + 0.5, mid.y), glm::vec3(0.0f, -1.0f, 0.0f), 64.0f);
                m_BayFloor[k] = hit.hit ? float(hit.position.y) : bay.top - 8.0f;
            }
            ++m_BayTests;
            const bool open = BayLinesThrough(world, materials, bay, m_BayFloor[k], &m_BayVoxels) >= kBreachLines;
            const size_t place = firstBay + k;
            if (place > 255) continue;
            const uint64_t key = (uint64_t(SiegeMarkKind::Breach) << 32) | place;
            if (open && !m_BayOpen[k]) {
                const glm::vec2 mid = bay.a + bay.along * (0.5f * bay.length);
                const uint32_t slot = Put(SiegeMarkKind::Breach, uint8_t(place), 1, mid, 0, true, tick);
                if (slot < kSiegeMarks) m_Marks[slot].opener = m_BayOpener[k];
            }
            if (!open && m_BayOpen[k]) Drop(key);
            m_BayOpen[k] = open;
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
        // [castle-5] The bell: each living attacker inside the curtain, moved every 30 ticks while it rings (the marks of the
        // ring go when it ends; an attacker no longer inside loses its mark at the next move).
        if (tick < m_BellUntil && (tick % 30 == 0 || m_BellUntil - tick == kBellTicks)) {
            uint8_t k = 0;
            for (const glm::vec3& a : attackers) {
                if (k >= kBellMarks) break;
                bool inside = false;
                for (size_t w = 1; w < m_Plan.wards.size(); ++w) inside = inside || m_Plan.wards[w].Holds(a);
                if (inside) Put(SiegeMarkKind::Ward, uint8_t(kBellPlace + k++), 1, glm::floor(glm::vec2(a.x, a.z) + 0.5f), m_BellUntil, false, tick);
            }
            for (; k < kBellMarks; ++k) Drop((uint64_t(SiegeMarkKind::Ward) << 32) | uint64_t(kBellPlace + k));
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
