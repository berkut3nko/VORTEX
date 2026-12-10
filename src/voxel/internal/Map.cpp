module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

module vortex.voxel;

namespace vortex::voxel {

    namespace {
        int FloorTo4(double v) { return static_cast<int>(std::floor(v / 4.0)) * 4; }
        int CeilTo4(double v) { return static_cast<int>(std::ceil(v / 4.0)) * 4; }

        uint8_t SrgbByte(float linear) {
            const float c = std::clamp(linear, 0.0f, 1.0f);
            const float s = c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
            return static_cast<uint8_t>(std::lround(std::clamp(s, 0.0f, 1.0f) * 255.0f));
        }

        uint32_t Pack(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
            return static_cast<uint32_t>(r) | static_cast<uint32_t>(g) << 8 | static_cast<uint32_t>(b) << 16 | static_cast<uint32_t>(a) << 24;
        }

        void PutU16(std::vector<uint8_t>& out, uint32_t v) {
            out.push_back(static_cast<uint8_t>(v & 0xFFu));
            out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        }
        void PutI32(std::vector<uint8_t>& out, int32_t value) {
            const auto v = std::bit_cast<uint32_t>(value);
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
        }
        uint32_t GetU16(std::span<const uint8_t> b, size_t at) { return static_cast<uint32_t>(b[at]) | static_cast<uint32_t>(b[at + 1]) << 8; }
        int32_t GetI32(std::span<const uint8_t> b, size_t at) {
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(b[at + static_cast<size_t>(i)]) << (8 * i);
            return std::bit_cast<int32_t>(v);
        }
        constexpr size_t kExploredHeaderBytes = 4 + 2 + 2 + 2 + 4 + 4;
    }

    // --- extent ------------------------------------------------------------------------------------------------------

    bool MapExtent::Valid() const {
        const auto ok = [](int v) { return v >= kMapCellMetres && v <= kMapMaxSide && v % kMapCellMetres == 0; };
        return ok(sizeMetres.x) && ok(sizeMetres.y) && originMetres.x % kMapCellMetres == 0 && originMetres.y % kMapCellMetres == 0;
    }

    MapExtent MapExtentAround(glm::dvec2 centre, int sideMetres, float heightBaseMetres) {
        MapExtent e;
        const int side = CeilTo4(static_cast<double>(sideMetres));
        e.originMetres = glm::ivec2(FloorTo4(centre.x - 0.5 * side), FloorTo4(centre.y - 0.5 * side));
        e.sizeMetres = glm::ivec2(side);
        e.heightBaseMetres = heightBaseMetres;
        return e;
    }

    MapExtent MapExtentOfBounds(glm::vec2 min, glm::vec2 max, int marginMetres, float heightBaseMetres) {
        MapExtent e;
        const glm::ivec2 lo(FloorTo4(static_cast<double>(min.x) - marginMetres), FloorTo4(static_cast<double>(min.y) - marginMetres));
        const glm::ivec2 hi(CeilTo4(static_cast<double>(max.x) + marginMetres), CeilTo4(static_cast<double>(max.y) + marginMetres));
        e.originMetres = lo;
        e.sizeMetres = hi - lo;
        e.heightBaseMetres = heightBaseMetres;
        return e;
    }

    // --- colours -----------------------------------------------------------------------------------------------------

    MapClass MapClassOf(const MaterialLibrary& library, const WorldMaterials& ids, uint8_t id) {
        if (id == 0) return MapClass::Built;
        const auto is = [id](std::initializer_list<uint8_t> list) {
            for (const uint8_t v : list)
                if (v != 0 && v == id) return true;
            return false;
        };
        if (is({ids.lava})) return MapClass::Lava;
        const Material& m = library.Get(kWorldPalette, id);
        if (is({ids.water, ids.floe}) || (m.flags & MaterialFlag_Liquid) != 0) return MapClass::Water;
        if (is({ids.stone, ids.stoneDark, ids.bedrock, ids.crystal, ids.basalt, ids.tuff, ids.stoneRimed, ids.stoneDarkRimed})) return MapClass::Rock;
        if (is({ids.dirt, ids.sand, ids.mud, ids.gravel, ids.scorched})) return MapClass::Soil;
        if (is({ids.snow, ids.ice})) return MapClass::Snow;
        if (is({ids.grass, ids.grassDry, ids.leaves, ids.leavesAutumn, ids.moss, ids.litter, ids.needles})) return MapClass::Green;
        if ((m.flags & MaterialFlag_Foliage) != 0) return MapClass::Green;
        return MapClass::Built;
    }

