module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

export module vortex.sim:party;

// docs/design/open-world.md "Parties" ([world-4]): the server's party rules, GPU-free and without the wire. Slots are
// the session's player slots (0-based); a party has at most kMaxPartySize members and one leader.
export namespace vortex::sim {
    inline constexpr uint8_t kMaxPartySize = 4;
    inline constexpr uint8_t kNoSlot = 0xff;
    /// An invite waits this long for its answer (15 s at 60 Hz).
    inline constexpr uint32_t kPartyInviteTicks = 900;
    /// The most an invite may reach (m, feet to feet): "aim at another player".
    inline constexpr float kPartyInviteRange = 32.0f;

    /// @brief Why an invite or an answer did nothing (logged; the client sees only the parties that result).
    enum class PartyResult : uint8_t {
        Ok = 0,
        Self,          ///< inviting oneself
        Unknown,       ///< a slot that is not in the session
        TooFar,        ///< the invitee is beyond kPartyInviteRange
        SameParty,     ///< already in the inviter's party
        Full,          ///< the inviter's party holds kMaxPartySize
        NoInvite,      ///< an answer with no live invite from that slot
        Declined,      ///< the answer was no
    };
    const char* ToString(PartyResult r);

    /// @brief One party: its leader first, then the others in the order they joined.
    struct Party {
        std::vector<uint8_t> members;   ///< members[0] is the leader
        uint8_t Leader() const { return members.empty() ? kNoSlot : members[0]; }
    };

    /**
     * @brief Every party of a session and the invites that wait (server only).
     * @details A slot is in at most one party. Accepting an invite leaves the old party first. A party of one is no
     * party. A leader who leaves passes the lead to the member who joined first.
     */
    class Parties {
    public:
        /// `from` invites `to` at `tick`; `fromFeet` / `toFeet` decide the range. A new invite to the same slot
        /// replaces the old one.
        PartyResult Invite(uint8_t from, uint8_t to, const glm::dvec3& fromFeet, const glm::dvec3& toFeet, uint32_t tick);
        /// `to` answers the invite of `from`. On Ok the parties of `changed` (their slots) need a PartyUpdate.
        PartyResult Answer(uint8_t to, uint8_t from, bool accept, uint32_t tick, std::vector<uint8_t>& changed);
        /// `slot` leaves its party (a disconnect); its invites go. `changed`: the slots whose party changed.
        void Leave(uint8_t slot, std::vector<uint8_t>& changed);
        /// The live invite to `to`, if any: the inviter's slot, else kNoSlot.
        uint8_t InviteTo(uint8_t to, uint32_t tick) const;

        /// The party of `slot`, or nullptr.
        const Party* PartyOf(uint8_t slot) const;
        bool SameParty(uint8_t a, uint8_t b) const;
        size_t Count() const;

    private:
        struct Pending {
            uint8_t from = kNoSlot;
            uint32_t expires = 0;
        };
        int IndexOf(uint8_t slot) const;
        void Remove(uint8_t slot, std::vector<uint8_t>& changed);
        std::vector<Party> m_Parties;
        std::array<Pending, 256> m_Invites{};
    };

    /// @brief Where a party member respawns: 2 m east, west or south of the leader's feet by its place in the party
    /// (members[1], [2], [3]). The caller grounds it.
    glm::dvec3 BesideLeader(const glm::dvec3& leaderFeet, uint8_t memberIndex);
}
