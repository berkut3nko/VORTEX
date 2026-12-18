module;

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import :cellset;
import :castplan;

// The cast pipeline (magic.md "The cast pipeline"): the public checks and costs, CastSpell's steps on one CastPlanner,
// and the prologues the family planners share. The families plan in CastFlow, CastPlume, CastBore, CastBurst and
// CastDrawn; CastApply.cpp lands the plan (cleanup.md R5).

namespace vortex::sim {

    using namespace castplan;

    SpellCast CauldronCast(const glm::vec3& pourFrom, TeamId team, uint32_t inputTick) {
        SpellCast cast;
        cast.player = 0;
        cast.team = team;
        cast.spell = kPitchfall;
        cast.inputTick = inputTick;
        cast.eye = glm::dvec3(pourFrom) + glm::dvec3(0.0, 0.25, 0.0);
        cast.dir = glm::vec3(0.0f, -1.0f, 0.0f);
        return cast;
    }

    const char* ToString(SpellRefusal refusal) {
        switch (refusal) {
        case SpellRefusal::None: return "none";
        case SpellRefusal::NotBuilt: return "not built";
        case SpellRefusal::TooSoon: return "too soon";
        case SpellRefusal::NotAttuned: return "not attuned";
        case SpellRefusal::Missed: return "missed";
        case SpellRefusal::Outside: return "outside";
        case SpellRefusal::TooMuchConjured: return "too much conjured";
        case SpellRefusal::TooManyZones: return "too many zones";
        case SpellRefusal::NearSpawn: return "near spawn";
        case SpellRefusal::Rooted: return "rooted";
        case SpellRefusal::NoMana: return "no mana";
        case SpellRefusal::BadGesture: return "bad gesture";
        case SpellRefusal::Held: return "held";
        }
        return "?";
    }

    uint32_t ZoneStartTick(const SpellTable& table, uint32_t runTick) { return runTick + table.zoneLeadTicks; }

    uint16_t TakeFreeZoneId(CastContext& ctx, const ZoneSet& zones) { return TakeZoneId(ctx, zones); }

    uint8_t ZoneTeamMask(ZoneTarget target, TeamId casterTeam, bool pvp) {
        switch (target) {
        case ZoneTarget::Everyone: return 0xFF;
        case ZoneTarget::Allies: return TeamBit(casterTeam);
        case ZoneTarget::Enemies: break;
        }
        // Open-world PvP: the players of no team are each other's enemies; the zone's spared list keeps the caster's party out.
        if (pvp && casterTeam == kNoTeam) return 0xFF;
        return static_cast<uint8_t>(0xFF & ~TeamBit(casterTeam));
    }

    bool ZoneHoldsFeet(const Zone& zone, const glm::ivec3& feetQ) {
        glm::i64vec3 kick;
        int64_t len = 0;
        const voxel::ShapeQ& sh = zone.shape;
        if (zone.kind == ZoneKind::Impulse || zone.kind == ZoneKind::Shove || zone.kind == ZoneKind::Lift) {
            if (zone.kind == ZoneKind::Shove && sh.kind != voxel::kShapeCapsule) return false;
            return ZoneKick(zone, glm::i64vec3(feetQ), 0, kick, len);
        }
        // Kinds with no push: inside the shape.
        return ZoneShapeHolds(zone, feetQ);
    }

    SpellRefusal CheckCapture(const CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick) {
        return CheckCapture(ctx, table, cast, tick, tick);
    }

    SpellRefusal CheckCapture(const CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick, uint32_t serverTick) {
        if (cast.spell >= 16 || !table.spells[cast.spell].built) return SpellRefusal::NotBuilt;
        CasterState caster;
        if (const auto it = ctx.casters.find(cast.player); it != ctx.casters.end()) caster = it->second;
        if (tick < caster.spellReadyTick) return SpellRefusal::TooSoon;
        // [foe-1] The rate in server time: late inputs carry their own ticks, so the gap alone let a burst of them through.
        const uint64_t slack = uint64_t{std::max<uint8_t>(table.castBurst, 1) - 1u} * table.spellGapTicks;
        if (uint64_t{serverTick} + slack < caster.rateTick) return SpellRefusal::TooSoon;
        return SpellRefusal::None;
    }

    void TakeCapture(CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick) {
        TakeCapture(ctx, table, cast, tick, tick);
    }

    void TakeCapture(CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick, uint32_t serverTick) {
        CasterState& caster = ctx.casters[cast.player];
        caster.spellReadyTick = tick + table.spellGapTicks;
        caster.rateTick = std::max(caster.rateTick, serverTick) + table.spellGapTicks;
    }

    uint16_t ManaAt(const SpellTable& table, const CasterState& caster, uint32_t tick) {
        // [foe-1] The closed form of the delay and the ramp: k ticks since the cast, n = k - D ticks of regeneration; the
        // ramp's gain is the sum of r * i / R over i = 1..n, taken as r * n * (n + 1) / (2 R) (one rounding); then r a tick.
        const uint64_t k = tick > caster.manaTick ? tick - caster.manaTick : 0u;
        const uint64_t d = table.manaRegenDelayTicks, ramp = table.manaRampTicks, r = table.manaPerTick;
        uint64_t gain = 0;
        if (k > d) {
            const uint64_t n = k - d;
            if (ramp == 0) gain = n * r;
            else if (n <= ramp) gain = r * n * (n + 1) / (2 * ramp);
            else gain = r * ramp * (ramp + 1) / (2 * ramp) + r * (n - ramp);
        }
        return static_cast<uint16_t>(std::min<uint64_t>(uint64_t{caster.mana} + gain, table.manaPool));
    }

