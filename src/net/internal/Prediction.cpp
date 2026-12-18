module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <vector>

module vortex.net;

namespace vortex::net {

    namespace {
        /// How far a thing whose samples ended `ahead` ticks ago has gone on, in ticks of its last motion: all of the
        /// first 4, then slower and slower, 10 at most.
        double Coast(double ahead) {
            constexpr double kFull = 4.0, kMore = 6.0;
            return ahead <= kFull ? ahead : kFull + kMore * (1.0 - std::exp(-(ahead - kFull) / kMore));
        }

        /// The highest of `values` without the `skip` highest.
        double HighWithout(std::vector<double> values, size_t skip) {
            const auto at = values.begin() + static_cast<std::ptrdiff_t>(std::min(skip, values.size() - 1));
            std::nth_element(values.begin(), at, values.end(), std::greater<>());
            return *at;
        }
    }

    namespace {
        constexpr double kMadeUpTicks = 4.0;   // a frame at 15 per second
    }

    uint32_t TickClock::TicksDue(double seconds, double tickSeconds, uint32_t maxTicks) {
        if (!(tickSeconds > 0.0)) return 0;
        double passed = std::isfinite(seconds) && seconds > 0.0 ? seconds / tickSeconds : 0.0;
        m_Real += passed;
        const double held = std::min(passed, m_PendingHold);
        m_PendingHold -= held;
        passed -= held;
        m_Accumulator += passed * tickSeconds * m_Rate;
        uint64_t normal = m_Owed;
        if (m_Accumulator >= tickSeconds) {
            const auto whole = static_cast<uint64_t>(m_Accumulator / tickSeconds);
            m_Accumulator -= static_cast<double>(whole) * tickSeconds;
            normal += whole;
        }
        m_Phase = std::clamp(m_Accumulator / tickSeconds, 0.0, 1.0);
        const auto run = static_cast<uint32_t>(std::min<uint64_t>(normal, maxTicks));
        const uint32_t extra = std::min(m_PendingJump, maxTicks - run);
        m_Owed = static_cast<uint32_t>(std::min<uint64_t>(normal - run, 1u << 20));
        m_PendingJump -= extra;
        // The time each tick belongs to, not the frame's: the lead is even at any frame rate and over a hitch.
        const double newest = m_Real - m_Phase - static_cast<double>(m_Owed);
        for (uint32_t i = 0; i < run; ++i) m_Due.push_back({newest - static_cast<double>(run - 1 - i), false});
        for (uint32_t i = 0; i < extra; ++i) m_Due.push_back({newest, true});
        while (m_Due.size() > 64) m_Due.pop_front();   // an owner that runs ticks without predicting
        return run + extra;
    }

    bool TickClock::OnTick(uint32_t tick) {
        Due due{m_Real - m_Phase, false};
        if (!m_Due.empty()) {
            due = m_Due.front();
            m_Due.pop_front();
        }
        // An input made up for after a long frame is late by that frame: it says nothing about the link.
        m_Made[tick % kMade] = {tick, due.at, m_Real - m_Phase - due.at <= kMadeUpTicks};
        m_Lead = static_cast<double>(tick) - due.at;
        if (m_Settling && m_PendingJump == 0 && m_PendingHold <= 0.0 && m_Owed == 0)
            m_Settling = std::any_of(m_Due.begin(), m_Due.end(), [](const Due& d) { return d.extra; });
        Steer();
        return due.extra;
    }

    void TickClock::Skip(uint32_t ticks) {
        const uint32_t owed = std::min(ticks, m_Owed);
        m_Owed -= owed;
        m_PendingJump -= std::min(ticks - owed, m_PendingJump);
    }

    void TickClock::DropBacklog() {
        m_Owed = 0;
        m_PendingJump = 0;
        m_Due.clear();
    }

    double TickClock::Wanted() const {
        return static_cast<double>(m_Settings.baseMargin + std::max(0, m_Settings.packetTicks - 1) + (m_Lossy ? m_Settings.lossMargin : 0));
    }

    int32_t TickClock::Target() const { return static_cast<int32_t>(std::lround(Wanted() + static_cast<double>(m_Jitter))); }

