module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>

module vortex.sim;

import vortex.voxel;

namespace vortex::sim {

    namespace {
        float YawToward(glm::vec2 d) { return std::atan2(-d.x, -d.y); }

        uint32_t RestTicks(const voxel::SmugglerStop& stop, const GangRouteRules& r) { return stop.camp ? r.campTicks : r.lookoutTicks; }

        glm::vec2 TrailWay(const voxel::SmugglerRoute& route, float along) {
            const glm::vec3 d = GangTrailAt(route, along + 1.0f) - GangTrailAt(route, along - 1.0f);
            const float l = glm::length(glm::vec2(d.x, d.z));
            return l > 1.0e-4f ? glm::vec2(d.x, d.z) / l : glm::vec2(1.0f, 0.0f);
        }

        /// Where the gang's member `index` (MakeGang's order) belongs, and the way it looks: in file on the trail with the
        /// lookout ahead, in an arc round a camp's fire with the open side free, round the lookout at a lookout.
        struct Post {
            glm::vec3 at{0.0f};
            glm::vec2 look{1.0f, 0.0f};
        };
        Post PostOf(const voxel::SmugglerRoute& route, const GangPlace& place, size_t index) {
            Post post;
            if (!place.resting || place.gathering) {
                constexpr std::array<float, 6> kFile = {0.0f, -1.8f, -3.6f, 7.0f, -5.4f, -7.2f};
                const float offset = kFile[std::min<size_t>(index, 5)] / std::max(route.step, 0.1f);
                const glm::vec2 way = TrailWay(route, place.along + offset);
                const glm::vec2 side = glm::vec2(-way.y, way.x) * ((index & 1u) != 0 ? 0.35f : -0.35f);
                post.at = GangTrailAt(route, place.along + offset) + glm::vec3(side.x, 0.0f, side.y);
                post.look = way;
                return post;
            }
            const voxel::SmugglerStop& stop = route.stops[place.stop];
            const glm::vec2 front = stop.camp ? -stop.facing : stop.facing, side(-front.y, front.x);
            glm::vec2 o(0.0f);
            if (stop.camp) {
                // x toward the trail's side: 35, 85 and 135 degrees to the left and the right of it, 2.6 m from the fire.
                constexpr std::array<glm::vec2, 6> kRing = {{{0.2266f, 2.5901f}, {2.1298f, 1.4913f}, {0.2266f, -2.5901f},
                                                             {2.1298f, -1.4913f}, {-1.8385f, 1.8385f}, {-1.8385f, -1.8385f}}};
                o = kRing[std::min<size_t>(index, 5)];
                post.look = -(front * o.x + side * o.y);
            } else {
                constexpr std::array<glm::vec2, 6> kWatch = {{{0.0f, 0.0f}, {-0.6f, 1.6f}, {-0.6f, -1.6f}, {1.8f, 0.5f}, {-2.0f, 0.9f}, {-2.0f, -0.9f}}};
                o = kWatch[std::min<size_t>(index, 5)];
                post.look = stop.facing;
            }
            const glm::vec2 at = front * o.x + side * o.y;
            post.at = stop.middle + glm::vec3(at.x, 0.0f, at.y);
            return post;
        }

        void PostGang(GoblinSet& gang, GangState& state, const voxel::SmugglerRoute& route, const GangPlace& place) {
            state.camp = place.at;
            gang.middle = place.at;
            state.resting = place.resting && !place.gathering;
            for (size_t i = 0; i < gang.goblins.size(); ++i) {
                const Post post = PostOf(route, place, i);
                gang.goblins[i].home = post.at;
                if (i < state.look.size()) state.look[i] = YawToward(post.look);
            }
        }

        /// The floor under a post: the voxels may stand over or under the map's ground there.
        bool PostFloor(const FoeGround& ground, glm::vec3& at) {
            float floor = 0.0f;
            if (!ground.Loaded(at) || !ground.Floor({at.x, at.z}, at.y + 3.0f, at.y - 6.0f, floor)) return false;
            at.y = floor;
            return true;
        }

        float NearestPlayer(std::span<const GoblinTarget> players, const glm::vec3& at) {
            float best = 1.0e9f;
            for (const GoblinTarget& p : players) best = std::min(best, glm::length(glm::vec2(p.feet.x - at.x, p.feet.z - at.z)));
            return best;
        }

        /// Every member whole and calm; its counters for the clients' animation go on.
        void Renew(GoblinSet& gang, GangState& state, uint32_t tick) {
            for (Goblin& g : gang.goblins) {
                Goblin whole;
                whole.id = g.id;
                whole.kind = g.kind;
                whole.home = whole.feet = g.home;
                whole.maxHealth = whole.health = GangDef(g.kind).health;
                whole.attackSeq = g.attackSeq;
                whole.hitSeq = g.hitSeq;
                whole.stateTick = tick;
                g = whole;
            }
            state.leaderDown = false;
            state.alertTarget = 0;
            state.nextHorn = 0;
            state.rallyUntil = 0;
        }

