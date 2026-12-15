module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>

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
        questsDirty = false;
        questSavedTick = Tick();
        ++questStats.saves;
        if (!questStore.Save(settings.questFile)) questFileOk = false;   // said once; the progress lives on in memory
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
                ++questStats.steps;
                NoteQuests(p, p.player->quests.Step(questPlan, in));
            }
        }
        if (questsDirty && tick - questSavedTick >= kQuestSaveTicks) SaveQuests();
    }

    bool Server::Impl::UseBoard(Peer& p, const glm::dvec3& eye, const glm::vec3& dir) {
        if (!sim::AimsAtBoard(questPlan, eye, dir)) return false;
        ++questStats.boardUses;
        NoteQuests(p, p.player->quests.UseBoard(questPlan));
        return true;
    }

    std::string Server::QuestLine() const {
        const Impl& s = *m_Impl;
        if (s.questPlan.Empty()) return {};
        const Impl::QuestServerStats& q = s.questStats;
        return std::format("Quest: server: {} quests, {} steps tested, board used {} times, {} quests done, {} messages, {} names kept, {} file writes", s.questPlan.quests.size(),
                           q.steps, q.boardUses, q.done, q.sent, s.questStore.Size(), q.saves);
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