    void TickClock::Measure() {
        std::vector<double> late;
        late.reserve(m_Window.size());
        double sum = 0.0;
        for (const Lateness& l : m_Window) {
            late.push_back(l.ticks);
            sum += l.ticks;
        }
        const size_t n = late.size();
        const size_t skip = n < 8 ? 0 : std::max<size_t>(1, n * m_Settings.spikes / std::max(1u, m_Settings.window));
        m_High = HighWithout(std::move(late), skip);
        m_Jitter = static_cast<float>(std::max(0.0, m_High - sum / static_cast<double>(n)));
    }

    void TickClock::Steer() {
        if (m_Settling || m_Window.size() < 3) {
            m_Rate = 1.0;
            return;
        }
        const double error = m_Lead - m_High - Wanted();   // > 0: earlier than wanted
        // Half a tick either way is the reports' rounding.
        m_Rate = std::abs(error) <= 0.5 ? 1.0 : 1.0 - std::clamp(m_Settings.gain * error, -m_Settings.maxSlew, m_Settings.maxSlew);
    }

    ClockAction TickClock::Report(int32_t margin, uint32_t inputTick, uint32_t snapshotTick) {
        ClockAction action;
        if (m_AnySnapshot && snapshotTick > m_LastSnapshot) {
            // Snapshots come every 2 ticks: a longer gap is a lost one (or one that a newer one overtook).
            const double missing = std::clamp((static_cast<double>(snapshotTick - m_LastSnapshot) - 2.0) / 2.0, 0.0, 8.0);
            m_Loss += (missing / (1.0 + missing) - m_Loss) / 64.0;
            m_Lossy = m_Loss > (m_Lossy ? 0.5 : 1.0) * m_Settings.lossAbove;
        }
        m_AnySnapshot = true;
        m_LastSnapshot = snapshotTick;
        // A snapshot repeats the last margin while no newer input arrives: nothing new.
        if (m_HasReport && inputTick <= m_LastInputTick) return action;
        const Made& made = m_Made[inputTick % kMade];
        if (!made.valid || made.tick != inputTick) return action;
        m_HasReport = true;
        m_LastInputTick = inputTick;
        m_Window.push_back({static_cast<double>(inputTick) - static_cast<double>(margin) - made.at, snapshotTick});
        while (m_Window.size() > m_Settings.window) m_Window.pop_front();
        Measure();
        if (m_Settling || m_Window.size() < 3) return action;

        const double error = m_Lead - m_High - Wanted();
        if (error <= -m_Settings.shortBy) {
            action.jumpTicks = static_cast<uint32_t>(std::lround(-error));
            m_PendingJump += action.jumpTicks;
            m_Settling = true;
            m_Rate = 1.0;
            return action;
        }
        // A real break (the link got much faster): every input of a second about to be dropped.
        size_t recent = 0;
        uint32_t oldest = snapshotTick;
        double latest = -1.0e18;
        for (auto it = m_Window.rbegin(); it != m_Window.rend() && snapshotTick - it->snapshotTick <= m_Settings.resyncTicks; ++it, ++recent) {
            latest = std::max(latest, it->ticks);
            oldest = it->snapshotTick;
        }
        if (recent >= 3 && snapshotTick - oldest + 4 >= m_Settings.resyncTicks && m_Lead - latest >= static_cast<double>(m_Settings.resyncAbove)) {
            action.holdTicks = static_cast<uint32_t>(std::max(0.0, m_Lead - latest - Wanted()));
            m_PendingHold += static_cast<double>(action.holdTicks);
            m_Window.erase(m_Window.begin(), m_Window.end() - static_cast<std::ptrdiff_t>(recent));   // the slow link is over
            Measure();
            m_Settling = true;
            m_Rate = 1.0;
            return action;
        }
        Steer();
        return action;
    }

    void ServerTime::Advance(double ticks) {
        if (!std::isfinite(ticks) || ticks <= 0.0) return;
        m_Local += ticks;
        if (!m_Started) return;
        const double error = m_Local + m_Offset - m_Now;
        m_Now += ticks * std::clamp(1.0 + kGain * error, kMinRate, kMaxRate);
        m_Delay += std::clamp(m_Wanted - m_Delay, -kShrink * ticks, kGrow * ticks);
    }