    uint32_t MinimapColour(const Material& material) {
        glm::vec3 c = material.color;
        if (material.emissive > 0.0f) {
            const float top = std::max({c.r, c.g, c.b, 1.0e-6f});
            c /= top;   // a glowing material at full brightness
        } else {
            c *= 1.15f;
        }
        return Pack(SrgbByte(c.r), SrgbByte(c.g), SrgbByte(c.b), 255);
    }

    uint32_t ParchmentInk(MapClass cls) {
        switch (cls) {
            case MapClass::Water: return Pack(120, 160, 185, 89);
            case MapClass::Lava: return Pack(200, 90, 40, 89);
            case MapClass::Rock: return Pack(150, 140, 125, 89);
            case MapClass::Soil: return Pack(190, 165, 120, 89);
            case MapClass::Green: return Pack(150, 170, 110, 89);
            case MapClass::Snow: return Pack(245, 245, 240, 89);
            case MapClass::Built: break;
        }
        return Pack(120, 80, 55, 153);
    }

    // --- landmarks ---------------------------------------------------------------------------------------------------

    std::vector<MapLandmark> LandLandmarks(const LandMap& map, const LandGeneratorSettings& settings, const MapExtent& extent,
                                           const LandStructures* structures) {
        std::vector<MapLandmark> out;
        for (const LandPoint& p : map.points) {
            MapLandmark mark;
            switch (p.kind) {
                case LandPointKind::Castle: mark = {MapLandmarkKind::Castle, {}, "HOLLOWKEEP"}; break;
                case LandPointKind::Village: mark = {MapLandmarkKind::Village, {}, "VILLAGE"}; break;
                case LandPointKind::Cave: mark = {MapLandmarkKind::Dungeon, {}, "GOBLIN CAVE"}; break;
                case LandPointKind::Landing: mark = {MapLandmarkKind::Site, {}, "LANDING"}; break;
                case LandPointKind::Landmark: mark = {MapLandmarkKind::Tower, {}, "SUMMIT TOWER"}; break;
                case LandPointKind::Crossing: continue;
            }
            // The castle's mark is the keep that the fort plan builds on its site, not the map's hint for the site.
            const bool keep = p.kind == LandPointKind::Castle && map.site.placed;
            const float x = keep ? map.site.x : p.x, z = keep ? map.site.z : p.z;
            mark.metres = glm::ivec2(static_cast<int>(std::floor(settings.origin.x + x)), static_cast<int>(std::floor(settings.origin.y + z)));
            const glm::ivec2 rel = mark.metres - extent.originMetres;
            if (rel.x < 0 || rel.y < 0 || rel.x >= extent.sizeMetres.x || rel.y >= extent.sizeMetres.y) continue;
            out.push_back(std::move(mark));
        }
        if (structures != nullptr)
            for (const LandStructureSite& site : structures->sites) {
                if (site.kind != LandStructureKind::TallyShrine) continue;
                MapLandmark mark{MapLandmarkKind::Shrine, glm::ivec2(static_cast<int>(std::floor(site.at.x)), static_cast<int>(std::floor(site.at.y))),
                                 "TALLY SHRINE"};
                const glm::ivec2 rel = mark.metres - extent.originMetres;
                if (rel.x < 0 || rel.y < 0 || rel.x >= extent.sizeMetres.x || rel.y >= extent.sizeMetres.y) continue;
                out.push_back(std::move(mark));
            }
        return out;
    }

    // --- texels and the image ----------------------------------------------------------------------------------------

    uint32_t PackMapTexel(const MapTexel& t) {
        return static_cast<uint32_t>(t.heightDm) | static_cast<uint32_t>(t.id) << 16 | (t.known ? kMapKnown : 0u) | (t.explored ? kMapExplored : 0u);
    }

    MapTexel UnpackMapTexel(uint32_t word) {
        MapTexel t;
        t.heightDm = static_cast<uint16_t>(word & 0xFFFFu);
        t.id = static_cast<uint8_t>((word >> 16) & 0xFFu);
        t.known = (word & kMapKnown) != 0;
        t.explored = (word & kMapExplored) != 0;
        return t;
    }

