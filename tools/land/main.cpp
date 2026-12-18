// vortex_land: bakes the world map from the drawn map's files (engine/docs/design/land.md, [land-2]).
//
//   vortex_land --map DIR [--out DIR] [--twice] [--chunk-cost]
//   vortex_land --bench STRUCTURE|all|quick [--terrain T|presets] [--seed N] [--rot R] [--map DIR] [--verbose]
//               [--bench-dump FILE] [--baseline FILE] [--write-baseline FILE] [--records] [--column x,z] [--walks]
//   vortex_land --version
//
// --map is the folder the game's tools/worldmap/worldmap.py writes (height.png, biome_ids.png, region_ids.png,
// world.json). The baked fields and the review pictures go to --out (default build/land): land_height.png,
// land_water.png, land_flow.png, land_relief.png, land_change.png (voxel::WriteLandFiles). --twice bakes a second
// time and compares the hashes. --chunk-cost times the land generator ([land-3]) over 32 x 32 chunk columns around
// the spawn against the built-in terrain generator over as many columns around its origin, on one thread:
// `Land: spawn at ...; chunk generation ...`; then around the keep with and without Hollowkeep (`Fort: ...`) and
// around the middle of the wayside structures with and without them (`Structures: ...`), and around the goblin
// dungeon (`Dungeon: ...`).
//
// Log lines: `Land: baked W x H cells of S m in T s (...)`, `Land: N lake(s): ...`, `Land: N river(s), ...`,
// `Land: hash H`, then `Land: checks pass` or `Land: check failed: ...`.
// Exit code 0 when the checks pass, 1 on a missing or bad input, 2 on a bad command line, 3 when a check fails.
//
// --bench runs the structure bench (engine/docs/design/land.md "Structure bench"; docs/verify.md "vortex_land --bench"):
// one structure on one terrain, every structure type on every preset, the fort and every site the map plans (`all`), or
// verify's subset (`quick`);
// `Bench: <run>: N floating, ... (T s)` per run. --baseline fails (exit 3) when a count rises over the file's.

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>
#include <memory>
#include <optional>
#include <string>

import vortex.core;
import vortex.voxel;

using namespace vortex;
using namespace vortex::voxel;

namespace {
    /// One run of the bench list: a structure on a terrain.
    struct BenchRun {
        BenchStructure structure;
        BenchTerrain terrain;
    };

    /// The runs of `--bench all` and `--bench quick` (verify's subset), or the one asked for.
    bool BenchRuns(const CommandLine& args, std::vector<BenchRun>& runs, std::string& error) {
        const std::string what = args.GetString("--bench", "");
        uint32_t seed = 1;
        int rot = 0;
        if (const std::optional<std::string> s = args.Get("--seed")) seed = uint32_t(std::strtoul(s->c_str(), nullptr, 10));
        if (const std::optional<std::string> s = args.Get("--rot")) rot = std::atoi(s->c_str());
        if (rot < 0 || rot > 3) {
            error = "--rot expects 0..3";
            return false;
        }
        if (what == "all" || what == "quick") {
            const bool all = what == "all";
            std::vector<BenchTerrain> terrains;
            if (all) {
                terrains = BenchPresetTerrains();
            } else {
                BenchTerrain flat, slope;
                ParseBenchTerrain("flat", flat, error);
                ParseBenchTerrain("slope:30:north", slope, error);
                terrains = {flat, slope};
            }
            for (int k = 0; k < kLandStructureKinds; ++k)
                for (const BenchTerrain& t : terrains) {
                    // The flooded cave is large: the slope shows every fault that flat ground does.
                    if (!all && LandStructureKind(k) == LandStructureKind::FloodedCave && t.ground == BenchGround::Flat) continue;
                    for (int r = 0; r < (all ? 4 : 1); ++r) {
                        BenchRun run;
                        run.structure.kind = LandStructureKind(k);
                        run.structure.seed = seed;
                        run.structure.turn = r;
                        run.terrain = t;
                        runs.push_back(run);
                    }
                }
            BenchRun fort;
            fort.structure.fort = true;
            ParseBenchTerrain("site", fort.terrain, error);
            runs.push_back(fort);
            // Every site the baked map plans, as it stands on its place (`all`; the caller adds them once the map is baked).
            if (all)
                for (const char* t : {"flat", "slope:20:south", "mound"}) {
                    ParseBenchTerrain(t, fort.terrain, error);
                    runs.push_back(fort);
                }
            error.clear();
            return true;
        }
        BenchRun run;
        if (!ParseBenchStructure(what, run.structure, error)) return false;
        run.structure.seed = seed;
        run.structure.turn = rot;
        if (args.GetString("--terrain", "") == "presets") {
            // One structure type on every preset at every turn (what `all` runs for each type).
            for (const BenchTerrain& t : BenchPresetTerrains())
                for (int r = 0; r < 4; ++r) {
                    run.structure.turn = r;
                    run.terrain = t;
                    runs.push_back(run);
                }
            return true;
        }
        if (!ParseBenchTerrain(args.GetString("--terrain", BenchDefaultTerrain(run.structure)), run.terrain, error)) return false;
        runs.push_back(run);
        return true;
    }