    void ServerTime::Observe(uint32_t snapshotTick) {
        const double sample = static_cast<double>(snapshotTick) - m_Local;
        if (!m_Started) {
            m_Started = true;
            m_Offset = sample;
            m_Now = static_cast<double>(snapshotTick);
            m_Newest = snapshotTick;
            return;
        }
        if (snapshotTick > m_Newest) {
            m_Ages.push_back(m_Now - static_cast<double>(m_Newest));
            while (m_Ages.size() > kAges) m_Ages.pop_front();
            m_Wanted = std::clamp(HighWithout(std::vector<double>(m_Ages.begin(), m_Ages.end()), m_Ages.size() / 32), kMinDelay, kMaxDelay);
            m_Newest = snapshotTick;
        }
        m_Offset += (sample - m_Offset) * kSmoothing;
        const double estimate = m_Local + m_Offset;
        if (estimate - m_Now > kSnapTicks) m_Now = estimate;
    }

    glm::vec3 DrawnFix::At(double serverTick) const {
        const double left = 1.0 - std::clamp((serverTick - since) / kTicks, 0.0, 1.0);
        return offset * static_cast<float>(left * left * (3.0 - 2.0 * left));
    }

    void DrawnFix::Set(const glm::vec3& drawn, const glm::vec3& sampled, double serverTick) {
        offset = drawn - sampled;
        if (glm::length(offset) > kMax) offset = glm::vec3(0.0f);
        since = serverTick;
    }

    void RemotePlayers::Add(uint32_t tick, const std::vector<RemotePlayer>& others, double serverTick, double delay) {
        for (auto it = m_Tracks.begin(); it != m_Tracks.end();) {
            const bool present = std::any_of(others.begin(), others.end(), [&it](const RemotePlayer& p) { return p.slot == it->first; });
            it = present ? std::next(it) : m_Tracks.erase(it);
        }
        const double at = serverTick - delay;
        for (const RemotePlayer& p : others) {
            Track& t = m_Tracks[p.slot];
            const bool had = !t.samples.empty();
            if (had && tick <= t.samples.back().tick) continue;
            const bool cut = had && ((t.samples.back().fight ^ p.fight) & 0x80) != 0;
            // A new sample changes only what was drawn past the newest one before it.
            const bool past = had && at > static_cast<double>(t.samples.back().tick);
            const glm::vec3 drawn = past ? View(t, at).position + t.fix.At(serverTick) : p.position;
            t.samples.push_back({tick, p.position, p.yaw, p.flags, p.fight, p.holdPitch, p.statusBits, p.charge});
            while (t.samples.size() > kSamples) t.samples.pop_front();
            if (cut) t.fix = {};
            else if (past) t.fix.Set(drawn, View(t, at).position, serverTick);
        }
    }

    RemotePlayerView RemotePlayers::View(const Track& t, double at) {
        RemotePlayerView v;
        const RemoteSample& first = t.samples.front();
        const RemoteSample& last = t.samples.back();
        v.drawnTick = std::clamp(at, static_cast<double>(first.tick), static_cast<double>(last.tick));   // the tick `position` is at
        if (at <= static_cast<double>(first.tick)) {
            v.position = first.position;
            v.yaw = first.yaw;
            v.flags = first.flags;
            v.fight = first.fight;
            v.holdPitch = first.holdPitch;
            v.statusBits = first.statusBits;
            v.charge = first.charge;
        } else if (at >= static_cast<double>(last.tick)) {
            // On along the last motion, slower and slower.
            v.position = last.position;
            v.yaw = last.yaw;
            v.flags = last.flags;
            v.fight = last.fight;
            v.holdPitch = last.holdPitch;
            v.statusBits = last.statusBits;
            v.charge = last.charge;
            if (t.samples.size() >= 2 && ((t.samples[t.samples.size() - 2].fight ^ last.fight) & 0x80) == 0) {
                const RemoteSample& prev = t.samples[t.samples.size() - 2];
                const double span = static_cast<double>(last.tick - prev.tick);
                const double ahead = Coast(at - static_cast<double>(last.tick));
                if (span > 0.0) {
                    v.position += (last.position - prev.position) * static_cast<float>(ahead / span);
                    v.drawnTick += ahead;
                }
            }
        } else {
            for (size_t i = 1; i < t.samples.size(); ++i) {
                const RemoteSample& b = t.samples[i];
                if (static_cast<double>(b.tick) < at) continue;
                const RemoteSample& a = t.samples[i - 1];
                const float f = static_cast<float>((at - static_cast<double>(a.tick)) / static_cast<double>(b.tick - a.tick));
                // [wp-7] Across a death or a respawn (a teleport) nothing is blended.
                const bool cut = ((a.fight ^ b.fight) & 0x80) != 0;
                v.position = cut ? (f < 0.5f ? a.position : b.position) : glm::mix(a.position, b.position, f);
                v.yaw = f < 0.5f ? a.yaw : b.yaw;
                v.flags = f < 0.5f ? a.flags : b.flags;
                v.fight = f < 0.5f ? a.fight : b.fight;
                v.holdPitch = f < 0.5f ? a.holdPitch : b.holdPitch;
                v.statusBits = f < 0.5f ? a.statusBits : b.statusBits;
                v.charge = f < 0.5f ? a.charge : b.charge;
                break;
            }
        }
        return v;
    }