    bool MapImage::Reset(const MapExtent& extent, std::string* why) {
        if (!extent.Valid()) {
            if (why != nullptr)
                *why = std::format("extent {}x{} m: at most {} x {}, multiples of {}", extent.sizeMetres.x, extent.sizeMetres.y, kMapMaxSide,
                                   kMapMaxSide, kMapCellMetres);
            m_Extent = MapExtent{};
            m_Words.clear();
            m_Pages.clear();
            m_Zones.clear();
            ++m_Revision;
            return false;
        }
        std::array<uint32_t, 2 * kMapPaletteWords> palettes{};
        const bool keep = m_Words.size() >= kMapTexelWord;
        if (keep) std::copy_n(m_Words.begin() + kMapHeaderWords, palettes.size(), palettes.begin());
        m_Extent = extent;
        const size_t w = static_cast<size_t>(extent.sizeMetres.x), h = static_cast<size_t>(extent.sizeMetres.y);
        m_Words.assign(kMapTexelWord + w * h, 0u);
        if (keep) std::copy(palettes.begin(), palettes.end(), m_Words.begin() + kMapHeaderWords);
        m_Words[0] = static_cast<uint32_t>(w);
        m_Words[1] = static_cast<uint32_t>(h);
        m_Words[2] = std::bit_cast<uint32_t>(static_cast<int32_t>(extent.originMetres.x));
        m_Words[3] = std::bit_cast<uint32_t>(static_cast<int32_t>(extent.originMetres.y));
        m_Words[4] = std::bit_cast<uint32_t>(static_cast<int32_t>(std::llround(static_cast<double>(extent.heightBaseMetres) * 10.0)));
        m_Words[5] = static_cast<uint32_t>(kMapContourDm);
        m_Words[6] = 0;
        m_Zones.clear();
        m_Pages.assign((m_Words.size() + kMapPageWords - 1) / kMapPageWords, ++m_Revision);
        return true;
    }

    void MapImage::Touch(uint32_t word) { m_Pages[word / kMapPageWords] = ++m_Revision; }

    uint32_t MapImage::Texel(int tx, int tz) const {
        if (tx < 0 || tz < 0 || tx >= Width() || tz >= Height()) return 0;
        return m_Words[kMapTexelWord + static_cast<size_t>(tx) + static_cast<size_t>(tz) * static_cast<size_t>(Width())];
    }

    void MapImage::SetTexel(int tx, int tz, uint32_t word) {
        if (tx < 0 || tz < 0 || tx >= Width() || tz >= Height()) return;
        const size_t index = kMapTexelWord + static_cast<size_t>(tx) + static_cast<size_t>(tz) * static_cast<size_t>(Width());
        if (m_Words[index] == word) return;
        m_Words[index] = word;
        Touch(static_cast<uint32_t>(index));
    }

    bool MapImage::TexelOf(glm::dvec2 metres, glm::ivec2& texel) const {
        const glm::ivec2 t(static_cast<int>(std::floor(metres.x - m_Extent.originMetres.x)), static_cast<int>(std::floor(metres.y - m_Extent.originMetres.y)));
        if (t.x < 0 || t.y < 0 || t.x >= Width() || t.y >= Height()) return false;
        texel = t;
        return true;
    }

    void MapImage::SetPalettes(std::span<const uint32_t, 256> minimap, std::span<const uint32_t, 256> inks) {
        if (m_Words.size() < kMapTexelWord) return;
        std::copy(minimap.begin(), minimap.end(), m_Words.begin() + kMapHeaderWords);
        std::copy(inks.begin(), inks.end(), m_Words.begin() + kMapHeaderWords + kMapPaletteWords);
        Touch(kMapHeaderWords);
        Touch(kMapTexelWord - 1);
    }