    /// The structure bench (engine/docs/design/land.md "Structure bench"). Exit 0, 1 (no world map or an unreadable
    /// file), 2 (a bad command line) or 3 (a count rose over --baseline, or a run failed).
    int RunBench(const CommandLine& args) {
        std::vector<BenchRun> runs;
        std::string error;
        if (!BenchRuns(args, runs, error)) {
            std::fprintf(stderr, "vortex_land --bench: %s\n", error.c_str());
            return 2;
        }
        // The game's voxel size only (0.125 m, BenchOptions::voxelSize's default).
        BenchOptions options;
        bool coverOk = true;
        // The baked map: for the fort (its site's radii) and the world terrains.
        bool needMap = false;
        for (const BenchRun& r : runs)
            needMap = needMap || r.structure.fort || r.structure.kind == LandStructureKind::FloodedCave || r.structure.site >= 0 || r.structure.group != LandStructureGroup::Wayside ||
                      r.terrain.ground == BenchGround::Site || r.terrain.ground == BenchGround::World;
        if (needMap) {
            const std::string dir = args.GetString("--map", "assets/world");
            LandSource source;
            if (!LoadLandSource(dir, source, error)) {
                Log::Error("Land: {}", error);
                return 1;
            }
            const auto bakeStart = std::chrono::steady_clock::now();
            options.world = std::make_shared<const LandMap>(BakeLand(source));
            Log::Info("Bench: world map {} baked in {:.2f} s (not in the runs' times)", dir,
                      std::chrono::duration<double>(std::chrono::steady_clock::now() - bakeStart).count());
            if (args.GetString("--bench", "") == "all") {
                MaterialLibrary library;
                LandGeneratorSettings land;
                land.voxelSize = options.voxelSize;
                land.materials = RegisterDefaultWorldMaterials(library);
                land.origin = LandWorldOrigin(*options.world);
                const size_t sites = PlanLandStructures(*options.world, land).sites.size();
                for (size_t n = 0; n < sites; ++n) {
                    BenchRun run;
                    run.structure.site = int(n);
                    ParseBenchTerrain("site", run.terrain, error);
                    runs.push_back(run);
                }
            }
            // goblin-mines.md: the rock over each hall of the goblin mine, over the real ground.
            {
                MaterialLibrary library;
                LandGeneratorSettings land;
                land.voxelSize = options.voxelSize;
                land.materials = RegisterDefaultWorldMaterials(library);
                land.origin = LandWorldOrigin(*options.world);
                const LandStructures planned = PlanLandStructures(*options.world, land);
                for (const LandStructureKind kind : {LandStructureKind::GoblinDungeon, LandStructureKind::FloodedCave}) {
                    const LandStructureSite* hollow = FindLandStructure(planned, kind);
                    if (!hollow) {
                        Log::Error("Bench: the world map has no {}", LandStructureName(kind));
                        coverOk = false;
                        continue;
                    }
                    for (const MineCover& c : MineRockCoverOf(*options.world, land, *hollow)) {
                        Log::Info("Bench: {} rock cover: {} {:.1f} m at ({:.0f}, {:.0f})", LandStructureName(kind), c.hall, c.cover, c.at.x, c.at.y);
                        if (c.cover < kMineRockCover) {
                            Log::Error("Bench: the {}'s {} has {:.1f} m of rock over it (want {:.0f})", LandStructureName(kind), c.hall, c.cover, kMineRockCover);
                            coverOk = false;
                        }
                    }
                }
                // castle-siege.md "The flooded cave way": a swim through the generated land from the cistern to the gallery.
                const LandStructureSite* cave = FindLandStructure(planned, LandStructureKind::FloodedCave);
                if (cave && (args.GetString("--bench", "") == "all" || args.GetString("--bench", "") == "flooded-cave")) {
                    const glm::vec3 lo = glm::vec3(cave->min) * land.voxelSize - glm::vec3(1.0f, 1.0f, 10.0f);
                    const glm::vec3 hi = glm::vec3(cave->max) * land.voxelSize + glm::vec3(1.0f, 1.0f, 8.0f);
                    const auto generator = CreateLandGenerator(options.world, land);
                    const glm::ivec3 c0 = glm::ivec3(glm::floor(lo / land.voxelSize)) >> 5, c1 = (glm::ivec3(glm::ceil(hi / land.voxelSize)) >> 5) + 1;
                    const glm::ivec3 size = c1 - c0 + 1;
                    std::vector<std::unique_ptr<Chunk>> chunks;
                    std::vector<ChunkContent> contents;
                    size_t dense = 0;
                    for (int z = 0; z < size.z; ++z)
                        for (int y = 0; y < size.y; ++y)
                            for (int x = 0; x < size.x; ++x) {
                                auto chunk = std::make_unique<Chunk>();
                                contents.push_back(generator->Generate(c0 + glm::ivec3(x, y, z), *chunk));
                                const bool full = contents.back().kind == ChunkKind::Dense;
                                dense += full ? 1 : 0;
                                chunks.push_back(full ? std::move(chunk) : nullptr);
                            }
                    const auto voxel = [&](const glm::ivec3& v) -> uint8_t {
                        const glm::ivec3 c = (v >> 5) - c0;
                        const size_t n = (size_t(c.z) * size_t(size.y) + size_t(c.y)) * size_t(size.x) + size_t(c.x);
                        return chunks[n] ? chunks[n]->ids[Chunk::VoxelIndex(v.x & 31, v.y & 31, v.z & 31)] : contents[n].uniformId;
                    };
                    const glm::vec3 from = cave->way.front(), to = cave->way.back() + glm::vec3(0.0f, 0.0f, 2.5f);   // inside the gallery, before its pillars
                    const SwimWay way = FindSwimWay(voxel, land.materials.water, land.voxelSize, lo, hi, from, to);
                    Log::Info("Bench: flooded cave: swum from the cistern to the gallery: {}, {} dives, the longest {:.1f} m, {} of {} chunks dense",
                              way.reached ? "yes" : "no", way.dives, way.longestDive, dense, chunks.size());
                    if (!way.reached || way.longestDive > kCaveLongestDive) {
                        Log::Error("Bench: the flooded cave is no way (want every dive at most {:.0f} m)", kCaveLongestDive);
                        coverOk = false;
                    }
                }
            }
            // The village as a whole on its place (settlements.md "The town planner"), in `all` and `quick`.
            const std::string what = args.GetString("--bench", "");
            if (what == "all" || what == "quick") {
                BenchRun run;
                run.structure.group = LandStructureGroup::Village;
                ParseBenchTerrain("site", run.terrain, error);
                runs.push_back(run);
            }
        }
        // The baseline: one line per run, "name<TAB>floating seams buried unsupported steps misaligned unreachable".
        std::map<std::string, std::array<uint32_t, kBenchChecks>> baseline;
        const std::optional<std::string> baselinePath = args.Get("--baseline");
        if (baselinePath) {
            std::ifstream in(*baselinePath);
            if (!in) {
                Log::Error("Bench: cannot read the baseline {}", *baselinePath);
                return 1;
            }
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                const size_t tab = line.find('\t');
                if (tab == std::string::npos) continue;
                std::array<uint32_t, kBenchChecks> counts{};
                std::istringstream values(line.substr(tab + 1));
                for (uint32_t& c : counts) values >> c;
                baseline[line.substr(0, tab)] = counts;
            }
        }
        const bool verbose = args.Has("--verbose");
        std::ofstream dump;
        if (const std::optional<std::string> path = args.Get("--bench-dump")) {
            dump.open(*path);
            if (!dump) {
                Log::Error("Bench: cannot write {}", *path);
                return 1;
            }
            dump << "run,check,what,x,y,z,voxels,metres,record,part,other\n";
        }
        std::ofstream written;
        if (const std::optional<std::string> path = args.Get("--write-baseline")) {
            written.open(*path);
            if (!written) {
                Log::Error("Bench: cannot write {}", *path);
                return 1;
            }
            written << "# vortex_land --bench baseline: run<TAB>floating seams buried unsupported steps misaligned\n";
        }
        std::array<uint64_t, kBenchChecks> totals{};
        uint32_t failed = 0, regressions = 0;
        double seconds = 0.0, slowest = 0.0;
        float worstGap = 0.0f, worstDug = 0.0f, worstRaised = 0.0f;
        uint32_t footings = 0;
        for (const BenchRun& run : runs) {
            const BenchResult r = RunStructureBench(run.structure, run.terrain, options);
            Log::Info("{}", BenchSummary(r));
            if (!r.error.empty()) {
                ++failed;
                continue;
            }
            seconds += r.seconds;
            slowest = std::max(slowest, r.seconds);
            for (int c = 0; c < kBenchChecks; ++c) totals[size_t(c)] += r.counts[size_t(c)];
            if (verbose) Log::Info("  times: generation {:.2f} s, checks {:.2f} s; {} of {} chunks dense, {} records", r.generateSeconds, r.checkSeconds, r.denseChunks, r.chunks, r.plan.records.size());
            if (verbose)
                for (const BenchDefect& d : r.defects) Log::Info("{}", BenchDefectLine(r, d));
            // --footings: what the footing check measured on each building's floor (land.md "Foundations").
            if (args.Has("--footings"))
                for (const BenchFooting& f : r.footings) {
                    Log::Info("  footing at ({:.1f}, {:.1f}): floor {:.3f} m, relief {:.3f} m, raised {:.3f} m, dug in {:.3f} m, gap {:.3f} m in {} column(s)",
                              0.5f * (f.min.x + f.max.x), 0.5f * (f.min.y + f.max.y), f.floor, f.relief, f.raised, f.dugIn, f.gap, f.gapColumns);
                    worstGap = std::max(worstGap, f.gap);
                    worstDug = std::max(worstDug, f.dugIn);
                    worstRaised = std::max(worstRaised, f.raised);
                    ++footings;
                }
            // --walks: the walk in metres to each defence and along each route (the 4-way walk's steps, not a path's length).
            if (args.Has("--walks"))
                for (const auto& [name, metres] : r.walks) Log::Info("  walk {}: {:.2f} m", name, metres);
            if (args.Has("--records"))
                for (size_t i = 0; i < r.plan.records.size(); ++i) {
                    const FortRecord& c = r.plan.records[i];
                    Log::Info("  record #{}: shape {} id {} part {} a ({:.3f}, {:.3f}) b ({:.3f}, {:.3f}) y {:.3f}..{:.3f} half {:.3f} height {:.3f} voxels "
                              "({}, {}, {})..({}, {}, {})",
                              i, int(c.shape), int(c.id), FortPartName(c.part), c.a.x, c.a.y, c.b.x, c.b.y, c.lo, c.hi, c.half, c.height, c.min.x, c.min.y,
                              c.min.z, c.max.x, c.max.y, c.max.z);
                }
            // --column x,z: the voxel column at world metres (x, z) as runs of one id and owner, from the top down.
            if (const std::optional<std::string> col = args.Get("--column")) {
                const float x = std::strtof(col->c_str(), nullptr);
                const size_t comma = col->find(',');
                const float z = comma == std::string::npos ? 0.0f : std::strtof(col->c_str() + comma + 1, nullptr);
                const BenchField& f = *r.field;
                const int vx = int(std::floor(x / options.voxelSize)), vz = int(std::floor(z / options.voxelSize));
                Log::Info("  column ({}, {}): ground {:.3f} m", vx, vz, f.Ground(vx, vz) * options.voxelSize);
                int y = f.chunkMax.y * kChunkSize - 1;
                while (y >= f.chunkMin.y * kChunkSize) {
                    const uint8_t id = f.Get({vx, y, vz});
                    const int owner = int(f.Owner({vx, y, vz})) - 1;
                    int bottom = y;
                    while (bottom - 1 >= f.chunkMin.y * kChunkSize && f.Get({vx, bottom - 1, vz}) == id && int(f.Owner({vx, bottom - 1, vz})) - 1 == owner) --bottom;
                    if (!(id == 0 && owner < 0 && y == f.chunkMax.y * kChunkSize - 1))
                        Log::Info("    rows {}..{} ({:.3f}..{:.3f} m): id {} record {}", bottom, y, float(bottom) * options.voxelSize,
                                  float(y + 1) * options.voxelSize, int(id), owner);
                    y = bottom - 1;
                    if (owner < 0 && id != 0 && float(y) * options.voxelSize < f.Ground(vx, vz) * options.voxelSize - 3.0f) break;
                }
            }
            if (args.Has("--records"))
                for (const FortOpening& o : r.plan.openings)
                    Log::Info("  opening of #{}: at ({:.3f}, {:.3f}) across ({:.3f}, {:.3f}) half {:.3f} depth {:.3f} sill {:.3f} head {:.3f}", o.record, o.at.x,
                              o.at.y, o.across.x, o.across.y, o.half, o.depth, o.sill, o.head);
            if (dump)
                for (const BenchDefect& d : r.defects)
                    dump << std::format("\"{}\",{},{},{:.3f},{:.3f},{:.3f},{},{:.3f},{},{},{}\n", r.name, BenchCheckName(d.check), d.what, d.at.x, d.at.y,
                                        d.at.z, d.voxels, d.size, d.record, r.structure.fort ? FortPartName(d.part) : BenchKindName(r.structure.kind),
                                        d.other);
            if (written) {
                written << r.name << '\t';
                for (int c = 0; c < kBenchChecks; ++c) written << (c ? " " : "") << r.counts[size_t(c)];
                written << '\n';
            }
            if (baselinePath) {
                const auto it = baseline.find(r.name);
                if (it == baseline.end()) {
                    Log::Error("Bench: regression: {} is not in the baseline", r.name);
                    ++regressions;
                    continue;
                }
                for (int c = 0; c < kBenchChecks; ++c)
                    if (r.counts[size_t(c)] > it->second[size_t(c)]) {
                        Log::Error("Bench: regression: {}: {} {} > {}", r.name, BenchCheckName(BenchCheck(c)), r.counts[size_t(c)], it->second[size_t(c)]);
                        ++regressions;
                    }
            }
        }
        std::string sums;
        for (int c = 0; c < kBenchChecks; ++c) sums += std::format("{}{} {}", c ? ", " : "", totals[size_t(c)], BenchCheckName(BenchCheck(c)));
        Log::Info("Bench: {} run(s) in {:.2f} s (slowest {:.2f} s), {} failed: {}", runs.size(), seconds, slowest, failed, sums);
        if (args.Has("--footings"))
            Log::Info("Bench: {} footing(s): worst gap {:.3f} m, deepest dug in {:.3f} m, highest raised {:.3f} m", footings, worstGap, worstDug, worstRaised);
        if (baselinePath) {
            if (regressions == 0 && failed == 0) Log::Info("Bench: baseline held: {} run(s), 0 regressions", runs.size());
            else Log::Error("Bench: baseline broken: {} regression(s), {} failed run(s)", regressions, failed);
        }
        return failed > 0 || regressions > 0 || !coverOk ? 3 : 0;
    }
}