    std::vector<RemotePlayerView> RemotePlayers::Sample(double serverTick, double delay) const {
        std::vector<RemotePlayerView> out;
        for (const auto& [slot, t] : m_Tracks) {
            if (t.samples.empty()) continue;
            RemotePlayerView v = View(t, serverTick - delay);
            v.slot = slot;
            v.position += t.fix.At(serverTick);
            out.push_back(v);
        }
        return out;
    }

    bool RemoteBodies::Add(uint32_t netId, uint32_t tick, const BodyPose& pose, std::optional<double> serverTick, double tickSeconds) {
        Track& t = m_Tracks[netId];
        if (t.rested && tick <= t.restTick) return false;
        if (t.anyFloor && tick <= t.floorTick) return false;
        if (!t.samples.empty() && tick <= t.samples.back().tick) return false;
        const bool blend = serverTick && !t.samples.empty();
        const glm::vec3 drawn = blend ? PoseAt(t, *serverTick, tickSeconds).position : pose.position;
        if (!t.samples.empty()) {
            const uint32_t newest = t.samples.back().tick;
            const uint32_t gap = tick - newest;
            t.maxGap = std::max(t.maxGap, gap);
            m_MaxGap = std::max(m_MaxGap, gap);
            t.interval += (std::min(static_cast<double>(gap), 60.0) - t.interval) / 8.0;
        }
        t.samples.push_back({tick, pose});
        ++t.received;
        while (t.samples.size() > kSamples) t.samples.pop_front();
        if (blend) {
            // The body's delay follows its interval, so every sample can move what is drawn.
            const DrawnFix before = t.fix;
            t.fix = {};
            const glm::vec3 sampled = PoseAt(t, *serverTick, tickSeconds).position;
            if (glm::length(drawn - sampled - before.At(*serverTick)) > 0.001f) t.fix.Set(drawn, sampled, *serverTick);
            else t.fix = before;
        }
        return true;
    }

    bool RemoteBodies::Rest(uint32_t netId, uint32_t tick) {
        Track& t = m_Tracks[netId];
        // The tail: from the last sample to the rest (a body that stopped being sent long before it
        // came to rest shows here).
        if (!t.samples.empty() && tick > t.samples.back().tick) {
            const uint32_t gap = tick - t.samples.back().tick;
            t.maxGap = std::max(t.maxGap, gap);
            m_MaxGap = std::max(m_MaxGap, gap);
        }
        while (!t.samples.empty() && t.samples.front().tick <= tick) t.samples.pop_front();
        t.rested = true;
        t.restTick = std::max(t.restTick, tick);
        if (t.samples.empty()) t.fix = {};
        return t.samples.empty();
    }

    double RemoteBodies::Delay(uint32_t netId) const {
        const auto it = m_Tracks.find(netId);
        const double interval = it != m_Tracks.end() ? it->second.interval : 2.0;
        return std::max(m_Delay, std::clamp(2.0 * interval, kMinDelayTicks, kMaxDelayTicks));
    }

    double RemoteBodies::DelayOf(const Track& t) const { return std::max(m_Delay, std::clamp(2.0 * t.interval, kMinDelayTicks, kMaxDelayTicks)); }

