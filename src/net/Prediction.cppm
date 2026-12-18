module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

export module vortex.net:prediction;

import :messages;

export namespace vortex::net {

    /// @brief The client clock's rules (docs/design/networking.md "Time and ticks").
    struct ClockSettings {
        /// Wanted arrival margin, in ticks, of the latest inputs of the last seconds (the spikes left out).
        int32_t baseMargin = 2;
        /// Ticks between two input packets (net::ClientSettings::inputSendInterval). The server
        /// reports the margin of a packet's newest input; the oldest new one in it is
        /// `packetTicks - 1` ticks less early, so that much is added to the wanted margin.
        int32_t packetTicks = 1;
        /// More margin while more than `lossAbove` of the snapshots are missing: a lost packet's inputs come with the
        /// next one, `packetTicks` later.
        int32_t lossMargin = 2;
        double lossAbove = 0.015;
        /// The lateness is judged on the last `window` reports (4 s) without their highest `spikes`: one late packet
        /// moves nothing, a link that got slower is followed after spikes + 1 reports, one that got faster after the window.
        uint32_t window = 128;
        uint32_t spikes = 4;
        /// This many ticks short of the wanted margin: the clock jumps forward at once (the picture blends it out).
        double shortBy = 2.0;
        /// Otherwise the clock runs faster or slower by `gain` per tick of error, at most `maxSlew`.
        double gain = 0.01;
        double maxSlew = 0.04;
        /// Every input of `resyncTicks` server ticks at least this early: the server is about to drop them
        /// (ServerSettings::inputQueueTicks 16), so the clock holds for the surplus.
        int32_t resyncAbove = 14;
        uint32_t resyncTicks = 60;
    };

    /// @brief What a margin report asks of the clock.
    struct ClockAction {
        uint32_t jumpTicks = 0;   ///< run this many extra ticks now
        uint32_t holdTicks = 0;   ///< run this many ticks fewer (hard resync)
    };

    /**
     * @brief The client's tick clock: how many ticks to run for the time that passed, kept ahead
     * of the server by just enough that inputs arrive before they are needed.
     * @details The clock knows when each input was made (OnTick), so a margin report tells how late the link was for
     * it whatever the clock did since: lateness = server tick at its arrival - the time it was made. The clock's lead
     * over that time, less the high lateness of the last seconds, is the margin the next input will have. It is kept at
     * the wanted one by a change of speed of at most 4 %; a deficit of `shortBy` ticks jumps; only inputs the server is
     * about to drop hold the clock. GPU-free and deterministic: tested over simulated links.
     */
    class TickClock {
    public:
        explicit TickClock(ClockSettings settings = {}) : m_Settings(settings) {}

        /// @brief Ticks to run for `seconds` (at the current rate, plus jumps, minus holds), at most
        /// `maxTicks` (the rest is kept for the next call).
        uint32_t TicksDue(double seconds, double tickSeconds, uint32_t maxTicks = 30);
        /// @brief The input of `tick` is made now, by one of the ticks TicksDue gave. True when that tick is one of a
        /// jump's extra ones (no time passed for it: the picture blends it out).
        bool OnTick(uint32_t tick);
        /// @brief True when the next tick to run is one of a jump's extra ones.
        bool NextIsExtra() const { return !m_Due.empty() && m_Due.front().extra; }
        /// @brief The owner went `ticks` forward without running them (a snapshot at or past its tick): that many fewer are owed.
        void Skip(uint32_t ticks);
        /// @brief Forgets ticks kept over a cap and not run yet (the prediction starts: its lead is
        /// set from the round trip, and ticks owed from before it would push it further ahead).
        void DropBacklog();

        /**
         * @brief A snapshot's report: the input of tick `inputTick` arrived `margin` ticks before
         * the server needed it. `snapshotTick` is the snapshot's tick.
         */
        ClockAction Report(int32_t margin, uint32_t inputTick, uint32_t snapshotTick);

