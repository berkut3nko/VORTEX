module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: quests ([pz-3], docs/design/puzzles.md "Quests and progress"). The server alone moves a player's book: from
// the feet and the seals every kQuestStepTicks, and from a use of the tally board. Each change goes to its player as a
// QuestState and, under the player's name, into the quest file.
namespace vortex::net {
    using namespace detail;

    namespace {
        constexpr uint32_t kQuestStepTicks = 6;
        constexpr uint32_t kQuestSaveTicks = 120;   ///< at most one write of the file in so many ticks
        constexpr uint32_t kQuestRetryTicks = 3600;
        constexpr float kCarriedMetres = 4.0f;      ///< a crate farther from its carrier was left behind by a teleport
    }

    void Server::Impl::StartQuests(const voxel::LandStructures& structures) {
        questPlan = sim::MakeQuestPlan(structures);
        if (questPlan.Empty()) return;
        Log::Info("Quest: server: {} quests, the tally board at ({:.1f}, {:.1f}, {:.1f}) m", questPlan.quests.size(), questPlan.boardAt.x, questPlan.boardAt.y,
                  questPlan.boardAt.z);
    }

    void Server::Impl::LoadQuests() {
        if (settings.questFile.empty()) return;
        questFileOk = questStore.Load(settings.questFile);   // a file that cannot be read is never written over
        Log::Info("Quest: server: {} names in {}{}", questStore.Size(), settings.questFile, questFileOk ? "" : ", which is not written");
    }

    void Server::Impl::SaveQuests() {
        if (!questsDirty || !questFileOk) return;
        questSavedTick = Tick();
        questsDirty = !questStore.Save(settings.questFile);   // a write that failed is tried again later and at the end
        questSaveWait = questsDirty ? kQuestRetryTicks : kQuestSaveTicks;
        questStats.saves += questsDirty ? 0u : 1u;
    }

    void Server::Impl::PlanSealQuests() {
        std::erase_if(questPlan.quests, [](const sim::Quest& q) { return q.id > sim::kSealQuestBase; });
        for (const sim::PuzzlePlacement& p : puzzlePlan)
            for (const sim::PuzzleDeviceSpec& d : p.t.devices) {
                if (d.kind != scene::MechanismKind::Seal) continue;
                std::string name = p.t.name;
                for (char& c : name) c = c == '-' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                if (!sim::AddSealQuest(questPlan, p.key, std::move(name), glm::vec3(d.middle))) Log::Warn("Quest: server: site {} gives no tally", p.key);
                break;
            }
    }

    void Server::Impl::QuestJoin(Peer& p, const std::string& name) {
        Player& pl = *p.player;
        pl.name = sim::ValidPlayerName(name) ? name : std::string();
        if (const std::vector<sim::QuestState>* kept = questStore.Find(pl.name)) pl.quests.Load(*kept);
        SendQuests(p);
        if (!questPlan.Empty()) SendRoster();   // the looks: a session with no fight and no zones sends no other roster at a join
    }

    void Server::Impl::SendQuests(Peer& p) {
        QuestState m;
        for (const sim::QuestState& s : p.player->quests.States())   // the file may hold quests this server does not give
            if (m.quests.size() < sim::kMaxQuests && questPlan.Find(s.id)) m.quests.push_back(s);
        if (m.quests.empty()) return;
        ++questStats.sent;
        Send(p.id, Channel::Events, Encode(m));
    }

    void Server::Impl::NoteQuests(Peer& p, std::span<const sim::QuestEvent> events) {
        bool changed = false;
        for (const sim::QuestEvent& e : events) {
            const sim::Quest* q = questPlan.Find(e.quest);
            const size_t steps = q ? q->steps.size() : 0;
            switch (e.kind) {
                case sim::QuestEvent::Kind::Step:
                    changed = true;
                    Log::Info("Quest: server: slot {} quest {}: step {} of {}", p.slot, e.quest, e.step, steps);
                    break;
                case sim::QuestEvent::Kind::Done:
                    changed = true;
                    ++questStats.done;
                    if (q != nullptr && q->steps.back().kind == sim::QuestStepKind::Reach) SendRoster();   // it may have changed the look
                    Log::Info("Quest: server: slot {} quest {}: done, {} tallies", p.slot, e.quest, p.player->quests.Tallies());
                    break;
                case sim::QuestEvent::Kind::TrialStarted: Log::Info("Quest: server: slot {} quest {}: the trial runs", p.slot, e.quest); break;
                case sim::QuestEvent::Kind::TrialFailed: Log::Info("Quest: server: slot {} quest {}: the trial's time is over", p.slot, e.quest); break;
            }
        }
        if (!changed) return;
        SendQuests(p);
        if (questStore.Put(p.player->name, p.player->quests.States())) questsDirty = !settings.questFile.empty();
    }