    uint32_t ManaDelayLeft(const SpellTable& table, const CasterState& caster, uint32_t tick) {
        if (caster.mana >= table.manaPool) return 0;
        const uint32_t end = caster.manaTick + table.manaRegenDelayTicks;
        return tick < end ? end - tick : 0u;
    }

    void RefillMana(const SpellTable& table, CasterState& caster, uint32_t tick) {
        caster.mana = table.manaPool;
        caster.manaTick = tick;
    }

    bool StreamPulseDue(CastContext& ctx, const SpellTable& table, uint8_t player, bool held, SpellId spell, uint32_t tick) {
        const bool streams = held && spell < kSpellCount && table.spells[spell].built && table.spells[spell].pour.streamPeriodTicks > 0;
        const auto it = ctx.casters.find(player);
        if (!streams) {
            if (it != ctx.casters.end()) it->second.streaming = it->second.dry = false;
            return false;
        }
        CasterState& c = it != ctx.casters.end() ? it->second : ctx.casters[player];
        if (!c.streaming) {
            c.streaming = true;
            c.streamStart = tick;
            c.dry = false;
        }
        if (c.dry || tick < c.streamStart || (tick - c.streamStart) % table.spells[spell].pour.streamPeriodTicks != 0) return false;
        if (ManaAt(table, c, tick) < table.spells[spell].pour.streamMana) {
            c.dry = true;
            return false;
        }
        return true;
    }

    uint32_t DrawnLengthQ(const SpellTable& table, SpellId spell, const SpellGesture& gesture) {
        if (spell >= kSpellCount || !table.spells[spell].drawsLine || gesture.kind != GestureKind::Line || gesture.pointsQ.size() < 2) return 0;
        const SpellDef& def = table.spells[spell];
        uint32_t length = 0;
        ClampPolyline(gesture.pointsQ, def.drawMinQ, def.drawMaxQ, length);
        return length;
    }

    namespace {
        /// A stream's pulse is cast as StreamedSpell (magic.md "The stream").
        SpellDef StreamOf(const SpellDef& def, bool stream) { return stream ? StreamedSpell(def) : def; }
    }