        /// @brief The mean margin the clock steers to: the wanted one of the latest inputs plus the jitter.
        int32_t Target() const;
        double Rate() const { return m_Rate; }
        /// @brief How much later than the mean the latest inputs of the window arrive, in ticks.
        float Jitter() const { return m_Jitter; }
        /// @brief The share of snapshots that did not arrive (recent).
        double Loss() const { return m_Loss; }
        /// @brief The part of a tick since the last one, 0..1: with it a view moves evenly at any rate.
        double Phase() const { return m_Phase; }

    private:
        struct Due {
            double at = 0.0;
            bool extra = false;
        };
        struct Made {
            uint32_t tick = 0;
            double at = 0.0;
            bool valid = false;
        };
        struct Lateness {
            double ticks = 0.0;
            uint32_t snapshotTick = 0;
        };
        static constexpr size_t kMade = 512;

        double Wanted() const;
        void Measure();
        void Steer();

        ClockSettings m_Settings;
        double m_Real = 0.0;                 ///< ticks of real time since the start
        double m_Accumulator = 0.0;          ///< seconds
        double m_Phase = 0.0;
        double m_Rate = 1.0;
        uint32_t m_Owed = 0;                 ///< due ticks over a call's cap
        uint32_t m_PendingJump = 0;
        double m_PendingHold = 0.0;          ///< ticks of real time to let pass
        std::deque<Due> m_Due;
        std::vector<Made> m_Made = std::vector<Made>(kMade);
        double m_Lead = 0.0;                 ///< the newest input's tick - the time it was made
        bool m_Settling = false;             ///< a jump or a hold is not run yet
        std::deque<Lateness> m_Window;
        double m_High = 0.0;                 ///< the window's lateness without its spikes
        float m_Jitter = 0.0f;
        bool m_HasReport = false;
        uint32_t m_LastInputTick = 0;
        bool m_AnySnapshot = false;
        uint32_t m_LastSnapshot = 0;
        double m_Loss = 0.0;
        bool m_Lossy = false;
    };

    /**
     * @brief The server's tick as this client estimates it, for drawing other players: it only
     * moves forward (review of stage 4: "newest snapshot + ticks since" jumped back on every late
     * snapshot).
     * @details `Advance` adds the time that passed (in ticks of real time, not the clock's
     * predicted ticks, which jump and hold); `Observe` takes a snapshot's tick when it arrives. The
     * estimate is the local time plus a smoothed offset (10 % of each new sample: about the mean
     * delay of the snapshots behind the server); `Now` runs towards it at 0.9-1.1 x real time and is
     * moved forward at once, never back, when it is more than 30 ticks behind (after a stall). It
     * stays at the first snapshot's tick while nothing advances it.
     *
     * `Delay` is how far behind `Now` other players and bodies are drawn: what the gaps between the arrivals of the
     * last seconds needed (without the longest few), 67 ms on a good link and at most 250 ms. It moves slowly, so the
     * drawn time never steps.
     */
    class ServerTime {
    public:
        static constexpr double kSmoothing = 0.1;
        static constexpr double kGain = 0.1;        ///< rate change per tick of error
        static constexpr double kMinRate = 0.9, kMaxRate = 1.1;
        static constexpr double kSnapTicks = 30.0;
        static constexpr double kMinDelay = 4.0, kMaxDelay = 15.0;
        static constexpr double kGrow = 0.1, kShrink = 0.02;   ///< delay change per tick
        static constexpr size_t kAges = 96;                    ///< arrivals judged (3 s)

        void Advance(double ticks);
        void Observe(uint32_t snapshotTick);
        double Now() const { return m_Now; }
        bool Started() const { return m_Started; }
        double Delay() const { return m_Delay; }

    private:
        double m_Local = 0.0;
        double m_Offset = 0.0;
        double m_Now = 0.0;
        bool m_Started = false;
        uint32_t m_Newest = 0;
        std::deque<double> m_Ages;      ///< how old the newest snapshot was when the next one arrived
        double m_Wanted = kMinDelay;
        double m_Delay = kMinDelay;
    };