    void Server::Impl::StepQuests() {
        if (questPlan.Empty()) return;
        const uint32_t tick = Tick();
        if (tick % kQuestStepTicks == 3) {
            StepGoods();
            const auto alive = [&](const Peer& p) {
                return p.joined && p.player && !(Lives() && (fight.fighters[p.slot].dead || !fight.fighters[p.slot].spawned));
            };
            std::vector<glm::vec3> mates;
            for (const uint8_t slot : peerTable.joinedSlots) {
                Peer& p = *peerTable.slotPeer[slot];
                if (!alive(p)) continue;
                mates.clear();
                if (const sim::Party* party = parties.PartyOf(p.slot))
                    for (const uint8_t m : party->members)
                        if (const Peer* other = m == p.slot ? nullptr : PlayerPeer(m); other && alive(*other)) mates.push_back(other->player->state.position);
                sim::QuestInput in;
                in.tick = tick;
                in.feet = p.player->state.position;
                in.mates = mates;
                in.sealOpen = [this](uint32_t site) { return PuzzleSolved(site); };
                in.bounty = std::exchange(p.player->bounty, false);
                const uint32_t crate = GoodsHeldBy(p);
                in.goods = crate != 0;
                ++questStats.steps;
                const std::vector<sim::QuestEvent> events = p.player->quests.Step(questPlan, in);
                NoteQuests(p, events);
                for (const sim::QuestEvent& e : events) {
                    const sim::Quest* q = e.kind == sim::QuestEvent::Kind::Done ? questPlan.Find(e.quest) : nullptr;
                    if (q == nullptr || q->steps.back().kind != sim::QuestStepKind::Deliver) continue;
                    ZoneScope scope(*this, ZoneOf(p));
                    LetGo(p);
                    DespawnNetId(crate);
                    goods.erase(crate);
                    ++goodsDelivered;
                }
            }
        }
        if (questsDirty && tick - questSavedTick >= questSaveWait) SaveQuests();
    }

    void Server::Impl::LeaderFell(const glm::vec3& at) {
        // Windows of several sim zones may hold the place: the crates lie in the zone of those who fought there.
        goodsZone = 0;
        float nearest = sim::kBountyMetres;
        for (const uint8_t slot : peerTable.joinedSlots) {
            Peer& p = *peerTable.slotPeer[slot];
            if (!p.joined || !p.player) continue;
            const float away = glm::length(p.player->state.position - at);
            if (away > sim::kBountyMetres) continue;
            if (goodsZone == 0 || away < nearest) {
                goodsZone = p.zoneId;
                nearest = away;
            }
            if (!p.player->struckGang || (Lives() && fight.fighters[slot].dead)) continue;
            p.player->bounty = true;
            Log::Info("Quest: server: slot {} has the bounty on the smugglers' leader", slot);
        }
        goodsFall = at;
    }

    void Server::Impl::StepGoods() {
        const uint32_t tick = Tick();
        if (goodsFall) {
            const glm::vec3 at = *goodsFall;
            const uint32_t before = goodsDropped;
            goodsFall.reset();
            Zone* z = ZoneById(goodsZone);
            if (z == nullptr) z = FoeZone(at);
            if (z != nullptr && !failed) {
                ZoneScope scope(*this, *z);
                if (!crateModel) crateModel = sim::CrateModel(zone->simulation->WorldMaterialIds(), sim::PlaygroundScale(zone->simulation->World().VoxelSize()));
                for (const glm::dvec3& corner : sim::GoodsSpots(zone->simulation->World(), at, crateModel->Volume().Size()))
                    if (const uint32_t netId = SpawnCrateAt(corner, nullptr); netId != 0) {
                        goods[netId] = tick + sim::kGoodsTicks;
                        ++goodsDropped;
                    }
            }
            Log::Info("Quest: server: {} crates of goods lie at ({:.1f}, {:.1f}, {:.1f}) m", goodsDropped - before, at.x, at.y, at.z);
        }
        if (goods.empty()) return;
        for (const uint8_t slot : peerTable.joinedSlots)
            if (Peer& p = *peerTable.slotPeer[slot]; p.joined && p.player)
                if (const uint32_t held = GoodsHeldBy(p); held != 0) goods[held] = tick + sim::kGoodsTicks;
        std::vector<uint32_t> old;
        for (const auto& [netId, end] : goods)
            if (tick >= end) old.push_back(netId);
        for (const uint32_t netId : old) {
            goods.erase(netId);
            DespawnNetId(netId);
        }
    }

