module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

module vortex.sim;

namespace vortex::sim {

    const char* ToString(PartyResult r) {
        switch (r) {
            case PartyResult::Ok: return "ok";
            case PartyResult::Self: return "self";
            case PartyResult::Unknown: return "unknown slot";
            case PartyResult::TooFar: return "too far";
            case PartyResult::SameParty: return "same party";
            case PartyResult::Full: return "party full";
            case PartyResult::NoInvite: return "no invite";
            case PartyResult::Declined: return "declined";
        }
        return "unknown";
    }

    int Parties::IndexOf(uint8_t slot) const {
        for (size_t i = 0; i < m_Parties.size(); ++i)
            if (std::find(m_Parties[i].members.begin(), m_Parties[i].members.end(), slot) != m_Parties[i].members.end())
                return static_cast<int>(i);
        return -1;
    }

    const Party* Parties::PartyOf(uint8_t slot) const {
        const int i = IndexOf(slot);
        return i < 0 ? nullptr : &m_Parties[static_cast<size_t>(i)];
    }

    bool Parties::SameParty(uint8_t a, uint8_t b) const {
        const int i = IndexOf(a);
        return i >= 0 && i == IndexOf(b);
    }

    size_t Parties::Count() const { return m_Parties.size(); }

    uint8_t Parties::InviteTo(uint8_t to, uint32_t tick) const {
        const Pending& p = m_Invites[to];
        return p.from != kNoSlot && tick < p.expires ? p.from : kNoSlot;
    }

    PartyResult Parties::Invite(uint8_t from, uint8_t to, const glm::dvec3& fromFeet, const glm::dvec3& toFeet, uint32_t tick) {
        if (from == to) return PartyResult::Self;
        if (from == kNoSlot || to == kNoSlot) return PartyResult::Unknown;
        if (glm::length(toFeet - fromFeet) > static_cast<double>(kPartyInviteRange)) return PartyResult::TooFar;
        if (SameParty(from, to)) return PartyResult::SameParty;
        if (const Party* p = PartyOf(from); p != nullptr && p->members.size() >= kMaxPartySize) return PartyResult::Full;
        m_Invites[to] = {from, tick + kPartyInviteTicks};
        return PartyResult::Ok;
    }

    void Parties::Remove(uint8_t slot, std::vector<uint8_t>& changed) {
        const int i = IndexOf(slot);
        if (i < 0) return;
        Party& party = m_Parties[static_cast<size_t>(i)];
        party.members.erase(std::find(party.members.begin(), party.members.end(), slot));
        changed.push_back(slot);
        for (const uint8_t m : party.members) changed.push_back(m);
        if (party.members.size() < 2) m_Parties.erase(m_Parties.begin() + i);   // a party of one is no party
    }

    PartyResult Parties::Answer(uint8_t to, uint8_t from, bool accept, uint32_t tick, std::vector<uint8_t>& changed) {
        if (InviteTo(to, tick) != from) return PartyResult::NoInvite;
        m_Invites[to] = {};
        if (!accept) return PartyResult::Declined;
        if (SameParty(from, to)) return PartyResult::SameParty;
        if (const Party* p = PartyOf(from); p != nullptr && p->members.size() >= kMaxPartySize) return PartyResult::Full;
        Remove(to, changed);
        int i = IndexOf(from);
        if (i < 0) {
            m_Parties.push_back(Party{{from}});
            i = static_cast<int>(m_Parties.size()) - 1;
        }
        Party& party = m_Parties[static_cast<size_t>(i)];
        party.members.push_back(to);
        for (const uint8_t m : party.members) changed.push_back(m);
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        return PartyResult::Ok;
    }

    void Parties::Leave(uint8_t slot, std::vector<uint8_t>& changed) {
        m_Invites[slot] = {};
        for (Pending& p : m_Invites)
            if (p.from == slot) p = {};
        Remove(slot, changed);
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
    }

    glm::dvec3 BesideLeader(const glm::dvec3& leaderFeet, uint8_t memberIndex) {
        // Members 1-3 stand east, west and south of the leader, 2 m away.
        static constexpr glm::dvec3 kOffsets[4] = {{2.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {-2.0, 0.0, 0.0}, {0.0, 0.0, 2.0}};
        return leaderFeet + kOffsets[std::min<uint8_t>(memberIndex, 3)];
    }
}