    void MapImage::SetHotZones(std::span<const MapHotZone> zones) {
        if (m_Words.size() < kMapTexelWord) return;
        const uint32_t n = static_cast<uint32_t>(std::min<size_t>(zones.size(), kMapMaxHotZones));
        m_Zones.assign(zones.begin(), zones.begin() + n);
        m_Words[6] = n;
        for (uint32_t i = 0; i < kMapMaxHotZones; ++i) {
            const uint32_t b = 8 + 4 * i;
            if (i < n) {
                const MapHotZone& z = zones[i];
                m_Words[b] = std::bit_cast<uint32_t>((z.metres.x - m_Extent.originMetres.x) * 16);
                m_Words[b + 1] = std::bit_cast<uint32_t>((z.metres.y - m_Extent.originMetres.y) * 16);
                m_Words[b + 2] = static_cast<uint32_t>(z.radiusMetres) * 16u;
                m_Words[b + 3] = static_cast<uint32_t>(z.startsInSeconds) | static_cast<uint32_t>(z.kind) << 16;
            } else {
                m_Words[b] = m_Words[b + 1] = m_Words[b + 2] = m_Words[b + 3] = 0;
            }
        }
        Touch(0);
    }

    // --- explored mask -----------------------------------------------------------------------------------------------

    void ExploredMask::Reset(const MapExtent& extent) {
        m_Extent = extent;
        m_CellsX = extent.sizeMetres.x / kMapCellMetres;
        m_CellsZ = extent.sizeMetres.y / kMapCellMetres;
        m_Bits.assign((static_cast<size_t>(m_CellsX) * static_cast<size_t>(m_CellsZ) + 7) / 8, 0);
        m_LastCell = glm::ivec2(INT32_MIN);
    }

    bool ExploredMask::Test(int cx, int cz) const {
        if (cx < 0 || cz < 0 || cx >= m_CellsX || cz >= m_CellsZ) return false;
        const size_t bit = static_cast<size_t>(cx) + static_cast<size_t>(cz) * static_cast<size_t>(m_CellsX);
        return ((m_Bits[bit >> 3] >> (bit & 7)) & 1u) != 0;
    }

    bool ExploredMask::Set(int cx, int cz) {
        if (cx < 0 || cz < 0 || cx >= m_CellsX || cz >= m_CellsZ) return false;
        const size_t bit = static_cast<size_t>(cx) + static_cast<size_t>(cz) * static_cast<size_t>(m_CellsX);
        const auto mask = static_cast<uint8_t>(1u << (bit & 7));
        if ((m_Bits[bit >> 3] & mask) != 0) return false;
        m_Bits[bit >> 3] = static_cast<uint8_t>(m_Bits[bit >> 3] | mask);
        return true;
    }

    uint32_t ExploredMask::Reveal(glm::dvec2 feetMetres, std::vector<glm::ivec2>* newlySet) {
        if (m_CellsX == 0) return 0;
        const glm::ivec2 c(static_cast<int>(std::floor((feetMetres.x - m_Extent.originMetres.x) / kMapCellMetres)),
                           static_cast<int>(std::floor((feetMetres.y - m_Extent.originMetres.y) / kMapCellMetres)));
        if (c == m_LastCell) return 0;
        m_LastCell = c;
        uint32_t count = 0;
        const int r = kMapRevealCells;
        for (int dz = -r; dz <= r; ++dz)
            for (int dx = -r; dx <= r; ++dx) {
                if (dx * dx + dz * dz > r * r) continue;
                if (Set(c.x + dx, c.y + dz)) {
                    ++count;
                    if (newlySet != nullptr) newlySet->push_back(glm::ivec2(c.x + dx, c.y + dz));
                }
            }
        return count;
    }

    uint32_t ExploredMask::RevealAll(std::vector<glm::ivec2>* newlySet) {
        uint32_t count = 0;
        for (int z = 0; z < m_CellsZ; ++z)
            for (int x = 0; x < m_CellsX; ++x)
                if (Set(x, z)) {
                    ++count;
                    if (newlySet != nullptr) newlySet->push_back(glm::ivec2(x, z));
                }
        return count;
    }

    uint32_t ExploredMask::Count() const {
        uint32_t n = 0;
        for (const uint8_t b : m_Bits) n += static_cast<uint32_t>(std::popcount(b));
        return n;
    }

    std::vector<uint8_t> ExploredMask::Encode() const {
        std::vector<uint8_t> out = {'V', 'X', 'E', 'X'};
        PutU16(out, 1);
        PutU16(out, static_cast<uint32_t>(m_CellsX));
        PutU16(out, static_cast<uint32_t>(m_CellsZ));
        PutI32(out, m_Extent.originMetres.x);
        PutI32(out, m_Extent.originMetres.y);
        for (size_t i = 0; i < m_Bits.size();) {
            size_t n = 1;
            while (i + n < m_Bits.size() && n < 255 && m_Bits[i + n] == m_Bits[i]) ++n;
            out.push_back(static_cast<uint8_t>(n));
            out.push_back(m_Bits[i]);
            i += n;
        }
        return out;
    }