    uint32_t Server::Impl::GoodsHeldBy(Peer& p) {
        if (goods.empty() || p.player->held == scene::kNoEntity) return 0;
        const scene::Scene& scene = ZoneOf(p).simulation->Scene();
        const scene::Entity held = p.player->held;
        if (!scene.IsValid(held) || !scene.TryGet<scene::Held>(held)) return 0;
        const scene::NetId* id = scene.TryGet<scene::NetId>(held);
        return id != nullptr && goods.contains(id->value) ? id->value : 0;
    }

    void Server::Impl::MoveGoods(uint32_t netId, Zone& from, Zone& to, const glm::vec3* carrier) {
        const auto kept = goods.find(netId);
        if (kept == goods.end()) return;
        const uint32_t end = kept->second;
        goods.erase(kept);
        const glm::vec3 half = 0.5f * glm::vec3(crateModel->Volume().Size()) * zone->simulation->World().VoxelSize();
        glm::vec3 middle(0.0f);
        {
            ZoneScope scope(*this, from);
            const scene::Entity crate = EntityOf(netId);
            if (crate == scene::kNoEntity) return;
            const math::Transform& t = zone->simulation->Scene().TryGet<scene::Transform>(crate)->current;
            middle = t.position + t.rotation * half;
            sim::Despawn(*zone->simulation, crate, scene::DespawnReason::Destroyed);
            DrainDespawns();
        }
        if (failed) return;
        ZoneScope scope(*this, to);
        // Both zones hold the same voxels: the place of the crate is free in the new one too. A carrier who was put far
        // away has it near the feet, or at the feet where there is no free ground.
        glm::dvec3 corner(middle - half);
        if (carrier != nullptr && glm::length(middle - *carrier) > kCarriedMetres) {
            const std::vector<glm::dvec3> spots = sim::GoodsSpots(zone->simulation->World(), *carrier, crateModel->Volume().Size());
            corner = spots.empty() ? glm::dvec3(*carrier - glm::vec3(half.x, 0.0f, half.z)) : spots.front();
        }
        if (const uint32_t made = SpawnCrateAt(corner, nullptr); made != 0) goods[made] = end;
        else Log::Warn("Quest: server: a crate of goods is lost between zone {} and zone {}", from.id, to.id);
    }

    void Server::Impl::UseBoard(Peer& p) {
        ++questStats.boardUses;
        NoteQuests(p, p.player->quests.UseBoard(questPlan));
    }

    std::string Server::QuestLine() const {
        const Impl& s = *m_Impl;
        if (s.questPlan.Empty()) return {};
        const Impl::QuestServerStats& q = s.questStats;
        return std::format("Quest: server: {} quests, {} steps tested, board used {} times, {} quests done, {} messages, {} names kept, {} file writes, {} crates of goods dropped, {} delivered",
                           s.questPlan.quests.size(), q.steps, q.boardUses, q.done, q.sent, s.questStore.Size(), q.saves, s.goodsDropped, s.goodsDelivered);
    }

    const sim::QuestPlan& Server::Quests() const { return m_Impl->questPlan; }

    void Server::SetQuests(sim::QuestPlan plan) {
        m_Impl->questPlan = std::move(plan);
        m_Impl->PlanSealQuests();
    }

    std::vector<sim::QuestState> Server::QuestsOf(uint8_t slot) const {
        const Peer* p = m_Impl->PlayerPeer(slot);
        return p ? p->player->quests.States() : std::vector<sim::QuestState>{};
    }
}