    namespace {
        /// A bridge's length along its slope (cut to drawMaxQ) and the horizontal extent that length covers.
        void BridgeLength(const SpellDef& def, int64_t horizontal, int64_t dy, RiseShape& out) {
            const int64_t slope = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(horizontal * horizontal + dy * dy)));
            const int64_t length = std::min<int64_t>(slope, def.drawMaxQ);
            out.kind = RiseKind::Bridge;
            out.lengthQ = static_cast<uint32_t>(length);
            out.horizontalQ = static_cast<uint32_t>(slope > 0 ? horizontal * length / slope : 0);
        }
    }

    RiseShape RiseShapeOf(const SpellTable& table, SpellId spell, const SpellGesture& gesture) {
        RiseShape out;
        if (spell >= kSpellCount || !table.spells[spell].drawsRise || gesture.kind != GestureKind::Rise || gesture.pointsQ.size() < 2) return out;
        const SpellDef& def = table.spells[spell];
        const glm::i64vec3 s(gesture.pointsQ.front()), e(gesture.pointsQ.back());
        const int64_t dy = e.y - s.y;
        const int64_t horizontal = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>((e.x - s.x) * (e.x - s.x) + (e.z - s.z) * (e.z - s.z))));
        if (dy >= int64_t{def.stairsMinRiseQ} && def.stepRise > 0 && def.stepRun > 0) {
            const int64_t rise = int64_t{def.stepRise} * 16, run = int64_t{def.stepRun} * 16;
            const int64_t slope = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(rise * rise + run * run)));
            const int64_t most = std::max<int64_t>(int64_t{def.drawMaxQ} / std::max<int64_t>(slope, 1), 1);
            out.kind = RiseKind::Stairs;
            out.steps = static_cast<uint32_t>(std::min((dy + rise - 1) / rise, most));
            out.lengthQ = static_cast<uint32_t>(out.steps * slope);
        } else if ((dy < 0 ? -dy : dy) < int64_t{def.bridgeLevelQ} && horizontal >= int64_t{def.bridgeMinQ}) {
            BridgeLength(def, horizontal, dy, out);
        } else {
            out.kind = RiseKind::Pillar;
        }
        return out;
    }

    RiseShape RiseShapeOn(const voxel::World& world, const OperatorWalls& walls, const SpellTable& table, SpellId spell,
                          const SpellGesture& gesture, uint32_t* visits, uint32_t* chunksRead) {
        RiseShape out = RiseShapeOf(table, spell, gesture);
        if (out.kind == RiseKind::None) return out;
        const SpellDef& def = table.spells[spell];
        const glm::i64vec3 s(gesture.pointsQ.front()), e(gesture.pointsQ.back());
        const int64_t dy = e.y - s.y, ady = dy < 0 ? -dy : dy;
        const int64_t horizontal = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>((e.x - s.x) * (e.x - s.x) + (e.z - s.z) * (e.z - s.z))));
        // A sloped bridge: as steep as the stairs at most (dy / horizontal <= stepRise / stepRun), and drawMaxQ along its
        // slope at most (it is never cut, so its deck reaches E).
        const bool slopedCandidate = out.kind != RiseKind::Bridge && def.bridgeDipQ > 0 && def.stepRun > 0 && horizontal >= int64_t{def.bridgeMinQ} &&
                                     ady * def.stepRun <= horizontal * def.stepRise && horizontal * horizontal + dy * dy <= int64_t{def.drawMaxQ} * def.drawMaxQ;
        if (out.kind != RiseKind::Bridge && !slopedCandidate) return out;
        VoxelCache cache(world, walls);
        uint32_t read = 0;
        const bool ends = NearSupport(cache, gesture.pointsQ.front(), def.bridgeEndQ) && NearSupport(cache, gesture.pointsQ.back(), def.bridgeEndQ);
        if (out.kind == RiseKind::Bridge) {
            if (!ends) out = RiseShape{RiseKind::Pillar, 0, 0, 0};
        } else if (ends) {
            // The gap: a sample every metre along the straight line (the ends left out) with no solid voxel from 1.5 m
            // over the line down to bridgeDipQ under the lower end.
            const int64_t metre = std::max<int64_t>(table.metreQ, 1);
            const int64_t n = std::max<int64_t>(2, (horizontal + metre - 1) / metre);
            const int32_t bottom = static_cast<int32_t>((std::min(s.y, e.y) - int64_t{def.bridgeDipQ}) >> 4);
            bool gap = false;
            for (int64_t i = 1; i < n && !gap; ++i) {
                const glm::i64vec3 p = s + (e - s) * i / n;
                const glm::ivec3 v(static_cast<int32_t>(p.x >> 4), static_cast<int32_t>((p.y + 3 * metre / 2) >> 4), static_cast<int32_t>(p.z >> 4));
                bool ground = false;
                for (int32_t y = v.y; y >= bottom && !ground; --y) {
                    ++read;
                    ground = IsSupportId(cache.Get(glm::ivec3(v.x, y, v.z)));
                }
                gap = !ground;
            }
            if (gap) {
                out = RiseShape{};
                BridgeLength(def, horizontal, dy, out);
            }
        }
        if (visits != nullptr) *visits += read;
        if (chunksRead != nullptr) *chunksRead += cache.ChunksRead();
        return out;
    }

    namespace {
        uint32_t ManaOfShape(const SpellTable& table, SpellId spell, const SpellGesture& gesture, const RiseShape& rise) {
            if (spell >= kSpellCount) return 0;
            const uint32_t length = rise.kind == RiseKind::Stairs || rise.kind == RiseKind::Bridge ? rise.lengthQ : DrawnLengthQ(table, spell, gesture);
            if (length == 0) return table.spells[spell].manaCost;
            const uint32_t metre = std::max<uint32_t>(table.metreQ, 1);
            return table.drawBaseMana + static_cast<uint32_t>(uint64_t{table.drawManaPerMetre} * length / metre);
        }
    }

    uint32_t SpellManaCost(const SpellTable& table, SpellId spell, const SpellGesture& gesture) {
        if (spell >= kSpellCount) return 0;
        return ManaOfShape(table, spell, gesture, RiseShapeOf(table, spell, gesture));
    }

    uint32_t SpellManaCostAt(const SpellTable& table, SpellId spell, const SpellGesture& gesture, uint16_t chargePermille) {
        if (spell < kSpellCount && ChargeCurveOf(table, spell) != nullptr) return ChargedDef(table, spell, chargePermille).manaCost;
        return SpellManaCost(table, spell, gesture);
    }

    uint32_t SpellManaCostOn(const voxel::World& world, const OperatorWalls& walls, const SpellTable& table, SpellId spell,
                             const SpellGesture& gesture) {
        if (spell >= kSpellCount) return 0;
        return ManaOfShape(table, spell, gesture, RiseShapeOn(world, walls, table, spell, gesture));
    }

    void FitGesture(const SpellTable& table, SpellId spell, const glm::ivec3& eyeQ, SpellGesture& gesture) {
        std::vector<glm::ivec3>& p = gesture.pointsQ;
        if (gesture.form > kAutoForm || static_cast<uint8_t>(gesture.kind) > kMaxGestureKind) {
            gesture = SpellGesture{};
            return;
        }
        if (p.empty()) return;
        if (spell < kSpellCount && FormOfGesture(gesture) != FormOf(spell)) gesture.form = static_cast<uint8_t>(FormOf(spell));
        if (p.size() > kMaxGesturePoints) p.resize(kMaxGesturePoints);
        const int64_t reach = table.gestureReachQ;
        for (glm::ivec3& point : p) {
            // Each axis clamped to 2^28 q first (2 million m: far out of reach), so a hand-made point cannot overflow.
            constexpr int64_t kFar = int64_t{1} << 28;
            const glm::i64vec3 fromEye = glm::clamp(glm::i64vec3(point) - glm::i64vec3(eyeQ), glm::i64vec3(-kFar), glm::i64vec3(kFar));
            const int64_t d2 = Dot(fromEye, fromEye);
            if (d2 <= reach * reach) continue;
            const int64_t d = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(d2)));   // >= reach
            point = glm::ivec3(glm::i64vec3(eyeQ) + fromEye * reach / std::max<int64_t>(d + 1, 1));
        }
        if (GesturePathQ(p) > table.gesturePathQ) {
            uint32_t lengthQ = 0;
            p = ClampPolyline(p, 0, table.gesturePathQ, lengthQ);
        }
    }

    uint8_t FlightTicks(const SpellTable& table, const glm::ivec3& fromQ, const glm::ivec3& toQ, uint32_t speedMs, bool horizontal) {
        if (speedMs == 0) return 0;
        glm::i64vec3 d = glm::i64vec3(toQ) - glm::i64vec3(fromQ);
        if (horizontal) d.y = 0;
        return static_cast<uint8_t>(std::min<uint32_t>(TravelTicks(table, math::ISqrt64(static_cast<uint64_t>(Dot(d, d))), speedMs), table.maxFlightTicks));
    }

    CastSpellResult CastSpell(Simulation& simulation, const SpellTable& table, const SpellCast& request, CastContext& ctx,
                              std::span<const SpellTarget> targets) {
        const auto started = std::chrono::steady_clock::now();
        CastSpellResult out;
        const uint32_t tRun = simulation.Tick();
        out.runTick = tRun;
        out.zoneTick = ZoneStartTick(table, tRun);
        const auto finish = [&out, started](SpellRefusal refusal) {
            out.refusal = refusal;
            out.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            return std::move(out);
        };
        out.chargePermille = request.chargePermille;
        if (request.spell >= 16 || !table.spells[request.spell].built) return finish(SpellRefusal::NotBuilt);
        if (request.stream && table.spells[request.spell].pour.streamPeriodTicks == 0) return finish(SpellRefusal::NotBuilt);

        // No gesture is refused: its points are fitted to the limits (magic.md "Casting: mana, gestures and projectiles").
        SpellCast fitted = request;
        FitGesture(table, request.spell, ToQ(request.eye, QPerMetre(simulation.World())), fitted.gesture);
        CastPlanner planner(simulation, table, fitted, ctx, targets, out, tRun);
        if (const SpellRefusal refusal = planner.Prepare(); refusal != SpellRefusal::None) return finish(refusal);
        if (const SpellRefusal refusal = planner.Plan(); refusal != SpellRefusal::None) return finish(refusal);
        planner.Flight();
        if (const SpellRefusal refusal = planner.GuardSpawns(); refusal != SpellRefusal::None) return finish(refusal);
        if (const SpellRefusal refusal = planner.CheckCaps(); refusal != SpellRefusal::None) return finish(refusal);
        if (const SpellRefusal refusal = planner.ChargeMana(); refusal != SpellRefusal::None) return finish(refusal);
        planner.Apply();
        return finish(SpellRefusal::None);
    }

    namespace castplan {

        CastPlanner::CastPlanner(Simulation& simulation, const SpellTable& table, const SpellCast& request, CastContext& ctx,
                                 std::span<const SpellTarget> targets, CastSpellResult& out, uint32_t tRun)
            : simulation(simulation), table(table), ctx(ctx), targets(targets), out(out), cast(request), gesture(request.gesture),
              world(simulation.World()), materials(simulation.Materials()), def(StreamOf(ChargedDef(table, request.spell, request.chargePermille), request.stream)),
              vs(static_cast<double>(world.VoxelSize())), q(QPerMetre(world)), range(ctx.tuning.castRange),
              eyeToFeet(0.0, static_cast<double>(ctx.tuning.eyeHeight), 0.0), tRun(tRun), tZ(ZoneStartTick(table, tRun)),
              heatMap(voxel::WorldTurningTable().maps[voxel::Map_Heat]),
              pitchBurnsOut(simulation.Config().spread && def.fillMap == voxel::Map_Pitch),
              pitchLife(pitchBurnsOut ? kPitchBurnoutTicks : def.lifetimeTicks) {}

        SpellRefusal CastPlanner::Prepare() {
            // The gesture, fitted by CastSpell (FitGesture): its form is the spell's. A drawn shape follows its line; any
            // other spell with points casts at the release point, as a tap (a Dash keeps the look its own move took).
            eyeQ = ToQ(cast.eye, q);
            hasPoints = !gesture.pointsQ.empty();
            line = gesture.kind == GestureKind::Line && gesture.pointsQ.size() >= 2;
            drawn = line && def.drawsLine;
            // A Flow spell is lobbed at the release point; Rising Spire's Rise makes stairs or a bridge from S to E, else
            // the pillar at S.
            lob = hasPoints && FormOf(cast.spell) == Form::Flow;
            riseShape = RiseShapeOn(world, ctx.walls, table, cast.spell, gesture, &out.stats.visits, &out.stats.chunksRead);
            riseDrawn = riseShape.kind == RiseKind::Stairs || riseShape.kind == RiseKind::Bridge;
            // Firestorm Sweep's Line steers its front along the polyline.
            sweepLine = line && cast.spell == kFirestormSweep;
            if (hasPoints && !drawn && !lob && !riseDrawn && !sweepLine && cast.spell != kDash) {
                const bool atStart = riseShape.kind == RiseKind::Pillar ||
                                     (cast.spell == kWildfire && gesture.kind == GestureKind::Rise);
                const glm::dvec3 release = glm::dvec3(atStart ? gesture.pointsQ.front() : gesture.pointsQ.back()) / q;
                if (glm::length(release - cast.eye) > 1.0e-6) cast.dir = glm::vec3(glm::normalize(release - cast.eye));
            }
            // Rising Spire at a wall or a steep face (magic.md "Rising Spire, revised"): stairs from the ground in front of the
            // face up to its top, the top step level with it; at most 6 m high (else the firing post).
            if (cast.spell == kRisingSpire && def.wallStairs && !riseDrawn) {
                const FaceHit wall = CastFaceRay(simulation, cast, range);
                if (wall.hit && wall.normal.y == 0 && InsideWalls(ctx.walls, wall.seed)) {
                    VoxelCache cache(world, ctx.walls);
                    const int32_t metreVoxels = std::max<int32_t>(1, table.metreQ / 16);
                    const glm::ivec3 face = wall.seed - wall.normal;
                    glm::ivec3 ground;
                    if (GroundUnder(cache, wall.seed, 0, 4 * metreVoxels, ground)) {
                        const int32_t cap = ground.y + 6 * metreVoxels;
                        int32_t top = std::max(face.y, ground.y);
                        while (top < cap && IsSupportId(cache.Get(glm::ivec3(face.x, top + 1, face.z)))) ++top;
                        if (top < cap && def.stepRise > 0 && def.stepRun > 0) {
                            const glm::ivec3 E(16 * face.x + 8, 16 * (top + 1), 16 * face.z + 8);
                            SpellGesture probe;
                            probe.kind = GestureKind::Rise;
                            probe.form = static_cast<uint8_t>(Form::Plume);
                            probe.pointsQ = {E + wall.normal * 16 - glm::ivec3(0, 16 * (top - ground.y), 0), E};
                            const RiseShape steps = RiseShapeOf(table, cast.spell, probe);
                            if (steps.kind == RiseKind::Stairs) {
                                const int32_t back = static_cast<int32_t>(steps.steps) * def.stepRun * 16 + 8;
                                probe.pointsQ.front() = glm::ivec3(E.x, 16 * (ground.y + 1), E.z) + wall.normal * back;
                                wallStairs = std::move(probe);
                                riseShape = steps;
                                riseDrawn = true;
                            }
                        }
                    }
                    out.stats.chunksRead += cache.ChunksRead();
                }
            }
            out.stats.riseShape = static_cast<uint8_t>(riseShape.kind);
            riseGesture = wallStairs.pointsQ.empty() ? &gesture : &wallStairs;
            if (drawn) {
                drawnLine = ClampPolyline(gesture.pointsQ, def.drawMinQ, def.drawMaxQ, out.stats.drawnLengthQ);
                out.drawnPointsQ = drawnLine;
            }
            // A drawn shape's segment s lands its line's length before it later, at lineSpeedMs (ceil ticks).
            uint64_t alongQ = 0;
            for (size_t s = 0; s + 1 < drawnLine.size(); ++s) {
                segmentDelay.push_back(TravelTicks(table, alongQ, table.lineSpeedMs));
                alongQ += static_cast<uint64_t>(SegmentQ(drawnLine[s], drawnLine[s + 1]));
            }
            // Enemies stop a projectile that acts at a point (magic.md "Enemies stop spells"); a bore passes through them. The
            // Fireball (spell 9) is a Pierce that acts at a point: enemies stop it.
            stopsAtEnemies = !drawn && !riseDrawn && !sweepLine && !def.noProjectile && cast.spell != kMeteorLeap &&
                             (FormOf(cast.spell) != Form::Pierce || cast.spell == kFireball);
            return SpellRefusal::None;
        }

        SpellRefusal CastPlanner::Plan() {
            if (drawn) return PlanDrawn();
            if (riseDrawn) return PlanRiseDrawn();
            if (cast.spell == kMeteorLeap) return PlanMeteorLeap();
            if (FormOf(cast.spell) == Form::Flow) return PlanFlow();
            switch (cast.spell) {
            case kRebarLance: return PlanRebarLance();
            case kRisingSpire: return PlanRisingSpire();
            case kUpdraft: return PlanUpdraft();
            case kBarricadeWave: return PlanBarricadeWave();
            case kDash: return PlanDash();
            case kPunch: return PlanPunch();
            case kShatterSpike: return PlanShatterSpike();
            case kFlashFreeze: return PlanFlashFreeze();
            case kWildfire: return PlanWildfire();
            case kFireball: return PlanFireball();
            case kFirestormSweep: return PlanFirestormSweep();
            case kIcePeaks: return PlanIcePeaks();
            default: return SpellRefusal::NotBuilt;
            }
        }

        // --- the prologues and steps the families share ---------------------------------------------------

        FaceHit CastPlanner::SpellFaceRay() {
            const FaceHit h = CastFaceRay(simulation, cast, range);
            if (!stopsAtEnemies) return h;
            const glm::dvec3 d = glm::normalize(glm::dvec3(cast.dir));
            const double maxT = h.hit ? glm::length(h.point - cast.eye) : static_cast<double>(range);
            const uint32_t speed = def.speedMs != 0 ? def.speedMs : table.forms[static_cast<size_t>(FormOf(cast.spell))].speedMs;
            const EnemyHit e = FirstEnemy(cast.eye, d, maxT, cast, targets, ctx.tuning, static_cast<double>(speed) / 60.0);
            if (e.t < 0.0) return h;
            out.stats.stoppedPlayer = e.player;
            out.stats.stoppedGoblin = e.goblin;
            return StopFace(world, ctx.walls, cast.eye + d * e.t);
        }

        SpellRefusal CastPlanner::AimFace(FaceHit& hit, bool openSeed) {
            hit = SpellFaceRay();
            if (!hit.hit) return SpellRefusal::Missed;
            out.hitQ = ToQ(hit.point, q);
            out.face = FaceOf(hit.normal);
            if (!InsideWalls(ctx.walls, out.hitQ >> 4)) return SpellRefusal::Outside;
            if (openSeed && !IsOpenId(world.GetVoxel(hit.seed))) return SpellRefusal::Missed;
            return SpellRefusal::None;
        }

        SpellRefusal CastPlanner::PierceAt(const glm::dvec3& d, voxel::WorldRayHit& terrain) {
            terrain = SpellRaycast(world, materials, cast.eye, cast.dir, range);
            // The bore passes through enemies: with no terrain in range the nearest enemy on the line is the hit.
            const double nearest = terrain.hit ? -1.0 : PierceThrough(d, static_cast<double>(range));
            if (!terrain.hit && nearest < 0.0) return SpellRefusal::Missed;
            const glm::dvec3 point = terrain.hit ? terrain.position : cast.eye + d * nearest;
            out.hitQ = ToQ(point, q);
            if (!InsideWalls(ctx.walls, out.hitQ >> 4)) return SpellRefusal::Outside;
            return SpellRefusal::None;
        }

        PierceParams CastPlanner::BoreParams(const glm::ivec3& hitQ, const glm::ivec3& aim) const {
            PierceParams pp;
            pp.hitQ = hitQ;
            pp.aim = aim;
            pp.radiusQ = def.pierceRadiusQ;
            pp.power = def.piercePower;
            pp.budget = def.pierceBudget;
            pp.maxSlices = def.pierceMaxSlices;
            pp.boreCost = &table.boreCost;
            pp.materials = &materials;
            return pp;
        }

        SpellRefusal CastPlanner::RunPlume(const glm::ivec3& seed, const glm::ivec3& normal, uint16_t riseMax, PlumeResult& plume) {
            PlumeParams pp;
            pp.seed = seed;
            pp.axes = FaceAxesOf(normal);
            pp.seedRadius = def.plumeSeedRadius;
            pp.riseMax = riseMax;
            pp.runPops = def.plumeRunPops;
            pp.lateral = def.plumeLateral;
            pp.visitCap = def.plumeVisitCap;
            plume = PlumeOperator(world, ctx.walls, pp);
            out.stats.visits += plume.visits;
            out.stats.chunksRead += plume.chunksRead;
            out.stats.path = static_cast<uint32_t>(plume.rise.size() + plume.run.size());
            out.stats.front = static_cast<uint32_t>(plume.front.size());
            return plume.front.empty() ? SpellRefusal::Missed : SpellRefusal::None;
        }

        FlowResult CastPlanner::RunFlow(const glm::ivec3& seed, const glm::ivec3& normal) {
            FlowParams fp;
            fp.seed = seed;
            fp.axes = FaceAxesOf(normal);
            fp.seedRadius = def.flowSeedRadius;
            fp.fallMax = def.fallMax;
            fp.runPops = def.flowRunPops;
            fp.lateral = def.flowLateral;
            fp.frontCount = def.frontCount;
            fp.visitCap = def.flowVisitCap;
            FlowResult flow = FlowOperator(world, ctx.walls, fp);
            out.stats.visits += flow.visits;
            out.stats.chunksRead += flow.chunksRead;
            out.stats.path = static_cast<uint32_t>(flow.fall.size() + flow.run.size());
            out.stats.front = static_cast<uint32_t>(flow.front.size());
            return flow;
        }

        double CastPlanner::PierceThrough(const glm::dvec3& d, double reach) {
            double nearest = -1.0;
            for (const SpellTarget& t : targets) {
                if (!Hostile(cast, t)) continue;
                const double hitT = RayCapsule(cast.eye, d, glm::dvec3(t.feet), ctx.tuning.radius, ctx.tuning.height, reach);
                if (hitT < 0.0) continue;
                direct.push_back(SpellDamage{t.player, def.directDamage, cast.player, cast.spell});
                ++out.stats.pierced;
                if (nearest < 0.0 || hitT < nearest) nearest = hitT;
            }
            for (const SpellStopper& st : cast.stoppers) {
                const double hitT = RayCapsule(cast.eye, d, glm::dvec3(st.feet), st.radius, st.height, reach);
                if (hitT < 0.0) continue;
                if (goblinDirect.empty() || goblinDirect.back().goblin != st.goblin) {   // a foe of several volumes is hit once
                    goblinDirect.push_back(SpellDamage{0, def.directDamage, cast.player, cast.spell, 1, st.goblin});
                    ++out.stats.pierced;
                }
                if (nearest < 0.0 || hitT < nearest) nearest = hitT;
            }
            return nearest;
        }

        double CastPlanner::BoreReach(const voxel::ShapeQ& capsule, const glm::ivec3& fromQ) const {
            return glm::length(glm::dvec3(capsule.b - fromQ)) / q;
        }

        Zone CastPlanner::ZoneFrom(const ZoneDef& zd, const voxel::ShapeQ& shape) const {
            Zone z;
            z.kind = zd.kind;
            z.teamMask = ZoneTeamMask(zd.target, cast.team, cast.pvp);
            // fight.md "Open-world PvP": an Enemies zone of a player never acts on the caster or a living member of its party
            // (whatever team a client believes it is on).
            if (zd.target == ZoneTarget::Enemies && cast.player != 0) {
                size_t n = 0;
                z.spared[n++] = cast.player;
                if (cast.party != 0)
                    for (const SpellTarget& t : targets)
                        if (n < z.spared.size() && t.player != cast.player && t.party == cast.party) z.spared[n++] = t.player;
            }
            z.shape = shape;
            z.startTick = tZ;
            z.duration = zd.durationTicks;
            z.strength[0] = zd.strength[0];
            z.strength[1] = zd.strength[1];
            return z;
        }

        Zone CastPlanner::ZoneOf(ZoneKind kind, const voxel::ShapeQ& shape) const {
            Zone z = ZoneFrom(def.zone, shape);
            z.kind = kind;
            return z;
        }

        int CastPlanner::NewOwner(uint8_t layer, uint8_t expiryMap, uint32_t lifetime, const voxel::ShapeQ* shape, uint32_t delay) {
            // [spread-S2] The fire rule burns the pitch out; its expiry stays as the backstop, twice the longest burn after
            // the fill lands (CastPlanner::Apply), so a fire the credits slowed still ends.
            const bool fromLanding = pitchBurnsOut && layer == 0 && expiryMap == def.expiryMap;
            if (fromLanding) lifetime = kPitchBackstopTicks;
            ownerLife.push_back(lifetime);
            ownerFromLanding.push_back(fromLanding);
            KnitOwnerInfo info;
            info.layer = layer;
            info.expiryMap = expiryMap;
            info.caster = cast.player;
            info.casterTeam = cast.team;
            info.spell = cast.spell;
            info.dueTick = tRun + delay + lifetime;
            if (shape != nullptr) {
                info.hasShape = true;
                info.shape = *shape;
            }
            owners.push_back(info);
            return static_cast<int>(owners.size() - 1);
        }

        bool CastPlanner::GuardCells(std::span<const glm::ivec3> cells, std::vector<glm::ivec3>& kept, bool atRun) const {
            if (cells.empty()) return true;
            glm::ivec3 lo, hi;
            CellBox(cells, lo, hi);
            const FillGuard guard(simulation, ctx.tuning, atRun ? targets : std::span<const SpellTarget>{}, lo, hi - glm::ivec3(1));
            for (const glm::ivec3& c : cells) {
                const SpawnCell spawn = SpawnCellOf(ctx.spawns, cast.team, c);
                if (spawn == SpawnCell::Enemy) return false;
                if (spawn == SpawnCell::Free && !guard.Takes(c)) kept.push_back(c);
            }
            return true;
        }

        void CastPlanner::HeatContact(VoxelCache& cache, std::span<const glm::ivec3> cells) {
            const std::vector<glm::ivec3> contact = ContactChangedBy(cache, cells, heatMap);
            if (contact.empty()) return;
            nowOps.push_back({MapCellsOp(voxel::Map_Heat, contact), NewOwner(1, voxel::Map_Cool, def.heatLifetimeTicks, nullptr)});
            out.stats.heated += static_cast<uint32_t>(contact.size());
            hotFor = std::max<uint32_t>(hotFor, def.heatLifetimeTicks);
            turns = true;
        }

        void CastPlanner::PitchFill(std::vector<glm::ivec3> kept) {
            if (kept.empty()) return;
            out.stats.planned += static_cast<uint32_t>(kept.size());
            nowOps.push_back({MapCellsOp(def.fillMap, kept), NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
            hotFor = std::max<uint32_t>(hotFor, pitchLife);
        }

        SpellRefusal CastPlanner::GuardPool(std::vector<std::pair<FlowKey, glm::ivec3>>& candidates, std::vector<glm::ivec3>& cells,
                                            std::vector<glm::ivec3>& kept) const {
            std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            if (candidates.size() > def.fillCap) candidates.resize(def.fillCap);
            for (const auto& [key, c] : candidates) cells.push_back(c);
            if (!GuardCells(cells, kept)) return SpellRefusal::NearSpawn;
            if (kept.empty()) return SpellRefusal::Missed;
            return SpellRefusal::None;
        }

        // --- 2-5: the flight, the spawn guard, the caps, the mana -----------------------------------------

        void CastPlanner::Flight() {
            // The effects land on arrival, a zone at max(the arrival, the lead) (magic.md "Casting: mana, gestures and
            // projectiles"). Punch and Dash fly nothing; a drawn shape's projectile flies to the line's first point.
            if (arcFlight >= 0) {
                out.flightTicks = static_cast<uint8_t>(arcFlight);
            } else if (!def.noProjectile) {
                const Form form = FormOf(cast.spell);
                const uint32_t speed = def.speedMs != 0 ? def.speedMs : table.forms[static_cast<size_t>(form)].speedMs;
                out.flightTicks = FlightTicks(table, eyeQ, out.hitQ, speed, form == Form::Flow);
            }
            arrival = tRun + out.flightTicks;
            tZ = std::max(arrival, ZoneStartTick(table, tRun));
            out.zoneTick = tZ;
            if (hotFor > 0) ctx.hotUntil = std::max(ctx.hotUntil, arrival + hotFor + 1u);
            zoneExtras.resize(zones.size());
            for (size_t i = 0; i < zones.size(); ++i) zones[i].zone.startTick = std::max(tZ, tRun + zoneExtras[i].minStart);
        }

        SpellRefusal CastPlanner::GuardSpawns() const {
            // Every op box and every zone box of the plan, in one list.
            std::vector<std::pair<glm::ivec3, glm::ivec3>> boxes;
            const auto add = [&boxes](const WorldOp& op) {
                glm::ivec3 lo, hi;
                op.Bounds(lo, hi);
                boxes.emplace_back(lo, hi);
            };
            for (const PlannedOp& planned : preOps) add(planned.op);
            for (const PlannedOp& planned : nowOps) add(planned.op);
            for (const BlastSite& site : bores) add(site.carve);
            for (const auto& [op, delay] : laterOps) add(op);
            for (const auto& [planned, tick] : timedOps) add(planned.op);
            if (shatter) {
                glm::ivec3 lo, hi;
                voxel::SphereVoxelBounds(shatterSphere, lo, hi);
                boxes.emplace_back(lo, hi);
            }
            for (const PlannedBand& band : bands) add(band.op);
            if (blow) add(blowOp);
            for (const PlannedZone& pz : zones) {
                glm::ivec3 lo, hi;
                ZoneVoxelBox(pz.zone, lo, hi);
                boxes.emplace_back(lo, hi);
            }
            // A held box (CastContext::held: the held castle box of castle-siege.md "Phases") is judged where the ops land.
            for (const auto& [lo, hi] : boxes) {
                if (glm::all(glm::lessThan(lo, hi)))
                    for (const auto& [hMin, hMax] : ctx.held)
                        if (BoxesMeet(lo, hi, hMin, hMax)) return SpellRefusal::Held;
                if (MeetsEnemySpawn(ctx.spawns, cast.team, lo, hi)) return SpellRefusal::NearSpawn;
            }
            return SpellRefusal::None;
        }

        SpellRefusal CastPlanner::CheckCaps() const {
            if (out.stats.planned > 0 && ctx.registry.LiveVoxels(0) + out.stats.planned > kMaxConjuredPerRegion) return SpellRefusal::TooMuchConjured;
            if (turns && ctx.registry.LiveVoxels(1) >= kMaxTurnedPerRegion) return SpellRefusal::TooMuchConjured;
            if (zones.empty()) return SpellRefusal::None;
            ZoneSet& set = simulation.Zones();
            if (set.LiveOrPendingAt(tRun) + zones.size() > ctx.maxZones + cancels.size() || set.Size() + zones.size() > kMaxZoneRecords)
                return SpellRefusal::TooManyZones;
            if (cast.player != 0) {
                size_t own = 0;
                for (const auto& [id, owner] : ctx.zoneOwners) {
                    if (owner.caster != cast.player) continue;
                    const Zone* z = set.Find(id);
                    const bool ending = std::any_of(cancels.begin(), cancels.end(), [id](const auto& c) { return c.first == id; });
                    if (z != nullptr && z->EndTick() > tRun && !ending) ++own;
                }
                if (own + zones.size() > ctx.maxZonesPerPlayer) return SpellRefusal::TooManyZones;
            }
            return SpellRefusal::None;
        }

        SpellRefusal CastPlanner::ChargeMana() {
            if (cast.player == 0) return SpellRefusal::None;
            const uint32_t metre = std::max<uint32_t>(table.metreQ, 1);
            const uint32_t cost = cast.stream ? uint32_t{def.manaCost}
                                : shapeLengthQ > 0 ? table.drawBaseMana + static_cast<uint32_t>(uint64_t{table.drawManaPerMetre} * shapeLengthQ / metre)
                                                   : SpellManaCostAt(table, cast.spell, drawn ? gesture : SpellGesture{}, cast.chargePermille);
            CasterState& caster = ctx.casters[cast.player];
            const uint16_t have = ManaAt(table, caster, tRun);
            if (have < cost) {
                if (cast.stream) caster.dry = true;   // the stream runs dry until the hold ends
                return SpellRefusal::NoMana;
            }
            caster.mana = static_cast<uint16_t>(have - cost);
            caster.manaTick = tRun;
            out.manaCost = static_cast<uint16_t>(cost);
            return SpellRefusal::None;
        }
    }
}