        void Park(GangRover& rover, GoblinSet& gang, GangState& state, uint32_t tick) {
            rover.present = false;
            rover.parkedTick = tick;
            rover.behind = 0;
            rover.nextTry = tick + 1;
            ++rover.parked;
            state.areas.clear();
            state.alertTarget = 0;
            for (Goblin& g : gang.goblins) {
                g.moving = false;
                g.action = GoblinAction::None;
                g.target = 0;
                if (g.state == GoblinState::Dead) g.gone = true;
                else g.state = GoblinState::Idle;
            }
        }
    }

    glm::vec3 GangTrailAt(const voxel::SmugglerRoute& route, float along) {
        const float n = static_cast<float>(route.points.size());
        along -= std::floor(along / n) * n;
        const size_t k = std::min(static_cast<size_t>(along), route.points.size() - 1);
        const float t = along - static_cast<float>(k);
        return glm::mix(route.points[k], route.points[(k + 1) % route.points.size()], t);
    }

    uint32_t GangRoundTicks(const voxel::SmugglerRoute& route, const GangRouteRules& r) {
        if (route.Empty()) return 0;
        uint32_t ticks = static_cast<uint32_t>(route.points.size()) * r.ticksPerPoint;
        for (const voxel::SmugglerStop& s : route.stops) ticks += RestTicks(s, r);
        return ticks;
    }

    uint32_t GangStopClock(const voxel::SmugglerRoute& route, uint32_t stop, const GangRouteRules& r) {
        // The round starts with the first stop's rest, wherever its point lies.
        uint32_t clock = (route.stops[stop].point - route.stops[0].point) * r.ticksPerPoint;
        for (uint32_t k = 0; k < stop; ++k) clock += RestTicks(route.stops[k], r);
        return clock;
    }

    GangPlace GangPlaceAt(const voxel::SmugglerRoute& route, uint32_t clock, const GangRouteRules& r) {
        clock %= GangRoundTicks(route, r);
        const uint32_t count = static_cast<uint32_t>(route.stops.size());
        GangPlace place;
        for (uint32_t k = 0; k < count; ++k) {
            const uint32_t start = GangStopClock(route, k, r), leaves = start + RestTicks(route.stops[k], r);
            const uint32_t end = k + 1 < count ? GangStopClock(route, k + 1, r) : GangRoundTicks(route, r);
            if (clock >= end) continue;
            place.resting = clock < leaves;
            place.gathering = place.resting && leaves - clock <= std::min(r.gatherTicks, RestTicks(route.stops[k], r) / 2);
            place.stop = place.resting ? k : (k + 1) % count;
            place.along = static_cast<float>(route.stops[k].point);
            if (!place.resting) place.along += static_cast<float>(clock - leaves) / static_cast<float>(r.ticksPerPoint);
            const float n = static_cast<float>(route.points.size());
            if (place.along >= n) place.along -= n;
            break;
        }
        place.at = GangTrailAt(route, place.along);
        return place;
    }

    GangRules RovingGangRules() {
        GangRules r;
        r.emptyRadius = 130.0f;
        r.respawnTicks = UINT32_MAX;
        return r;
    }

    void SetGangClock(GangRover& rover, const voxel::SmugglerRoute& route, uint32_t clock, uint32_t tick, const GangRouteRules& r) {
        const uint32_t round = GangRoundTicks(route, r);
        if (round == 0) return;
        rover.delay = (tick % round + round - clock % round) % round;
    }

