module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

module vortex.voxel;

namespace vortex::voxel {

    namespace {
        glm::vec2 Front(int turn) {
            switch (turn & 3) {
            case 0: return {1.0f, 0.0f};
            case 1: return {0.0f, 1.0f};
            case 2: return {-1.0f, 0.0f};
            default: return {0.0f, -1.0f};
            }
        }
        /// The yaw (sim::YawRadians) that looks along `d`: a figure at yaw 0 looks along -z.
        float YawOf(glm::vec2 d) { return std::atan2(-d.x, -d.y); }
        glm::vec2 Unit(glm::vec2 d, glm::vec2 fallback) {
            const float l = glm::length(d);
            return l > 1.0e-3f ? d / l : fallback;
        }
        glm::vec3 At(glm::vec2 xz, float y) { return {xz.x, y, xz.y}; }

        Villager Make(std::string id, glm::vec3 home, glm::vec3 away, glm::vec2 look, uint32_t index) {
            Villager v;
            v.id = std::move(id);
            v.home = home;
            v.away = away;
            v.homeYaw = YawOf(look);
            v.seed = index * 2654435761u + 977u;
            return v;
        }
    }

    std::vector<Villager> PlanVillagers(const LandStructures& structures) {
        std::vector<Villager> out;
        const LandStructureSite* market = nullptr;
        for (const LandStructureSite& s : structures.sites)
            if (s.kind == LandStructureKind::Market) market = &s;
        if (market == nullptr) return out;
        const glm::vec2 plaza = market->at;
        auto doorVillager = [&](const LandStructureSite& s, const char* id) {
            const glm::vec2 door(s.plan.walkFrom.x, s.plan.walkFrom.z);
            const glm::vec2 out2 = Unit(door - s.at, Front(s.turn));
            const glm::vec2 side(-out2.y, out2.x);
            const glm::vec2 home = door + out2 * 1.0f;
            const glm::vec2 away = door + out2 * 2.5f + side * 3.0f;
            out.push_back(Make(id, At(home, s.plan.walkFrom.y), At(away, s.plan.walkFrom.y), out2, static_cast<uint32_t>(out.size())));
        };
        for (const LandStructureSite& s : structures.sites)
            if (s.group == LandStructureGroup::Village && s.kind == LandStructureKind::Smithy) {
                doorVillager(s, "smith");
                break;
            }
        for (const LandStructureSite& s : structures.sites)
            if (s.group == LandStructureGroup::Village && s.kind == LandStructureKind::Longhouse) {
                doorVillager(s, "innkeeper");
                break;
            }
        // The traders in front of the market's stalls (the stalls stand at u = -6.5, v = -4, 0, 4), facing the plaza.
        {
            auto W = [&](float u, float v) {
                const glm::vec2 f = Front(market->turn);
                const glm::vec2 side(-f.y, f.x);
                return market->at + f * u + side * v;
            };
            const glm::vec2 f = Front(market->turn);
            const float y = market->ground;
            out.push_back(Make("trader_1", At(W(-5.0f, -4.0f), y), At(W(-5.0f, -1.5f), y), f, static_cast<uint32_t>(out.size())));
            out.push_back(Make("trader_2", At(W(-5.0f, 4.0f), y), At(W(-4.25f, 1.5f), y), f, static_cast<uint32_t>(out.size())));
        }
        // The guard on the village side of the nearest gate (a gate of the village ring, or a lone village gate), else at
        // the plaza's edge.
        bool haveGate = false;
        glm::vec2 gateAt(0.0f);
        float gateGround = 0.0f;
        const auto consider = [&](glm::vec2 at, float ground) {
            if (!haveGate || glm::length(at - plaza) < glm::length(gateAt - plaza)) {
                haveGate = true;
                gateAt = at;
                gateGround = ground;
            }
        };
        for (const LandStructureSite& s : structures.sites) {
            if (s.group != LandStructureGroup::Village) continue;
            if (s.kind == LandStructureKind::VillageGate) consider(s.at, s.ground);
            for (const glm::vec3& g : s.gates) consider({g.x, g.z}, g.y);
        }
        if (haveGate) {
            const glm::vec2 in = Unit(plaza - gateAt, {1.0f, 0.0f});
            const glm::vec2 side(-in.y, in.x);
            out.push_back(Make("guard", At(gateAt + in * 2.5f + side * 1.5f, gateGround), At(gateAt + in * 6.0f - side * 1.5f, gateGround), -in,
                               static_cast<uint32_t>(out.size())));
        } else {
            const glm::vec2 f = Front(market->turn);
            out.push_back(Make("guard", At(plaza + f * 7.0f, market->ground), At(plaza + f * 7.0f + glm::vec2(-f.y, f.x) * 4.0f, market->ground), f,
                               static_cast<uint32_t>(out.size())));
        }
        // 2 villagers at the house doors nearest the market.
        std::vector<const LandStructureSite*> houses;
        for (const LandStructureSite& s : structures.sites)
            if (s.group == LandStructureGroup::Village && s.kind == LandStructureKind::House && s.plan.walkFrom != glm::vec3(0.0f)) houses.push_back(&s);
        std::stable_sort(houses.begin(), houses.end(), [&](const LandStructureSite* a, const LandStructureSite* b) {
            return glm::length(a->at - plaza) < glm::length(b->at - plaza);
        });
        for (size_t i = 0; i < houses.size() && i < 2; ++i) {
            const LandStructureSite& s = *houses[i];
            const glm::vec2 door(s.plan.walkFrom.x, s.plan.walkFrom.z);
            const glm::vec2 out2 = Unit(door - s.at, Front(s.turn));
            const glm::vec2 toPlaza = Unit(plaza - door, out2);
            const glm::vec2 home = door + out2 * 1.0f;
            out.push_back(Make(i == 0 ? "villager_1" : "villager_2", At(home, s.plan.walkFrom.y), At(home + toPlaza * 4.0f, s.plan.walkFrom.y), out2,
                               static_cast<uint32_t>(out.size())));
        }
        if (out.size() > kMaxVillagers) out.resize(kMaxVillagers);
        return out;
    }