    bool ExploredMask::Decode(std::span<const uint8_t> bytes) {
        if (bytes.size() < kExploredHeaderBytes) return false;
        if (bytes[0] != 'V' || bytes[1] != 'X' || bytes[2] != 'E' || bytes[3] != 'X') return false;
        if (GetU16(bytes, 4) != 1) return false;
        if (GetU16(bytes, 6) != static_cast<uint32_t>(m_CellsX) || GetU16(bytes, 8) != static_cast<uint32_t>(m_CellsZ)) return false;
        if (GetI32(bytes, 10) != m_Extent.originMetres.x || GetI32(bytes, 14) != m_Extent.originMetres.y) return false;
        std::vector<uint8_t> bits;
        bits.reserve(m_Bits.size());
        size_t at = kExploredHeaderBytes;
        while (at < bytes.size()) {
            if (at + 2 > bytes.size()) return false;
            const uint8_t n = bytes[at];
            if (n == 0 || bits.size() + n > m_Bits.size()) return false;
            bits.insert(bits.end(), n, bytes[at + 1]);
            at += 2;
        }
        if (bits.size() != m_Bits.size()) return false;
        m_Bits = std::move(bits);
        m_LastCell = glm::ivec2(INT32_MIN);
        return true;
    }

    // --- the baker ---------------------------------------------------------------------------------------------------

    uint32_t MapBakeStats::KnownTexels(const MapImage& image) const {
        uint32_t n = 0;
        const std::span<const uint32_t> words = image.Words();
        for (size_t i = kMapTexelWord; i < words.size(); ++i) n += (words[i] & kMapKnown) != 0 ? 1u : 0u;
        return n;
    }

    MapBaker::MapBaker() = default;

    bool MapBaker::Start(const MapExtent& extent, const MaterialLibrary& library, const WorldMaterials& ids, std::string* why) {
        m_Running = false;
        if (!m_Image.Reset(extent, why)) return false;
        m_Library = &library;
        m_Ids = ids;
        BuildPalettes();
        m_Explored.Reset(extent);
        m_Baked.clear();
        m_VoxelSize = 0.0f;
        m_Stats = MapBakeStats{};
        m_Running = true;
        return true;
    }

    void MapBaker::BuildPalettes() {
        std::array<uint32_t, 256> minimap{}, inks{};
        for (int id = 1; id < 256; ++id) {
            const auto i = static_cast<uint8_t>(id);
            minimap[static_cast<size_t>(id)] = MinimapColour(m_Library->Get(kWorldPalette, i));
            inks[static_cast<size_t>(id)] = ParchmentInk(MapClassOf(*m_Library, m_Ids, i));
        }
        m_Image.SetPalettes(minimap, inks);
        m_PaletteRevision = m_Library->Revision();
    }