int main(int argc, char** argv) {
    const CommandLine args(argc, argv);
    if (args.Has("--version")) {
        std::printf("vortex_land %s\n", DescribeBuild().c_str());
        return 0;
    }
    Log::Init();
    Log::Info("Build: {}", DescribeBuild());
    if (args.Has("--bench")) return RunBench(args);
    const std::optional<std::string> mapDir = args.Get("--map");
    if (!mapDir) {
        std::fprintf(stderr, "usage: vortex_land --map DIR [--out DIR] [--twice] [--chunk-cost]\n");
        return 2;
    }
    const std::filesystem::path out = args.GetString("--out", "build/land");

    LandSource source;
    std::string error;
    if (!LoadLandSource(*mapDir, source, error)) {
        Log::Error("Land: {}", error);
        return 1;
    }
    Log::Info("Land: drawn map {} x {} px at {} m/px", source.width, source.height, source.metresPerPixel);

    const LandMap map = BakeLand(source);
    const LandTimings& t = map.seconds;
    Log::Info("Land: baked {} x {} cells of {} m in {:.2f} s (resample {:.2f}, stream power {:.2f}, slopes {:.2f}, "
              "droplets {:.2f}, lakes {:.2f}, rivers {:.2f})",
              map.width, map.height, map.cellSize, t.total, t.resample, t.streamPower, t.thermal, t.droplets, t.water,
              t.rivers);

    double cut = 0.0, raised = 0.0, maxCut = 0.0;
    uint64_t land = 0;
    for (size_t i = 0; i < map.heights.size(); ++i) {
        if (map.waterKind[i] != WaterKind::None) continue;
        const double d = double(map.heights[i]) - double(map.rawHeights[i]);
        ++land;
        if (d < 0) {
            cut -= d;
            maxCut = std::max(maxCut, -d);
        } else {
            raised += d;
        }
    }
    const double cellArea = double(map.cellSize) * double(map.cellSize);
    Log::Info("Land: dry land {:.2f} km^2; erosion cut {:.0f} m^3 (deepest {:.1f} m), laid down {:.0f} m^3", double(land) * cellArea / 1.0e6,
              cut * cellArea, maxCut, raised * cellArea);

    std::string lakes;
    for (const LandLake& lake : map.lakes) {
        lakes += std::format("{}{:.2f} m over {:.0f} m^2, {:.1f} m deep{}", lakes.empty() ? "" : "; ", lake.level,
                             double(lake.cells) * cellArea, lake.maxDepth, lake.drawn ? " (drawn)" : "");
    }
    Log::Info("Land: {} lake(s): {}; {} outlet cell(s) cut, {} puddle(s) filled", map.lakes.size(), lakes, map.breachedCells,
              map.puddlesFilled);

    size_t cells = 0, reaches = 0, falls = 0, toSea = 0, toLake = 0, joins = 0;
    float biggestStep = 0.0f;
    for (const LandRiver& river : map.rivers) {
        cells += river.cells.size();
        reaches += river.reaches.size();
        for (size_t k = 1; k < river.reaches.size(); ++k) {
            const float step = river.reaches[k - 1].level - river.reaches[k].level;
            biggestStep = std::max(biggestStep, step);
            if (step > 1.0f) ++falls;
        }
        (river.end == RiverEnd::Sea ? toSea : river.end == RiverEnd::Lake ? toLake : joins) += 1;
    }
    Log::Info("Land: {} river(s), {:.1f} km, {} reach(es), {} step(s) over 1 m (largest {:.1f} m); {} reach the sea, {} a "
              "lake, {} join another river; {} bank cell(s) raised",
              map.rivers.size(), double(cells) * map.cellSize / 1000.0, reaches, falls, biggestStep, toSea, toLake, joins,
              map.banksRaised);

    const uint64_t hash = LandHash(map);
    Log::Info("Land: hash {:016x}", hash);
    if (args.Has("--twice")) {
        const uint64_t again = LandHash(BakeLand(source));
        Log::Info("Land: second bake hash {:016x}: {}", again, again == hash ? "equal" : "DIFFERENT");
        if (again != hash) return 3;
    }

    if (!WriteLandFiles(map, out, error)) {
        Log::Error("Land: {}", error);
        return 1;
    }
    if (!map.fine.Empty()) {
        const LandFine& f = map.fine;
        Log::Info("Land: starter region {}: fine grid {} x {} m at ({}, {}) in {:.2f} s", map.starterRegion, f.width, f.height, f.x0, f.z0,
                  t.starter);
        if (map.site.placed) {
            float lo = 1.0e9f, hi = 0.0f;
            for (const float r : map.site.curtain) {
                lo = std::min(lo, r);
                hi = std::max(hi, r);
            }
            Log::Info("Land: site at ({:.1f}, {:.1f}) m, keep ground {:.1f} m, gate towards direction {} (x 15 degrees), curtain {:.0f}-{:.0f} m from the keep",
                      map.site.x, map.site.z, map.site.keepGround, map.site.gate, lo, hi);
        } else {
            Log::Warn("Land: no site found for Hollowkeep");
        }
        std::string points;
        for (const LandPoint& p : map.points) {
            points += std::format("{}{} ({:.0f}, {:.0f}){}", points.empty() ? "" : ", ", LandPointName(p.kind), p.x, p.z, p.fromFile ? " from the file" : "");
        }
        Log::Info("Land: {} point(s): {}", map.points.size(), points);
        for (const LandRoad& road : map.roads) {
            Log::Info("Land: {} {} -> {}: {:.0f} m, max grade {:.3f}, {} ford cell(s), {} bridge cell(s)", road.trail ? "trail" : "road",
                      LandPointName(map.points[road.from].kind), LandPointName(map.points[road.to].kind), road.length, road.maxGrade,
                      road.fordCells, road.bridgeCells);
        }
        if (map.cave.placed) {
            Log::Info("Land: cave from ({:.1f}, {:.1f}, {:.1f}) to ({:.1f}, {:.1f}, {:.1f}) m", map.cave.x[0], map.cave.y[0], map.cave.z[0],
                      map.cave.x[1], map.cave.y[1], map.cave.z[1]);
        }
        {
            // The structures' plan (land.md "Wayside structures"): the count per kind and the review picture.
            MaterialLibrary library;
            LandGeneratorSettings plan;
            plan.materials = RegisterDefaultWorldMaterials(library);
            plan.origin = LandWorldOrigin(map);
            const auto planStart = std::chrono::steady_clock::now();
            const LandStructures structures = PlanLandStructures(map, plan);
            const double planSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - planStart).count();
            std::array<int, kLandStructureKinds> kinds{};
            for (const LandStructureSite& s : structures.sites) ++kinds[size_t(s.kind)];
            std::string counts;
            for (int k = 0; k < kLandStructureKinds; ++k)
                if (kinds[size_t(k)] > 0) counts += std::format("{}{} {}", counts.empty() ? "" : ", ", LandStructureName(LandStructureKind(k)), kinds[size_t(k)]);
            Log::Info("Structures: {} sites ({}) planned in {:.3f} s; picture {}", structures.sites.size(), counts, planSeconds,
                      (out / "land_structures.png").string());
            for (size_t n = 0; n < structures.sites.size();) {
                // One line per cluster: its role, where, and its kinds.
                const LandStructureSite& first = structures.sites[n];
                std::string members;
                size_t m = n;
                for (; m < structures.sites.size() && structures.sites[m].cluster == first.cluster; ++m)
                    members += std::format("{}{}", m == n ? "" : ", ", LandStructureName(structures.sites[m].kind));
                Log::Info("Structures: cluster {} ({}) at ({:.0f}, {:.0f}) m: {}", first.cluster, LandRoleName(first.role), first.at.x, first.at.y,
                          members);
                n = m;
            }
            {
                // The smugglers' trail (enemies.md "[foe-4] as built"): its stops, and its rules.
                const SmugglerRoute& trail = structures.smugglers;
                size_t camps = 0;
                for (const SmugglerStop& stop : trail.stops) camps += stop.camp ? 1u : 0u;
                const std::string broken = CheckSmugglerRoute(map, plan, structures);
                Log::Info("Smugglers: {} camps and {} lookouts on a trail of {:.0f} m, band ({:.0f}, {:.0f}) to ({:.0f}, {:.0f}) m; rules {}", camps,
                          trail.stops.size() - camps, trail.Length(), trail.min.x, trail.min.y, trail.max.x, trail.max.y, broken.empty() ? "hold" : broken);
                for (const SmugglerStop& stop : trail.stops)
                    Log::Info("Smugglers: {} at ({:.1f}, {:.1f}, {:.1f}) m, {:.0f} m along", stop.camp ? "camp" : "lookout", stop.middle.x, stop.middle.y,
                              stop.middle.z, trail.step * float(stop.point));
                if (!broken.empty()) return 1;
            }
            // The village ring's walk targets (its gates, breaches and the ground outside the first), for a look at them.
            for (size_t n = 0; n < structures.sites.size(); ++n) {
                const LandStructureSite& s = structures.sites[n];
                if (s.kind != LandStructureKind::VillageWall || s.plan.walkTargets.empty()) continue;
                std::string targets;
                for (const glm::vec3& t : s.plan.walkTargets) targets += std::format(" ({:.1f}, {:.1f}, {:.1f})", t.x, t.y, t.z);
                Log::Info("Structures: site {} (village wall) walk targets:{}", n, targets);
            }
            if (!WriteLandStructuresPicture(map, plan, structures, out / "land_structures.png", error)) {
                Log::Error("Land: {}", error);
                return 1;
            }
        }
        if (!WriteLandPoints(map, out / "points.json", error)) {
            Log::Error("Land: {}", error);
            return 1;
        }
    }
    Log::Info("Land: wrote {}", out.string());

    if (args.Has("--chunk-cost")) {
        MaterialLibrary library;
        const WorldMaterials ids = RegisterDefaultWorldMaterials(library);
        const auto shared = std::make_shared<const LandMap>(map);
        LandGeneratorSettings landSettings;
        landSettings.materials = ids;
        landSettings.origin = LandWorldOrigin(*shared);
        const glm::vec2 spawn = LandSpawn(*shared, landSettings);
        const float chunkMetres = float(kChunkSize) * landSettings.voxelSize;
        const glm::ivec2 centre(int(std::floor(spawn.x / chunkMetres)), int(std::floor(spawn.y / chunkMetres)));
        TerrainSettings terrainSettings;
        terrainSettings.materials = ids;
        // Every chunk of the band of 32 x 32 columns: microseconds per chunk the voxel loop ran for.
        auto measure = [](const IWorldGenerator& generator, glm::ivec2 middle, uint64_t& chunks) {
            auto chunk = std::make_unique<Chunk>();
            chunks = 0;
            const auto start = std::chrono::steady_clock::now();
            for (int cz = middle.y - 16; cz < middle.y + 16; ++cz)
                for (int cx = middle.x - 16; cx < middle.x + 16; ++cx) {
                    const ColumnClass column = generator.ClassifyColumn(cx, cz);
                    for (int row = column.solidBelow; row < column.emptyFrom; ++row) {
                        *chunk = Chunk{};
                        generator.Generate(glm::ivec3(cx, row, cz), *chunk);
                        ++chunks;
                    }
                }
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            return us / double(std::max<uint64_t>(1, chunks));
        };
        uint64_t landChunks = 0, terrainChunks = 0;
        const double landUs = measure(*CreateLandGenerator(shared, landSettings), centre, landChunks);
        const double terrainUs = measure(*CreateTerrainGenerator(terrainSettings), glm::ivec2(0), terrainChunks);
        Log::Info("Land: spawn at ({:.1f}, {:.1f}) m; chunk generation {:.0f} us per chunk ({} chunks in 32 x 32 columns); "
                  "built-in terrain {:.0f} us per chunk ({} chunks)",
                  spawn.x, spawn.y, landUs, landChunks, terrainUs, terrainChunks);
        if (shared->site.placed) {
            // Around the castle's middle (128 x 128 m), with and without Hollowkeep stamped (fortress.md "Budgets").
            const glm::vec3 middle = FortPlanPoint(PlanFort(*shared, landSettings), glm::vec3(0.0f));
            const glm::ivec2 castle(int(std::floor(middle.x / chunkMetres)), int(std::floor(middle.z / chunkMetres)));
            LandGeneratorSettings bare = landSettings;
            bare.fort = false;
            uint64_t fortChunks = 0, bareChunks = 0;
            const auto planStart = std::chrono::steady_clock::now();
            const auto fortGenerator = CreateLandGenerator(shared, landSettings);
            const double planMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - planStart).count();
            const double fortUs = measure(*fortGenerator, castle, fortChunks);
            const double bareUs = measure(*CreateLandGenerator(shared, bare), castle, bareChunks);
            Log::Info("Fort: {} records planned with the generator in {:.0f} ms; around the castle {:.0f} us per chunk ({} chunks), "
                      "{:.0f} us without it ({} chunks)",
                      PlanFort(*shared, landSettings).records.size(), planMs, fortUs, fortChunks, bareUs, bareChunks);
            const FortPlan fort = PlanFort(*shared, landSettings);
            Log::Info("Fort: downhill ({:.0f}, {:.0f}), the lowest terrace at {:.1f} m; keep at ({:.1f}, {:.1f}, {:.1f}) m, G1 at ({:.1f}, {:.1f}, {:.1f}) m, "
                      "D1 at ({:.1f}, {:.1f}, {:.1f}) m, camp at ({:.1f}, {:.1f}, {:.1f}) m, tunnel mouth at ({:.1f}, {:.1f}, {:.1f}) m",
                      fort.east.x, fort.east.y, fort.base, fort.keep.x, fort.keepGround, fort.keep.y, fort.gatePoint.x, fort.gateGround, fort.gatePoint.y, fort.defenderSpawn.x,
                      fort.defenderSpawn.y, fort.defenderSpawn.z, fort.camp.x, fort.camp.y, fort.camp.z, fort.tunnelMouth.x, fort.tunnelMouth.y,
                      fort.tunnelMouth.z);
        }
        // Around the middle of the wayside structures (land.md "Wayside structures"), with and without them.
        const LandStructures structures = PlanLandStructures(*shared, landSettings);
        if (!structures.sites.empty()) {
            glm::vec2 sum(0.0f);
            for (const LandStructureSite& s : structures.sites) sum += s.at;
            const glm::vec2 middle = sum / float(structures.sites.size());
            const glm::ivec2 at(int(std::floor(middle.x / chunkMetres)), int(std::floor(middle.y / chunkMetres)));
            LandGeneratorSettings bare = landSettings;
            bare.structures = false;
            uint64_t withChunks = 0, bareChunks = 0;
            const double withUs = measure(*CreateLandGenerator(shared, landSettings), at, withChunks);
            const double bareUs = measure(*CreateLandGenerator(shared, bare), at, bareChunks);
            int inside = 0;
            for (const LandStructureSite& s : structures.sites)
                inside += std::abs(s.at.x - middle.x) < 64.0f && std::abs(s.at.y - middle.y) < 64.0f ? 1 : 0;
            Log::Info("Structures: {} sites; around ({:.0f}, {:.0f}) m ({} sites) {:.0f} us per chunk ({} chunks), {:.0f} us without them ({} chunks)",
                      structures.sites.size(), middle.x, middle.y, inside, withUs, withChunks, bareUs, bareChunks);
        }
        // Around the goblin dungeon (land.md "The goblin dungeon"), with and without the structures.
        for (const LandStructureSite& s : structures.sites) {
            if (s.kind != LandStructureKind::GoblinDungeon) continue;
            const glm::ivec2 at(int(std::floor(s.at.x / chunkMetres)), int(std::floor(s.at.y / chunkMetres)));
            LandGeneratorSettings bare = landSettings;
            bare.structures = false;
            uint64_t withChunks = 0, bareChunks = 0;
            const double withUs = measure(*CreateLandGenerator(shared, landSettings), at, withChunks);
            const double bareUs = measure(*CreateLandGenerator(shared, bare), at, bareChunks);
            Log::Info("Dungeon: {} records at ({:.0f}, {:.0f}) m; {:.0f} us per chunk ({} chunks), {:.0f} us without it ({} chunks)",
                      s.plan.records.size(), s.at.x, s.at.y, withUs, withChunks, bareUs, bareChunks);
        }
    }

    const std::string broken = CheckLand(map);
    if (!broken.empty()) {
        Log::Error("Land: check failed: {}", broken);
        return 3;
    }
    Log::Info("Land: checks pass");
    return 0;
}