    std::vector<Villager> PlanCastleFolk(const FortPlan& plan) {
        std::vector<Villager> out;
        if (!plan.placed) return out;
        // The rooms' design metres (FortFramePoint), the room that must exist, and the direction a person looks at home.
        struct Folk {
            const char* id;
            const char* room;
            glm::vec3 home, away;
            glm::vec2 look;
        };
        static constexpr Folk kFolk[] = {
            {"castle_prisoner", "jail", {99.0f, 7.0f, 37.0f}, {100.0f, 7.0f, 38.5f}, {0.0f, 1.0f}},
            {"castle_chaplain", "chapel", {76.0f, 4.0f, 40.5f}, {78.0f, 4.0f, 40.5f}, {-1.0f, 0.0f}},
            {"castle_scholar", "tower-library", {42.0f, 8.4f, 38.5f}, {43.5f, 8.4f, 35.5f}, {0.0f, 1.0f}},
            {"castle_peddler", "market", {65.25f, 0.0f, 16.75f}, {68.5f, 0.0f, 16.75f}, {-1.0f, 0.0f}},
        };
        for (const Folk& f : kFolk) {
            if (out.size() >= kMaxCastleFolk || FindFortRoom(plan, f.room) == nullptr) continue;
            const glm::vec3 home = FortFramePoint(plan, f.home), towards = FortFramePoint(plan, f.home + 0.25f * glm::vec3(f.look.x, 0.0f, f.look.y));
            const glm::vec2 look = 4.0f * glm::vec2(towards.x - home.x, towards.z - home.z);
            // The seeds follow the village's 8 (indices 8-11), so no castle person keeps step with a villager.
            out.push_back(Make(f.id, home, FortFramePoint(plan, f.away), look, static_cast<uint32_t>(kMaxVillagers + out.size())));
        }
        return out;
    }

    VillagerPose VillagerAt(const Villager& v, uint32_t tick) {
        const uint32_t standHome = 240u + (v.seed % 5u) * 60u;          // 4-8 s
        const uint32_t standAway = 180u + ((v.seed / 5u) % 4u) * 60u;   // 3-6 s
        const glm::vec2 a(v.home.x, v.home.z), b(v.away.x, v.away.z);
        const float distance = glm::length(b - a);
        const uint32_t walk = std::max<uint32_t>(1u, static_cast<uint32_t>(distance / 1.2f * 60.0f));
        const uint32_t period = standHome + walk + standAway + walk;
        uint32_t t = (tick + v.seed % period) % period;
        VillagerPose p;
        const glm::vec2 dir = distance > 1.0e-3f ? (b - a) / distance : glm::vec2(0.0f, -1.0f);
        if (t < standHome) {
            p.position = v.home;
            p.yaw = v.homeYaw;
            return p;
        }
        t -= standHome;
        if (t < walk) {
            const float s = static_cast<float>(t) / static_cast<float>(walk);
            p.position = glm::mix(v.home, v.away, s);
            p.yaw = YawOf(dir);
            p.walking = true;
            return p;
        }
        t -= walk;
        if (t < standAway) {
            p.position = v.away;
            p.yaw = YawOf(dir) + 1.2f;   // a look to the side
            return p;
        }
        t -= standAway;
        const float s = static_cast<float>(t) / static_cast<float>(walk);
        p.position = glm::mix(v.away, v.home, s);
        p.yaw = YawOf(-dir);
        p.walking = true;
        return p;
    }

    std::vector<GoblinHome> PlanGoblins(const LandStructures& structures, glm::vec3* middle) {
        std::vector<GoblinHome> out;
        const LandStructureSite* dungeon = nullptr;
        for (const LandStructureSite& s : structures.sites)
            if (s.kind == LandStructureKind::GoblinDungeon) dungeon = &s;
        if (dungeon == nullptr) return out;
        if (!dungeon->homes.empty()) {
            // A mine names its homes, the chief's last. The middle is that of the box round them and the way in: the set's
            // interest and its empty radius (sim::GoblinRules) are measured from it.
            glm::vec3 lo = dungeon->plan.walkFrom, hi = lo;
            for (const glm::vec3& h : dungeon->homes) {
                lo = glm::min(lo, h);
                hi = glm::max(hi, h);
                if (out.size() < kMaxGoblins) out.push_back({h, &h == &dungeon->homes.back()});
            }
            if (middle != nullptr) *middle = 0.5f * (lo + hi);
            return out;
        }
        if (dungeon->plan.walkTargets.empty()) return out;
        const std::vector<glm::vec3>& rooms = dungeon->plan.walkTargets;
        glm::vec3 sum(0.0f);
        for (const glm::vec3& r : rooms) sum += r;
        if (middle != nullptr) *middle = sum / static_cast<float>(rooms.size());
        for (size_t r = 0; r < rooms.size(); ++r) {
            const bool last = r + 1 == rooms.size();
            const int count = r == 0 ? 1 : last ? 3 : 2;
            for (int k = 0; k < count && out.size() < kMaxGoblins; ++k) {
                const float angle = 0.7f + 2.1f * static_cast<float>(k) + static_cast<float>(r);
                const float radius = k == 0 && last ? 0.0f : 1.4f;
                out.push_back({rooms[r] + glm::vec3(std::cos(angle) * radius, 0.0f, std::sin(angle) * radius), last && k == 0});
            }
        }
        return out;
    }
}