    bool MapBaker::BakeColumn(const World& world, int cx, int cz) {
        const MapExtent& e = m_Image.Extent();
        const double vs = static_cast<double>(world.VoxelSize());
        // The texels whose sample voxel column lies in this chunk column, per axis.
        const auto range = [vs](int chunk, int origin, int size, std::array<int, 8>& tex, std::array<int, 8>& local) {
            int n = 0;
            const int lo = chunk * kChunkSize;
            int t = std::max(0, static_cast<int>(std::ceil(lo * vs - origin - 0.5)) - 1);
            for (; t < size && n < 8; ++t) {
                const int v = static_cast<int>(std::floor((origin + t + 0.5) / vs));
                if (v < lo) continue;
                if (v >= lo + kChunkSize) break;
                tex[static_cast<size_t>(n)] = t;
                local[static_cast<size_t>(n)] = v - lo;
                ++n;
            }
            return n;
        };
        std::array<int, 8> tx{}, lx{}, tz{}, lz{};
        const int nx = range(cx, e.originMetres.x, e.sizeMetres.x, tx, lx);
        const int nz = range(cz, e.originMetres.y, e.sizeMetres.y, tz, lz);
        if (nx == 0 || nz == 0) return false;
        const int top = world.ColumnTopRow(cx, cz);
        if (top < 0) return false;
        const int minY = world.WindowMinChunk().y;

        struct Sample {
            int y = -1;
            uint8_t id = 0;
            bool open = true;
        };
        std::array<Sample, 64> samples{};
        int open = nx * nz;
        for (int r = top - 1; r >= 0 && open > 0; --r) {
            const glm::ivec3 c(cx, minY + r, cz);
            const CellState state = world.StateOf(c);
            if (state == CellState::Unloaded || state == CellState::Loading) {
                ++m_Stats.incomplete;
                return false;
            }
            if (state == CellState::Empty) continue;
            const int baseY = c.y * kChunkSize;
            if (state == CellState::Uniform) {
                uint8_t u = 0;
                world.GetChunk(c, &u);
                if (u == 0) continue;
                for (int i = 0; i < nx * nz; ++i) {
                    Sample& s = samples[static_cast<size_t>(i)];
                    if (!s.open) continue;
                    s = {baseY + kChunkSize - 1, u, false};
                    --open;
                }
                continue;
            }
            const Chunk* k = state == CellState::Dense ? world.GetChunk(c) : nullptr;
            if (k == nullptr) {
                if (!world.ReadChunk(c, m_Scratch)) {
                    ++m_Stats.incomplete;
                    return false;
                }
                k = &m_Scratch;
            }
            for (int j = 0; j < nz; ++j)
                for (int i = 0; i < nx; ++i) {
                    Sample& s = samples[static_cast<size_t>(i + j * nx)];
                    if (!s.open) continue;
                    for (int ly = kChunkSize - 1; ly >= 0; --ly) {
                        const uint8_t id = k->Get(lx[static_cast<size_t>(i)], ly, lz[static_cast<size_t>(j)]);
                        if (id == 0) continue;
                        s = {baseY + ly, id, false};
                        --open;
                        break;
                    }
                }
        }
        for (int j = 0; j < nz; ++j)
            for (int i = 0; i < nx; ++i) {
                const Sample& s = samples[static_cast<size_t>(i + j * nx)];
                MapTexel t;
                if (!s.open) {
                    const double dm = std::round(((s.y + 1) * vs - static_cast<double>(e.heightBaseMetres)) * 10.0);
                    t.heightDm = static_cast<uint16_t>(std::clamp(dm, 0.0, 65535.0));
                    t.id = s.id;
                }
                t.known = true;
                const int x = tx[static_cast<size_t>(i)], z = tz[static_cast<size_t>(j)];
                t.explored = m_Explored.Test(x / kMapCellMetres, z / kMapCellMetres);
                m_Image.SetTexel(x, z, PackMapTexel(t));
            }
        ++m_Stats.columnsBaked;
        return true;
    }

