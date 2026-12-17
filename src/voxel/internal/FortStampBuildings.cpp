module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

import :fortplanner;

// Hollowkeep's stamper, the buildings' shapes: the lean-tos, the scaffolds, the blocks (towers, gate towers, the keep)
// and the mage tower. FortStamper::Stamp (FortStamp.cpp) calls them record by record.

namespace vortex::voxel::fortplan {

    void FortStamper::LeanTo(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        const float len = Length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len, in = r.out;
        const float depth = r.half;
        const bool granary = r.building == FortBuilding::Granary;
        const bool hearth = r.building == FortBuilding::Forge || r.building == FortBuilding::Kitchen || r.building == FortBuilding::Armory;
        const bool earth = r.building == FortBuilding::Stables || r.building == FortBuilding::Forge || r.building == FortBuilding::Kitchen;
        const float floorTop = r.lo + (granary ? 0.75f : 0.0f);
        const int storeys = int(r.height);
        const float shell = 2.0f * vs;   // 1 in 2: worldgen.md C5
        const int doorBay = int(std::floor(len / 4.0f));
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const glm::vec2 p = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                const float t = Dot(p, d), w = Dot(p, in);
                if (t < -0.25f || t > len + 0.25f || w < -0.25f || w > depth + 0.5f) continue;
                const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                const float roofY = r.hi - 0.5f * std::max(0.0f, w);
                const bool inside = t >= 0.0f && t <= len && w >= 0.0f && w <= depth;
                const bool front = w >= depth - 0.25f, end = t < 0.25f || t > len - 0.25f;
                const int bay = int(std::floor(t / 2.0f));
                const float inBay = t - 2.0f * float(bay);
                const bool post = inBay < 0.25f || t > len - 0.25f || w < 0.25f;
                const bool chimney = hearth && std::abs(t - 1.0f) < 0.375f && std::abs(w - 0.75f) < 0.375f;
                const bool flue = hearth && std::abs(t - 1.0f) < 0.125f && std::abs(w - 0.75f) < 0.125f;
                const bool fire = hearth && std::abs(t - 1.0f) < 0.75f && w < 1.5f;
                const bool stair = storeys > 1 && t > len - 4.25f && t < len - 0.25f && w >= 0.25f && w < 1.25f;
                const bool staddle = granary && std::abs(inBay - 1.0f) < 0.25f && (std::abs(w - 0.5f) < 0.25f || std::abs(w - (depth - 0.5f)) < 0.25f);
                const float top = chimney ? roofY + 1.5f : roofY;
                const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo) - 0.5f) / vs)));
                for (int y = y0; y < hi.y; ++y) {
                    const float ym = (float(y) + 0.5f) * vs;
                    if (ym >= top) break;
                    if (chimney && ym >= floorTop) {
                        set(x, y, z, flue && ym >= floorTop + 1.0f ? 0 : m.brick);
                        continue;
                    }
                    if (ym >= roofY - shell) {
                        set(x, y, z, r.id);   // the roof, overhanging 0.25 m at the ends and 0.5 m at the front
                        continue;
                    }
                    // The front's frame stands a voxel proud of its infill: posts, the sill, the storey plates, the braces
                    // and the joists' ends.
                    if (w > depth && w <= depth + vs && t >= 0.0f && t <= len && ym >= floorTop && ym < roofY - shell) {
                        const float rel = ym - floorTop, storeyRel = rel - 3.0f * std::floor(rel / 3.0f);
                        const bool brace = (bay == 0 || t > len - 2.0f) && std::abs((t > len - 2.0f ? len - t : t) - storeyRel * 0.6667f) < 0.15f;
                        const bool joistEnd = storeys > 1 && rel >= 2.75f && rel < 3.0f && t + 50.0f - std::floor(t + 50.0f) < 0.25f;
                        const bool door = bay == doorBay && inBay >= 0.25f && inBay < 1.75f && rel < 2.25f;
                        if (!door && (inBay < 0.25f || t > len - 0.25f || rel < 0.25f || storeyRel >= 2.75f || brace || joistEnd)) set(x, y, z, m.wood);
                        continue;
                    }
                    if (!inside) continue;
                    if (ym >= roofY - shell - 0.25f && t + 50.0f - std::floor(t + 50.0f) < 0.25f) {
                        set(x, y, z, m.wood);   // rafters every metre
                        continue;
                    }
                    if (ym < floorTop) {
                        if (granary) {
                            if (ym >= g - 0.5f && staddle) set(x, y, z, m.ashlar);
                            else if (ym >= floorTop - 0.25f) set(x, y, z, m.planks);
                            continue;
                        }
                        if (ym < g - 0.5f) continue;
                        const bool rim = front || end;
                        set(x, y, z, ym >= floorTop - 0.25f && !rim ? (earth ? m.dirt : m.planks) : (rim ? m.ashlar : m.rubbleCore));
                        continue;
                    }
                    const float rel = ym - floorTop;
                    if (fire && rel < 0.75f) {
                        set(x, y, z, m.brick);   // the hearth (forge) or the oven (kitchen)
                        continue;
                    }
                    if (stair && rel < 3.25f && rel < (t - (len - 4.25f)) * 0.8125f) {
                        set(x, y, z, m.planks);   // a straight stair along the end wall to the upper floor
                        continue;
                    }
                    if (storeys > 1 && rel >= 3.0f && rel < 3.25f && !stair && !(front || end)) {
                        set(x, y, z, m.planks);   // the upper floor
                        continue;
                    }
                    if (storeys > 1 && rel >= 2.75f && rel < 3.0f && !stair && !(front || end) && t + 50.0f - std::floor(t + 50.0f) < 0.25f) {
                        set(x, y, z, m.wood);   // its joists
                        continue;
                    }
                    if (front || end) {
                        // The frame: posts every bay, the sill, a plate at each storey, a brace in the end bays.
                        const float storeyRel = rel - 3.0f * std::floor(rel / 3.0f);
                        const bool sill = rel < 0.25f, plate = storeyRel >= 2.75f;
                        const bool brace = front && (bay == 0 || t > len - 2.0f) && std::abs((t > len - 2.0f ? len - t : t) - storeyRel * 0.6667f) < 0.15f;
                        const bool framePost = front ? post : (w < 0.25f || w > depth - 0.25f);
                        // Openings: the door in the middle bay, windows in every other bay, on each storey.
                        const bool door = front && bay == doorBay && inBay >= (r.building == FortBuilding::Stables ? 0.25f : 0.5f) &&
                                          inBay < (r.building == FortBuilding::Stables ? 1.75f : 1.5f) && rel < 2.25f && rel >= 0.25f;
                        const bool window = front && bay != doorBay && bay % 2 == 1 && inBay >= 0.625f && inBay < 1.375f && storeyRel >= 1.25f &&
                                            storeyRel < 2.0f;
                        if (door || window) set(x, y, z, 0);
                        else if (framePost || sill || plate || brace) set(x, y, z, m.wood);
                        else set(x, y, z, m.wattleDaub);
                        continue;
                    }
                    set(x, y, z, 0);   // inside
                }
            }
    }

    void FortStamper::Scaffold(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        constexpr float kLift = 2.5f;
        const float len = Length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len, n = r.out;
        const float rise0 = r.height;   // the ground flight's rise to the lowest deck (0: the deck lies on the ground; < 0: none)
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const glm::vec2 p = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                const float t = Dot(p, d), s = Dot(p, n);
                if (t < -0.25f || t > len + 0.25f || s < 0.0f || s > 3.75f) continue;
                const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                const float inBay = t + 50.0f - 2.0f * std::floor((t + 50.0f) / 2.0f);
                const bool atBay = inBay < 0.25f || t > len - 0.25f;
                const bool innerRow = s >= 1.25f && s < 1.5f, outerRow = s >= 3.5f && s < 3.75f;
                const bool deckRow = s >= 1.25f && s < 3.75f, lane = s >= 1.75f && s < 2.5f;
                // A flight's run from its foot: from a's end on even lifts, from b's on odd ones and the ground's.
                const float runEven = t - 0.5f, runOdd = (len - 0.5f) - t;
                // Under the top 2.5 m of the flight that comes up to a deck: the deck is open there, no putlog crosses.
                const auto underFlight = [&](int deckLift) {
                    if (deckLift >= 1) {
                        const float run = (deckLift - 1) % 2 == 0 ? runEven : runOdd;
                        return run >= 0.0f && run < kLift;
                    }
                    return rise0 > 0.0f && runOdd >= 0.0f && runOdd >= rise0 - kLift && runOdd < rise0;
                };
                const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo) - 0.25f) / vs)));
                for (int y = y0; y < hi.y; ++y) {
                    const float ym = (float(y) + 0.5f) * vs;
                    if (ym >= r.hi + 1.25f) break;
                    // Standards from the ground to 1 m over the top deck.
                    if ((innerRow || outerRow) && atBay) {
                        if (ym >= g - 0.25f) set(x, y, z, m.wood);
                        continue;
                    }
                    const int lift = int(std::floor((ym - r.lo) / kLift));   // the deck under this height (-1: below the lowest)
                    const float deck = r.lo + kLift * float(lift), rel = ym - deck;
                    const bool topDeck = deck >= r.hi - 0.01f;
                    if (lift < 0) {
                        if (rise0 == 0.0f) {
                            if (deckRow && ym >= g - 0.25f) set(x, y, z, m.planks);   // the lowest deck stands on the ground
                            continue;
                        }
                        // The ground flight, solid from the ground up to its step.
                        if (lane && runOdd >= 0.0f && runOdd < rise0 && ym < r.lo - rise0 + (std::floor(runOdd / 0.25f) + 1.0f) * 0.25f) {
                            set(x, y, z, m.planks);
                            continue;
                        }
                    }
                    if (topDeck) {
                        if (rel < 0.25f && !(lane && underFlight(lift))) set(x, y, z, m.planks);   // out to the face
                        else if (outerRow && rel >= 1.125f) set(x, y, z, m.wood);                    // the top rail
                        continue;
                    }
                    // The flight from this deck to the next: 0.25 m steps every 0.25 m.
                    const float run = lift % 2 == 0 ? runEven : runOdd;
                    if (lift >= 0 && lane && run >= 0.0f && run < kLift && rel < (std::floor(run / 0.25f) + 1.0f) * 0.25f) {
                        set(x, y, z, m.planks);
                        continue;
                    }
                    // The next deck's ledgers along both rows of standards and its putlogs at each bay.
                    if (rel >= kLift - 0.25f && (lift >= 0 || (lift == -1 && rise0 != 0.0f)) && ((innerRow || outerRow) || (atBay && !underFlight(lift + 1)))) {
                        set(x, y, z, m.wood);
                        continue;
                    }
                    if (lift >= 0 && rel < 0.25f && deckRow && !(lane && underFlight(lift))) set(x, y, z, m.planks);
                }
            }
    }

    void FortStamper::Block(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        if (r.block == FortBlock::MageTower) {
            MageTower(r, lo, hi);
            return;
        }
        const glm::vec2 o = r.b, side(-o.y, o.x);
        const bool isKeep = r.block == FortBlock::Keep;
        const float R = r.half;
        const float first = isKeep ? 5.0f : 3.0f, step = isKeep ? 6.0f : 3.0f;
        const FortStair stair = FortStairOf(r);
        const glm::vec2 shaft(Dot(stair.centre - r.a, o), Dot(stair.centre - r.a, side));
        const float shaftR2 = stair.radius * stair.radius;
        const float towerShell = r.block == FortBlock::GateTower ? kGateTowerShell : 1.5f;
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                const float u = Dot(p - r.a, o), v = Dot(p - r.a, side);
                const float au = std::abs(u), av = std::abs(v);
                const float square = std::max(au, av);
                const float dist = isKeep || u <= 0.0f ? square : std::max(std::max(u, av), (u + av) * 0.70710678f);
                if (dist > R + kBatterMax + 0.25f) continue;
                const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                // The batter is a skirt at the block's foot: 3 m over the lower of the column's ground and the
                // floor, so a high ground beside a tower does not raise it up to a wall walk's door.
                const float batterTop = std::min(g, r.lo) + kBlockBatter;
                // What depends on the column only: the stair, the corners, the openings' geometry.
                const glm::vec2 q(u, v), sq = q - shaft;
                const float sr2 = Dot(sq, sq);
                const bool inShaft = sr2 < shaftR2, newel = sr2 < 0.04f;
                const float stepBase = inShaft && !newel ? 0.25f * float((Sector(sq) + stair.phase) % 12 + 1) : 0.0f;
                const bool turret = isKeep && R - au < 2.5f && R - av < 2.5f;
                const bool squareCorner = isKeep || u < 0.0f;
                const float along = au >= av ? v : u;
                const bool machi = (r.trim & FortTrim_Machicolations) != 0 && !turret;
                const bool corbel = machi && (along + 50.0f) - 1.5f * std::floor((along + 50.0f) / 1.5f) < 0.75f;
                const float parapetIn = machi ? R + 0.25f : R - 0.5f, parapetOut = machi ? R + 0.75f : R;
                const bool joistColumn = u + 50.0f - std::floor(u + 50.0f) < 0.25f;
                const bool frontDoor = av < (isKeep ? 1.0f : 0.5f) && (isKeep ? u > 0.0f : u < 0.0f) && (r.trim & FortTrim_NoBackDoor) == 0;
                // A walk door: within 0.5 m either side of its walk's centre line, on the line's way out.
                const auto onWalk = [&](float du, float dv, glm::vec2 d) {
                    const float qu = u - du, qv = v - dv;
                    return std::abs(qu * d.y - qv * d.x) < 0.5f && u * d.x + v * d.y > 0.0f;
                };
                const bool leftDoor = !isKeep && r.walkLeft > -1.0e29f && onWalk(r.walkLeftU, r.walkLeftV, r.walkLeftDir);
                const bool rightDoor = !isKeep && r.walkRight > -1.0e29f && onWalk(r.walkRightU, r.walkRightV, r.walkRightDir);
                // Slits and windows through the shell: the lateral offset and depth from each face's direction.
                float slitLateral[4], slitDepth[4];
                int slits = 0;
                const auto addSlit = [&](glm::vec2 dir) {
                    const float radial = Dot(q, dir);
                    if (radial <= 0.0f) return;
                    slitLateral[slits] = std::abs(Cross(dir, q));
                    slitDepth[slits] = R - radial;
                    ++slits;
                };
                float windowOff = 1.0e30f;   // the keep's upper storeys: distance from the nearest window's middle
                float windowRadial = 0.0f;
                if (isKeep) {
                    for (const glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)}) {
                        const float radial = Dot(q, dir), off = std::abs(std::abs(Cross(dir, q)) - 2.5f);
                        if (radial > 0.0f && off < windowOff) {
                            windowOff = off;
                            windowRadial = radial;
                        }
                    }
                    for (const glm::vec2 dir : {glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1), glm::vec2(1, 0)}) addSlit(dir);
                } else {
                    for (const glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(0.70710678f, 0.70710678f), glm::vec2(0.70710678f, -0.70710678f)}) addSlit(dir);
                }
                const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo - 0.5f) - kFoundation) / vs)));
                const bool plainFace = (r.caps & 1) != 0;
                // An unfinished tower: its shell stops raggedly in its top 2 m; no roof slab, no crown.
                const bool unfinished = (r.trim & FortTrim_Unfinished) != 0;
                const float builtTo = unfinished ? r.hi - 2.0f + 1.75f * Ragged(x >> 2, z >> 2) : r.hi;
                // How far this column's face turns from the sun (damp on the batter), once per column.
                const glm::vec2 radial = o * u + side * v;
                const float shadeFacing = (radial.x * kShadeX + radial.y * kShadeZ) / std::max(Length(radial), 1.0e-3f);
                const int dampAlong = int(std::floor((u + v) * 2.0f));
                for (int y = y0; y < hi.y; ++y) {
                    const float ym = (float(y) + 0.5f) * vs;
                    // Inside, the top storey is open from 2 m under the top; the shell stops at its ragged height.
                    if (unfinished && (ym >= builtTo || (dist < R - towerShell && ym >= r.hi - 2.0f))) continue;
                    if (ym >= r.hi) {
                        const float crown = turret ? r.hi + 2.5f : r.hi;
                        if (turret && ym < crown && dist <= R) {
                            set(x, y, z, m.ashlar);
                        } else if (dist <= parapetOut && dist >= parapetIn && ym >= crown &&
                                   (ym < crown + (turret ? 0.0f : kParapet) || (ym < crown + (turret ? 0.0f : kParapet) + kMerlon && Merlon(along + 50.0f)))) {
                            set(x, y, z, m.ashlar);
                        }
                        continue;
                    }
                    const float rel = ym - r.lo - first;
                    // A landing at each wall walk; the storey floors keep out of the 2.5 m over it, so its door is clear,
                    // and out of the 2 m under it, so no floor lies under a landing with less than a head's room.
                    const bool landing = (v > 0.0f && ym >= r.walkLeft - 0.25f && ym < r.walkLeft) || (v <= 0.0f && ym >= r.walkRight - 0.25f && ym < r.walkRight);
                    const bool overWalk = (ym >= r.walkLeft - 2.25f && ym < r.walkLeft + 2.5f) || (ym >= r.walkRight - 2.25f && ym < r.walkRight + 2.5f);
                    const bool floorRow = !overWalk && rel >= 0.0f && rel - step * std::floor(rel / step) < 0.25f;
                    const bool joistRow = !overWalk && joistColumn && rel + 0.25f >= 0.0f &&
                                          (rel + 0.25f) - step * std::floor((rel + 0.25f) / step) < 0.25f;
                    const bool band = !plainFace && ((rel >= 0.0f && rel - step * std::floor(rel / step) < 0.25f) || (isKeep && ym >= r.lo + 8.0f && ym < r.lo + 8.25f));
                    // The door: at the back of a tower (to the bailey), at the front of the keep (to the gate),
                    // through the shell and the batter in front of it.
                    if (frontDoor && ym >= r.lo && ym < r.lo + (isKeep ? 2.4f : 2.25f) && dist >= R - (isKeep ? 3.0f : towerShell)) {
                        set(x, y, z, 0);
                        continue;
                    }
                    // Machicolations: 3 stepped corbels (0.25, 0.5, 0.75 m out) in the top 1.125 m; nothing
                    // between them, so the gallery behind the parapet has drop holes.
                    if (corbel && dist > R && ym >= r.hi - 1.125f) {
                        const float out = ym < r.hi - 0.75f ? 0.25f : (ym < r.hi - 0.375f ? 0.5f : 0.75f);
                        if (dist <= R + out) {
                            set(x, y, z, m.ashlar);
                            continue;
                        }
                    }
                    // Doors from the wall walks into a flank tower, on each walk's centre line, through the shell and the
                    // 0.25 m outside it (a curtain's parapet that reaches into the tower is cut there too).
                    const bool walkDoor = dist <= R + 0.25f && dist >= R - towerShell &&
                                          ((leftDoor && ym >= r.walkLeft && ym < r.walkLeft + 2.25f) ||
                                           (rightDoor && ym >= r.walkRight && ym < r.walkRight + 2.25f));
                    if (walkDoor) {
                        set(x, y, z, 0);
                        continue;
                    }
                    const float outer = R + std::max(Batter(ym, batterTop), band && ym >= batterTop ? 0.125f : 0.0f);
                    // A voxel proud of the shell over the batter: quoins at the square corners, dressed surrounds round
                    // the slits and the keep's windows.
                    if (dist > R && dist <= R + vs && ym >= batterTop && ym < r.hi - 1.25f) {
                        bool proud = squareCorner && (isKeep || !plainFace) && au > R - 0.75f && av > R - 0.75f && Quoin(R + vs - au, R + vs - av, ym - r.lo);
                        const float floorAt = ym < r.lo + first ? r.lo : r.lo + first + step * std::floor((ym - r.lo - first) / step) + 0.25f;
                        const float inStorey = ym - floorAt;
                        if (isKeep && floorAt >= r.lo + 8.0f) {
                            proud = proud || (windowOff < 0.625f && inStorey >= 0.75f && inStorey < 2.5f && windowOff >= 0.375f) ||
                                    (windowOff < 0.625f && inStorey >= 0.75f && inStorey < 0.9f);
                        } else {
                            for (int i = 0; i < slits && !proud; ++i)
                                proud = slitLateral[i] < 0.375f && slitLateral[i] >= 0.07f && inStorey >= 0.5f && inStorey < 2.5f;
                        }
                        if (proud) {
                            set(x, y, z, m.graniteQuoin);
                            continue;
                        }
                    }
                    if (dist > outer) continue;
                    // No batter over a tower's door: where the ground steps there, its tip would hang free.
                    if (frontDoor && !isKeep && dist > R && ym >= r.lo) continue;
                    const float shell = isKeep ? (ym < r.lo + 8.0f ? 3.0f : 2.0f) : towerShell;
                    if (dist < R - shell) {
                        uint8_t id = 0;
                        if (inShaft && ym >= r.lo) id = newel || Step(ym - r.lo, stepBase) ? m.ashlar : 0;
                        else if (ym < r.lo - 0.5f) id = m.rubbleCore;
                        else if (ym < r.lo) id = isKeep ? m.bedrock : m.ashlar;
                        else if (ym >= r.hi - 0.5f) id = m.ashlar;
                        else if (floorRow || landing) id = m.planks;
                        else if (joistRow) id = m.wood;
                        set(x, y, z, id);
                        continue;
                    }
                    // Openings by storey: slits splaying inward; the keep's upper storeys have round-headed windows.
                    const float storeyFloor = ym < r.lo + first ? r.lo : r.lo + first + step * std::floor((ym - r.lo - first) / step) + 0.25f;
                    const float inStorey = ym - storeyFloor;
                    bool opening = false;
                    if (dist <= R && inStorey >= 0.75f && inStorey < 2.25f) {
                        if (isKeep && storeyFloor >= r.lo + 8.0f) {
                            const float head = inStorey - 1.775f;
                            opening = windowRadial > R - shell - 0.01f && windowOff < 0.375f && inStorey >= 0.9f &&
                                      (head < 0.0f || windowOff * windowOff + head * head < 0.140625f);
                        } else {
                            // The keep's front slit only above the door's storey.
                            const int count = isKeep && storeyFloor <= r.lo ? slits - (Dot(q, glm::vec2(1, 0)) > 0.0f ? 1 : 0) : slits;
                            for (int i = 0; i < count && !opening; ++i) opening = Slit(slitLateral[i], slitDepth[i], shell);
                            // Gate towers: cross slits, the cross bar 0.75 m wide at the slit's middle.
                            if (r.block == FortBlock::GateTower && inStorey >= 1.375f && inStorey < 1.5f && u > 0.0f && av < 0.375f) opening = true;
                        }
                    }
                    if (opening) {
                        set(x, y, z, 0);
                        continue;
                    }
                    uint8_t id = dist > R - 0.25f ? Tone(m, along, ym) : m.ashlar;   // the faces: coursed blocks of 3 tones
                    if (ym < batterTop || dist > R || (isKeep && !plainFace && ym < r.lo + 8.0f)) {
                        id = Damp(shadeFacing, outer - dist, ym - g, dampAlong) ? m.graniteDamp : m.granite;
                    }
                    else if (squareCorner && Quoin(R - au, R - av, ym - r.lo)) id = m.graniteQuoin;
                    set(x, y, z, id);
                }
            }
    }

    void FortStamper::MageTower(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        const glm::vec2 o = r.b, side(-o.y, o.x);
        // An octagon with a plain shell (no batter: it stands free on the core's floor), granite quoins on its 8
        // corners, plank floors on joists every storey, an ashlar deck with a parapet 1 m high, the stair in
        // its shaft, slits on 3 of its diagonal faces, the door at its back and the walk's door on its front.
        const float R = r.half, inner = R - kMageTowerShell, height = r.hi - r.lo;
        const FortStair stair = FortStairOf(r);
        const glm::vec2 shaft(Dot(stair.centre - r.a, o), Dot(stair.centre - r.a, side));
        const float walk = std::max(r.walkLeft, r.walkRight);
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                const float u = Dot(p - r.a, o), v = Dot(p - r.a, side), au = std::abs(u), av = std::abs(v);
                const float straight = std::max(au, av), diagonal = (au + av) * 0.70710678f;
                const float dist = std::max(straight, diagonal);
                if (dist > R) continue;
                const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                const glm::vec2 sq = glm::vec2(u, v) - shaft;
                const float sr2 = Dot(sq, sq);
                const bool inShaft = sr2 < stair.radius * stair.radius, newel = sr2 < 0.04f;
                const float stepBase = inShaft && !newel ? 0.25f * float((Sector(sq) + stair.phase) % 12 + 1) : 0.0f;
                const bool joistColumn = u + 50.0f - std::floor(u + 50.0f) < 0.25f;
                const bool backDoor = av < 0.5f && u < 0.0f, frontDoor = walk > -1.0e29f && av < 0.5f && u > 0.0f;
                // A slit on the diagonal faces away from the front's right (the athanor's flue stands there).
                const bool slitFace = !(u > 0.0f && v > 0.0f) && diagonal > straight;
                const float slitLateral = std::abs(au - av) * 0.70710678f;
                const float along = straight >= diagonal ? (au >= av ? v : u) : (au - av) * 0.70710678f;
                // A corner: where a straight face meets a diagonal one; courses of 0.375 m alternate 0.5 and 0.25 m.
                const float corner = std::abs(straight - diagonal);
                const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo - 0.5f) - kFoundation) / vs)));
                for (int y = y0; y < hi.y; ++y) {
                    const float ym = (float(y) + 0.5f) * vs, rel = ym - r.lo;
                    const bool quoin = corner < (int(std::floor((rel + 50.0f) / 0.375f)) % 2 == 0 ? 0.5f : 0.25f) && dist > R - 0.5f;
                    if (ym >= r.hi) {
                        if (dist >= R - 0.5f && ym < r.hi + 1.0f) set(x, y, z, quoin ? m.graniteQuoin : m.ashlar);
                        continue;
                    }
                    if (dist > inner) {
                        if (rel >= 0.0f && ((backDoor && rel < 2.25f) || (frontDoor && ym >= walk && ym < walk + 2.25f))) {
                            set(x, y, z, 0);
                            continue;
                        }
                        const float inStorey = rel - kMageTowerStorey * std::floor(rel / kMageTowerStorey);
                        if (slitFace && rel >= 0.0f && inStorey >= 0.75f && inStorey < 2.25f && ym < r.hi - 0.5f &&
                            Slit(slitLateral, R - diagonal, kMageTowerShell)) {
                            set(x, y, z, 0);
                            continue;
                        }
                        uint8_t id = dist > R - 0.25f ? Tone(m, along, ym) : m.ashlar;
                        if (rel < 0.0f) id = m.granite;
                        else if (quoin) id = m.graniteQuoin;
                        set(x, y, z, id);
                        continue;
                    }
                    uint8_t id = 0;
                    if (inShaft && rel >= 0.0f) id = newel || Step(rel, stepBase) ? m.ashlar : 0;
                    else if (rel < -0.5f) id = m.rubbleCore;
                    else if (rel < 0.0f) id = m.ashlar;
                    else if (ym >= r.hi - 0.5f) id = m.ashlar;   // the deck
                    else {
                        // The floor over this voxel: planks in its 0.25 m, joists in the 0.25 m under them.
                        const float above = kMageTowerStorey * std::ceil(rel / kMageTowerStorey) - rel;
                        if (kMageTowerStorey * std::ceil(rel / kMageTowerStorey) < height - 0.25f) {
                            if (above <= 0.25f) id = m.planks;
                            else if (above <= 0.5f && joistColumn) id = m.wood;
                        }
                    }
                    set(x, y, z, id);
                }
            }
    }
}