    /// @brief One sample of another player (a snapshot's RemotePlayer at its tick).
    struct RemoteSample {
        uint32_t tick = 0;
        glm::vec3 position{0.0f};
        uint16_t yaw = 0;
        uint8_t flags = 0;
        uint8_t fight = 100;              ///< [wp-7] RemotePlayer::fight
        int8_t holdPitch = 0;             ///< [mech-1] RemotePlayer::holdPitch
        uint8_t statusBits = 0;           ///< RemotePlayer::statusBits
        uint8_t charge = 0;               ///< RemotePlayer::charge
    };

    /// @brief Another player as this client draws it: interpolated in the past.
    struct RemotePlayerView {
        uint8_t slot = 0;
        glm::vec3 position{0.0f};
        uint16_t yaw = 0;
        uint8_t flags = 0;
        /// [wp-7] bits 0-6 health, bit 7 dead (RemotePlayer::fight). A death or a respawn is never blended:
        /// the sample on its side of the change is drawn whole.
        uint8_t fight = 100;
        bool Dead() const { return (fight & 0x80) != 0; }
        /// [mech-1] sim::HoldPitch of its look, from the nearer sample (never blended).
        int8_t holdPitch = 0;
        /// RemotePlayer::statusBits (Rooted, Pinned, Chilled, Lifted, the element, Leaping, Burning), from the nearer
        /// sample (never blended).
        uint8_t statusBits = 0;
        /// RemotePlayer::charge (ticks held while it charges a spell; 0 not charging), from the nearer sample.
        uint8_t charge = 0;
        bool Charging() const { return charge != 0; }
        /// The server tick it is drawn at (the interpolation's time).
        double drawnTick = 0.0;
    };

    /// @brief A drawn position that new samples moved: the difference, blended out (RemotePlayers, RemoteBodies).
    struct DrawnFix {
        static constexpr double kTicks = 12.0;      ///< 200 ms
        static constexpr float kMax = 3.0f;         ///< metres: more is a teleport, not blended
        glm::vec3 offset{0.0f};
        double since = 0.0;
        glm::vec3 At(double serverTick) const;
        /// @brief The thing was drawn at `drawn` (fix included) and its samples now say `sampled`.
        void Set(const glm::vec3& drawn, const glm::vec3& sampled, double serverTick);
    };

    /**
     * @brief The other players of the snapshots, drawn `ServerTime::Delay` in the past (networking.md "Entity
     * replication"). Linear between samples (players change direction at once). Past the newest sample a player goes on
     * as it moved, slower and slower; what the next sample corrects is blended out. Players absent from a snapshot
     * have left.
     */
    class RemotePlayers {
    public:
        static constexpr size_t kSamples = 16;

        /// @brief The others of a snapshot of `tick` (newer than every one before), which arrived at server time
        /// `serverTick` while they were drawn `delay` behind it.
        void Add(uint32_t tick, const std::vector<RemotePlayer>& others, double serverTick, double delay);
        /// @brief Every player at server time `serverTick` (fractional ticks) minus `delay`.
        std::vector<RemotePlayerView> Sample(double serverTick, double delay = ServerTime::kMinDelay) const;
        size_t Count() const { return m_Tracks.size(); }

    private:
        struct Track {
            std::deque<RemoteSample> samples;
            DrawnFix fix;
        };
        static RemotePlayerView View(const Track& t, double at);
        std::map<uint8_t, Track> m_Tracks;
    };

    /// @brief A replicated body's pose at a server time (RemoteBodies::Sample).
    struct BodyPose {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 velocity{0.0f};
    };