    void RemoteBodies::Restart(uint32_t netId, uint32_t tick, const BodyPose* seed) {
        Track& t = m_Tracks[netId];
        t.samples.clear();
        t.fix = {};
        t.floorTick = std::max(t.floorTick, tick);
        t.anyFloor = true;
        if (seed) t.samples.push_back({tick, *seed});
    }

    uint32_t RemoteBodies::Received(uint32_t netId) const {
        const auto it = m_Tracks.find(netId);
        return it != m_Tracks.end() ? it->second.received : 0u;
    }

    void RemoteBodies::Remove(uint32_t netId) { m_Tracks.erase(netId); }

    void RemoteBodies::Shift(uint32_t netId, const glm::vec3& localOffset) {
        const auto it = m_Tracks.find(netId);
        if (it == m_Tracks.end()) return;
        for (Sample_& s : it->second.samples) s.pose.position += s.pose.rotation * localOffset;
    }

    bool RemoteBodies::HasSamples(uint32_t netId) const {
        const auto it = m_Tracks.find(netId);
        return it != m_Tracks.end() && !it->second.samples.empty();
    }

    bool RemoteBodies::Oldest(uint32_t netId, uint32_t& tick, BodyPose& pose) const {
        const auto it = m_Tracks.find(netId);
        if (it == m_Tracks.end() || it->second.samples.empty()) return false;
        tick = it->second.samples.front().tick;
        pose = it->second.samples.front().pose;
        return true;
    }

    bool RemoteBodies::Newest(uint32_t netId, uint32_t& tick, BodyPose& pose) const {
        const auto it = m_Tracks.find(netId);
        if (it == m_Tracks.end() || it->second.samples.empty()) return false;
        tick = it->second.samples.back().tick;
        pose = it->second.samples.back().pose;
        return true;
    }

    uint32_t RemoteBodies::MaxGap(uint32_t netId) const {
        const auto it = m_Tracks.find(netId);
        return it != m_Tracks.end() ? it->second.maxGap : 0u;
    }

    bool RemoteBodies::Sample(uint32_t netId, double serverTick, double tickSeconds, BodyPose& out, double* drawnTick) const {
        const auto it = m_Tracks.find(netId);
        if (it == m_Tracks.end() || it->second.samples.empty()) return false;
        const Track& t = it->second;
        out = PoseAt(t, serverTick, tickSeconds);
        if (drawnTick) {
            const double at = serverTick - DelayOf(t), last = static_cast<double>(t.samples.back().tick);
            *drawnTick = at > last ? last + Coast(at - last) : std::max(at, static_cast<double>(t.samples.front().tick));
        }
        return true;
    }

    BodyPose RemoteBodies::PoseAt(const Track& t, double serverTick, double tickSeconds) const {
        const double at = serverTick - DelayOf(t);
        const Sample_& first = t.samples.front();
        const Sample_& last = t.samples.back();
        BodyPose out = last.pose;
        if (at <= static_cast<double>(first.tick)) {
            out = first.pose;
        } else if (at >= static_cast<double>(last.tick)) {
            // On along the last velocity, slower and slower.
            out.position += last.pose.velocity * static_cast<float>(Coast(at - static_cast<double>(last.tick)) * tickSeconds);
        } else {
            for (size_t i = 1; i < t.samples.size(); ++i) {
                const Sample_& b = t.samples[i];
                if (static_cast<double>(b.tick) < at) continue;
                const Sample_& a = t.samples[i - 1];
                const double span = static_cast<double>(b.tick - a.tick);
                const float f = static_cast<float>((at - static_cast<double>(a.tick)) / span);
                // Cubic Hermite on position with the sampled velocities as tangents (in metres per span).
                const float h = static_cast<float>(span * tickSeconds);
                const float f2 = f * f, f3 = f2 * f;
                const float h00 = 2.0f * f3 - 3.0f * f2 + 1.0f, h10 = f3 - 2.0f * f2 + f, h01 = -2.0f * f3 + 3.0f * f2, h11 = f3 - f2;
                out.position = h00 * a.pose.position + h10 * h * a.pose.velocity + h01 * b.pose.position + h11 * h * b.pose.velocity;
                out.rotation = glm::slerp(a.pose.rotation, b.pose.rotation, f);
                out.velocity = glm::mix(a.pose.velocity, b.pose.velocity, f);
                break;
            }
        }
        out.position += t.fix.At(serverTick);
        return out;
    }
}