    void MapBaker::Update(const World& world, glm::dvec2 focusMetres) {
        if (!m_Running) return;
        if (m_Library != nullptr && m_Library->Revision() != m_PaletteRevision) BuildPalettes();
        const MapExtent& e = m_Image.Extent();
        const double vs = static_cast<double>(world.VoxelSize());
        if (m_VoxelSize != world.VoxelSize()) {
            m_VoxelSize = world.VoxelSize();
            const auto chunkOf = [vs](double metres) { return static_cast<int>(std::floor(std::floor(metres / vs) / kChunkSize)); };
            m_ChunkMin = glm::ivec2(chunkOf(e.originMetres.x + 0.5), chunkOf(e.originMetres.y + 0.5));
            const glm::ivec2 max(chunkOf(e.originMetres.x + e.sizeMetres.x - 0.5), chunkOf(e.originMetres.y + e.sizeMetres.y - 0.5));
            m_ChunkCount = max - m_ChunkMin + 1;
            m_Baked.assign(static_cast<size_t>(m_ChunkCount.x) * static_cast<size_t>(m_ChunkCount.y), 0);
        }
        // Timed from here: the palettes and the first sizing are set-up, not a frame's work.
        const auto start = std::chrono::steady_clock::now();
        const glm::ivec3 m = world.WindowMinChunk();
        const glm::ivec3 size = world.WindowSize();
        const glm::ivec2 focus(static_cast<int>(std::floor(focusMetres.x / (kChunkSize * vs))), static_cast<int>(std::floor(focusMetres.y / (kChunkSize * vs))));
        const int x0 = std::max(m.x, m_ChunkMin.x), x1 = std::min(m.x + size.x, m_ChunkMin.x + m_ChunkCount.x);
        const int z0 = std::max(m.z, m_ChunkMin.y), z1 = std::min(m.z + size.z, m_ChunkMin.y + m_ChunkCount.y);
        m_Dirty.clear();
        for (int cz = z0; cz < z1; ++cz)
            for (int cx = x0; cx < x1; ++cx) {
                const uint64_t rev = world.ColumnRevision(cx, cz);
                const size_t i = static_cast<size_t>(cx - m_ChunkMin.x) + static_cast<size_t>(cz - m_ChunkMin.y) * static_cast<size_t>(m_ChunkCount.x);
                if (rev == 0 || rev == m_Baked[i]) continue;
                const int dx = cx - focus.x, dz = cz - focus.y;
                m_Dirty.push_back({dx * dx + dz * dz, cz, cx, rev});
            }
        const double scanMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        const size_t n = std::min<size_t>(m_Dirty.size(), static_cast<size_t>(kBakeColumnsPerFrame));
        const auto before = [](const Dirty& a, const Dirty& b) {
            if (a.d2 != b.d2) return a.d2 < b.d2;
            if (a.cz != b.cz) return a.cz < b.cz;
            return a.cx < b.cx;
        };
        std::partial_sort(m_Dirty.begin(), m_Dirty.begin() + static_cast<std::ptrdiff_t>(n), m_Dirty.end(), before);
        uint32_t baked = 0;
        for (size_t k = 0; k < n; ++k) {
            // Packed cells are decoded here (ReadChunk): one frame of them took up to 9 ms before this cap.
            if (k > 0 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() > kBakeFrameMs) break;
            const Dirty& d = m_Dirty[k];
            // An incomplete column is recorded too: it becomes complete only through a load, which changes the revision.
            if (BakeColumn(world, d.cx, d.cz)) ++baked;
            m_Baked[static_cast<size_t>(d.cx - m_ChunkMin.x) + static_cast<size_t>(d.cz - m_ChunkMin.y) * static_cast<size_t>(m_ChunkCount.x)] = d.revision;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        m_Stats.maxColumnsInFrame = std::max(m_Stats.maxColumnsInFrame, baked);
        m_Stats.maxFrameMs = std::max(m_Stats.maxFrameMs, ms);
        m_Stats.maxScanMs = std::max(m_Stats.maxScanMs, scanMs);
        m_Stats.totalMs += ms;
        ++m_Stats.updates;
    }

    void MapBaker::MarkExplored(std::span<const glm::ivec2> cells) {
        for (const glm::ivec2 c : cells)
            for (int z = c.y * kMapCellMetres; z < (c.y + 1) * kMapCellMetres; ++z)
                for (int x = c.x * kMapCellMetres; x < (c.x + 1) * kMapCellMetres; ++x) {
                    const uint32_t w = m_Image.Texel(x, z);
                    if ((w & kMapKnown) != 0) m_Image.SetTexel(x, z, w | kMapExplored);
                }
    }

    uint32_t MapBaker::Reveal(glm::dvec2 feetMetres) {
        if (!m_Running) return 0;
        m_NewCells.clear();
        const uint32_t n = m_Explored.Reveal(feetMetres, &m_NewCells);
        MarkExplored(m_NewCells);
        return n;
    }

    uint32_t MapBaker::RevealAll() {
        if (!m_Running) return 0;
        m_NewCells.clear();
        const uint32_t n = m_Explored.RevealAll(&m_NewCells);
        MarkExplored(m_NewCells);
        return n;
    }

    void MapBaker::ApplyExplored() {
        if (!m_Running) return;
        for (int z = 0; z < m_Image.Height(); ++z)
            for (int x = 0; x < m_Image.Width(); ++x) {
                const uint32_t w = m_Image.Texel(x, z);
                if ((w & kMapKnown) == 0) continue;
                const bool on = m_Explored.Test(x / kMapCellMetres, z / kMapCellMetres);
                m_Image.SetTexel(x, z, on ? (w | kMapExplored) : (w & ~kMapExplored));
            }
    }
}