    /**
     * @brief The awake replicated bodies of the snapshots, drawn in the past (networking.md "Entity
     * replication", stage 6): 16 `(tick, pose, velocity)` samples per body, Hermite between them
     * (position; rotation slerped); delay per body max(ServerTime::Delay, 2 x its recent update interval up to
     * 200 ms); on along the last velocity, slower and slower; what the next sample corrects is blended out.
     * @details `Rest(netId, tick)` (an EntityRest) drops the samples of `tick` or older and refuses
     * every such sample from then on; it reports whether the body rests (no newer sample is kept).
     * `MaxGap` is the largest gap in ticks between consecutive samples of one body while it moved,
     * and from its last sample to its rest (what the snapshot priority and the loss left; a rest in
     * between starts over). The rest state of a copy follows the events (EntityRest, EntityWake),
     * never the samples (net::Client takes a snapshot's samples only after its events).
     */
    class RemoteBodies {
    public:
        static constexpr size_t kSamples = 16;
        static constexpr double kMinDelayTicks = 4.0;    ///< 67 ms
        static constexpr double kMaxDelayTicks = 12.0;   ///< 200 ms

        /// @brief A snapshot's sample of `netId` at `tick`. False (ignored) when it is not newer than
        /// the newest sample or the body's rest. `serverTick` (its arrival): the drawn position stays continuous.
        bool Add(uint32_t netId, uint32_t tick, const BodyPose& pose, std::optional<double> serverTick = std::nullopt, double tickSeconds = 1.0 / 60.0);
        /// @brief The least delay of every body (ServerTime::Delay).
        void SetDelay(double ticks) { m_Delay = ticks; }
        /// @brief The body came to rest at `tick`: samples of `tick` or older dropped and refused from
        /// now on. True when the body rests (no newer sample is kept).
        bool Rest(uint32_t netId, uint32_t tick);
        /// @brief [mech-1] A hold or a release at `tick`: every buffered sample dropped and samples of `tick` or older
        /// refused from now on, without marking the body rested (Rest's twin). A release passes its pose as the sample
        /// of `tick`: the copy is interpolated from where it was let go into the server's samples.
        void Restart(uint32_t netId, uint32_t tick, const BodyPose* seed = nullptr);
        /// @brief The interpolation delay of `netId` in ticks (what Sample subtracts from the server time).
        double Delay(uint32_t netId) const;
        /// @brief Forgets a body (despawned).
        void Remove(uint32_t netId);
        /// @brief Re-bases every sample of a body whose model origin moved by `localOffset` metres in
        /// its own frame (an ObjectModel).
        void Shift(uint32_t netId, const glm::vec3& localOffset);
        /// @brief The pose of `netId` at server time `serverTick` minus its delay; false without samples. `drawnTick`: the
        /// tick of that pose, never further past the last sample than the pose itself goes on.
        bool Sample(uint32_t netId, double serverTick, double tickSeconds, BodyPose& out, double* drawnTick = nullptr) const;
        bool HasSamples(uint32_t netId) const;
        /// @brief The oldest sample kept for `netId` (tests: a baseline's first sample).
        bool Oldest(uint32_t netId, uint32_t& tick, BodyPose& pose) const;
        /// @brief The newest sample kept for `netId` (the own drag picture's correction).
        bool Newest(uint32_t netId, uint32_t& tick, BodyPose& pose) const;
        uint32_t MaxGap() const { return m_MaxGap; }
        uint32_t MaxGap(uint32_t netId) const;
        /// @brief Samples of `netId` accepted since it was first seen (0 for an unknown body).
        uint32_t Received(uint32_t netId) const;
        size_t Count() const { return m_Tracks.size(); }

    private:
        struct Sample_ {
            uint32_t tick = 0;
            BodyPose pose;
        };
        struct Track {
            std::deque<Sample_> samples;
            double interval = 2.0;
            bool rested = false;          ///< an EntityRest came (restTick is valid)
            uint32_t restTick = 0;
            bool anyFloor = false;        ///< a Restart came (floorTick is valid)
            uint32_t floorTick = 0;
            uint32_t maxGap = 0;
            uint32_t received = 0;
            DrawnFix fix;
        };
        double DelayOf(const Track& t) const;
        BodyPose PoseAt(const Track& t, double serverTick, double tickSeconds) const;
        double m_Delay = kMinDelayTicks;
        std::unordered_map<uint32_t, Track> m_Tracks;
        uint32_t m_MaxGap = 0;
    };
}