    GangRoverEvent StepGangRover(GangRover& rover, GoblinSet& gang, GangState& state, const voxel::SmugglerRoute& route, const voxel::World* world,
                                 std::span<const GoblinTarget> players, uint32_t tick, const GangRouteRules& r) {
        const uint32_t round = GangRoundTicks(route, r);
        if (round == 0 || gang.goblins.empty()) return GangRoverEvent::None;
        const auto hold = [&] {
            rover.delay = (rover.delay + 1) % round;
            ++rover.held;
        };
        GangPlace place = GangPlaceAt(route, rover.Clock(tick, round), r);
        state.roving = true;

        // The defeat: the leader or every member fell.
        bool leader = false;
        size_t living = 0;
        for (const Goblin& g : gang.goblins) {
            if (g.state == GoblinState::Dead) continue;
            ++living;
            leader = leader || g.kind == FoeKind::Leader;
        }
        if (!rover.defeated && (!leader || living == 0)) {
            rover.defeated = true;
            rover.defeatTick = tick;
            hold();
            return GangRoverEvent::Defeated;
        }
        if (rover.defeated) {
            hold();
            bool clear = tick - rover.defeatTick >= r.reformTicks;
            if (clear && rover.present)
                for (const Goblin& g : gang.goblins) clear = clear && (g.gone || NearestPlayer(players, g.feet) >= r.reformClear);
            if (clear) {
                // The camp farthest from every player (the first of equals).
                uint32_t best = 0;
                float farthest = -1.0f;
                for (uint32_t k = 0; k < route.stops.size(); ++k) {
                    const float d = NearestPlayer(players, route.stops[k].middle);
                    if (!route.stops[k].camp || d <= farthest) continue;
                    farthest = d;
                    best = k;
                }
                if (farthest >= r.reformClear) {
                    if (rover.present) Park(rover, gang, state, tick);
                    SetGangClock(rover, route, GangStopClock(route, best, r), tick, r);
                    PostGang(gang, state, route, GangPlaceAt(route, rover.Clock(tick, round), r));
                    Renew(gang, state, tick);
                    rover.defeated = false;
                    rover.parkedTick = tick;
                    ++rover.reformed;
                    return GangRoverEvent::Reformed;
                }
            }
        }

        const float nearest = NearestPlayer(players, place.at);
        if (!rover.present) {
            if (rover.defeated) return GangRoverEvent::None;
            if (tick - rover.parkedTick >= r.healTicks) {
                const bool hurt = std::any_of(gang.goblins.begin(), gang.goblins.end(), [](const Goblin& g) { return g.scaled || g.health < g.maxHealth; });
                if (hurt) {
                    Renew(gang, state, tick);
                    ++rover.healed;
                }
                rover.parkedTick = tick;
            }
            if (world == nullptr || nearest > r.materialise || tick < rover.nextTry) return GangRoverEvent::None;
            rover.nextTry = tick + r.retryTicks;
            PostGang(gang, state, route, place);
            const FoeGround ground(*world);
            glm::vec3 middle = place.at;
            if (!PostFloor(ground, middle)) return GangRoverEvent::None;
            for (Goblin& g : gang.goblins)
                if (g.state != GoblinState::Dead && !PostFloor(ground, g.home)) return GangRoverEvent::None;
            for (size_t i = 0; i < gang.goblins.size(); ++i) {
                Goblin& g = gang.goblins[i];
                g.feet = g.home;
                g.stateTick = tick;
                if (i < state.look.size()) g.yaw = state.look[i];
            }
            state.camp.y = gang.middle.y = middle.y;
            rover.present = true;
            rover.behind = 0;
            ++rover.materialised;
            return GangRoverEvent::Materialised;
        }
        if (world == nullptr || nearest > r.park) {
            Park(rover, gang, state, tick);
            return GangRoverEvent::Parked;
        }
        if (rover.defeated) return GangRoverEvent::None;

        // The clock waits for a fight, for the way back from one, and on the march for a member that trails (at a stop it
        // has the rest to come in).
        bool fights = false, returns = false;
        float gap = 0.0f;
        const auto away = [](const Goblin& g) { return glm::length(glm::vec2(g.feet.x - g.home.x, g.feet.z - g.home.z)); };
        for (const Goblin& g : gang.goblins) {
            if (g.state == GoblinState::Dead) continue;
            fights = fights || (g.state != GoblinState::Idle && g.state != GoblinState::Return);
            returns = returns || g.state == GoblinState::Return;
            if (g.state == GoblinState::Return || !place.resting) gap = std::max(gap, away(g));
        }
        if (fights || returns || gap > r.lag) {
            hold();
            place = GangPlaceAt(route, rover.Clock(tick, round), r);
            if (fights || rover.behind == 0 || gap < rover.gap - 0.5f) {
                rover.gap = gap;
                rover.behind = 0;
            }
            if (!fights && ++rover.behind >= r.stuckTicks) {
                const FoeGround ground(*world);
                for (Goblin& g : gang.goblins) {
                    glm::vec3 at = g.home;
                    if (g.state == GoblinState::Dead || (g.state != GoblinState::Return && away(g) <= r.lag) || !PostFloor(ground, at)) continue;
                    g.feet = at;
                    g.state = GoblinState::Idle;
                    g.stateTick = tick;
                }
                rover.behind = 0;
            }
        } else {
            rover.behind = 0;
        }
        PostGang(gang, state, route, place);
        return GangRoverEvent::None;
    }

    std::string DescribeGangPlace(const voxel::SmugglerRoute& route, const GangPlace& place) {
        if (route.Empty()) return "no trail";
        const std::string stop = std::format("{} {} of {}", route.stops[place.stop].camp ? "camp" : "lookout", place.stop + 1, route.stops.size());
        if (place.resting) return "at " + stop;
        return std::format("on the trail to {}, {:.0f} m along", stop, place.along * route.step);
    }
}
