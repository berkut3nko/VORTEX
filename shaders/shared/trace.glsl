// =============================================================================
//  Voxel ray traversal - shared by the GPU shaders and the C++ engine.
// =============================================================================
//  (Written in the GLSL/C++ common subset, see shared/vx_cpp.h.)
//
//  Data model
//    chunk   32^3 voxels with a 3-level occupancy pyramid (8^3 cells, 4^3 blocks, voxels)
//    world   a toroidal grid of chunk slots around the camera ("window")
//    object  one or more chunks with an affine transform, organised in a BVH
//
//  The including side provides the data through these macros:
//    VX_GRID_ENTRY(i)                 uint   world grid entry (0 = empty,
//                                            bit 31 set = uniform solid chunk, low byte = id,
//                                            VX_GRID_PENDING = not loaded yet: the ray stops there
//                                            with material 0 (drawn as fog / horizon colour),
//                                            otherwise chunk slot + 1)
//    VX_GRID_COLUMN_TOP(c)            uint   per column c = x + z * size.x (toroidal like the
//                                            cells): window rows >= this value are air in it
//    VX_GRID_CONTENT_TOP              uint   largest column top: rows >= it are air everywhere
//    VX_GRID_REGION_TOP(r)            uint   per 4 x 4 columns of the window (window-relative,
//                                            r = rx + rz * ceil(size.x / 4)): largest column top
//    VX_GRID_SIZE                     ivec3  window size in chunks
//    VX_GRID_MIN_CHUNK                ivec3  absolute chunk coordinate of the window minimum
//    VX_GRID_ORIGIN                   vec3   position of the window minimum in ray space
//    VX_VOXEL_SIZE / VX_INV_VOXEL_SIZE float edge length of a world voxel in ray space units
//    VX_OCC_WORD(slot, w)             uint   word `w` of the occupancy pyramid of a chunk
//    VX_VOXEL_ID(slot, k)             uint   material id of voxel `k` (block-ordered index)
//    VX_SKIP_ID                       uint   world voxels of this id do not stop a ray (the water the
//                                            camera is in, water.md); 0 = none. Objects never skip.
//    VX_LIQUID_WORD(slot, w)          uint   word `w` of the liquid masks of a chunk (voxel::LiquidMasks; read only with a
//                                            VX_SKIP_ID): the cell and block masks of what is not that liquid, then
//                                            those of the cells and blocks full of it
//    VX_BVH_NODE_COUNT                uint
//    VX_BVH_MIN(n) / VX_BVH_MAX(n)    vec3   node bounds
//    VX_BVH_A(n) / VX_BVH_B(n)        uint   leaf: A = instance, B != 0; inner: children A, A+1
//    VX_INSTANCE_WORLD_TO_LOCAL(i)    mat4   ray space -> chunk-local voxel space
//    VX_INSTANCE_BOUNDS_MIN/MAX(i)    ivec3  voxel bounds inside the chunk, [min, max)
//    VX_INSTANCE_SLOT(i)              uint   chunk slot
// =============================================================================
#ifndef VX_SHARED_TRACE_GLSL
#define VX_SHARED_TRACE_GLSL

VX_CONST_INT(VX_CHUNK_SIZE, 32)
VX_CONST_UINT(VX_OCC_BLOCK_OFFSET, 2u)       // word offset of the 4^3 block mask
VX_CONST_UINT(VX_OCC_VOXEL_OFFSET, 18u)      // word offset of the per-voxel masks
VX_CONST_UINT(VX_LIQUID_FULL_OFFSET, 18u)    // word offset of the masks of full cells and blocks in VX_LIQUID_WORD
VX_CONST_UINT(VX_GRID_UNIFORM_FLAG, 0x80000000u)
VX_CONST_UINT(VX_GRID_PENDING, 0x80000000u)    // uniform flag, material 0
VX_CONST_UINT(VX_INVALID, 0xFFFFFFFFu)
VX_CONST_INT(VX_MAX_CHUNK_STEPS, 192)
VX_CONST_INT(VX_MAX_GRID_STEPS, 512)
VX_CONST_INT(VX_BVH_STACK_SIZE, 32)

struct VxHit {
    float t;         // ray parameter at the hit
    vec3  normal;    // unit normal of the face that was hit, in ray space
    ivec3 voxel;     // voxel coordinate: window-local for the world, chunk-local for instances
    uint  slot;      // chunk slot (VX_INVALID for a uniform chunk)
    uint  material;  // voxel id, 1..255
    uint  instance;  // instance index, VX_INVALID when the world was hit
    int   steps;     // traversal iterations (profiling / debug views)
};

VxHit VxMiss() {
    VxHit h;
    h.t = 3.0e38f;
    h.normal = vec3(0.0f, 1.0f, 0.0f);
    h.voxel = ivec3(0);
    h.slot = VX_INVALID;
    h.material = 0u;
    h.instance = VX_INVALID;
    h.steps = 0;
    return h;
}

// A zero direction component would turn into inf/NaN in the slab maths. Nudging it to a tiny
// value keeps every expression finite and changes the ray by less than a millionth.
vec3 VxSafeDirection(vec3 d) {
    float eps = 1.0e-6f;
    vec3 r = d;
    if (abs(r.x) < eps) r.x = (r.x < 0.0f) ? -eps : eps;
    if (abs(r.y) < eps) r.y = (r.y < 0.0f) ? -eps : eps;
    if (abs(r.z) < eps) r.z = (r.z < 0.0f) ? -eps : eps;
    return r;
}

// perf.md G1: the ray parameter, in voxel units, at which a ray of unit direction `rd` has gone
// `radiusMetres` horizontally; 1.0e9 for radiusMetres <= 0 (edge fog off). The edge fog is a
// horizontal distance: dividing by the full ray length would cut steep rays short.
float VxEdgeFogTMax(vec3 rd, float radiusMetres, float voxelSize) {
    if (radiusMetres <= 0.0f) return 1.0e9f;
    float horizontal = max(sqrt(rd.x * rd.x + rd.z * rd.z), 1.0e-6f);
    return radiusMetres / (voxelSize * horizontal);
}

// a mod n in [0, n) for n > 0. GLSL leaves % undefined for a negative operand (Intel follows C, NVIDIA does
// not), so a negative a never meets %.
int VxPosMod(int a, int n) {
    return a >= 0 ? a % n : n - 1 - (-a - 1) % n;
}

// Index of the smallest component.
int VxMinAxis(vec3 v) {
    if (v.x <= v.y && v.x <= v.z) return 0;
    return (v.y <= v.z) ? 1 : 2;
}

// Normal of the face a ray crossed when it stepped along `axis`. axis < 0 means the ray
// started inside solid matter; the best we can do is oppose its dominant direction.
vec3 VxFaceNormal(int axis, vec3 rd) {
    int a = axis;
    if (a < 0) {
        vec3 m = abs(rd);
        a = (m.x >= m.y && m.x >= m.z) ? 0 : ((m.y >= m.z) ? 1 : 2);
    }
    vec3 n = vec3(0.0f);
    n[a] = (rd[a] > 0.0f) ? -1.0f : 1.0f;
    return n;
}

// Slab test against an axis aligned box. `axis` receives the axis of the entry face.
bool VxRayBox(vec3 ro, vec3 invRd, vec3 boxMin, vec3 boxMax,
              VX_OUT(float) tEnter, VX_OUT(float) tExit, VX_OUT(int) axis) {
    vec3 t0 = (boxMin - ro) * invRd;
    vec3 t1 = (boxMax - ro) * invRd;
    vec3 tn = min(t0, t1);
    vec3 tf = max(t0, t1);
    tEnter = max(tn.x, max(tn.y, tn.z));
    tExit = min(tf.x, min(tf.y, tf.z));
    axis = (tn.x >= tn.y && tn.x >= tn.z) ? 0 : ((tn.y >= tn.z) ? 1 : 2);
    return tExit >= tEnter;
}

vec3 VxTransformPoint(mat4 m, vec3 p) { return vec3(m * vec4(p, 1.0f)); }
vec3 VxTransformVector(mat4 m, vec3 v) { return vec3(m * vec4(v, 0.0f)); }

// -----------------------------------------------------------------------------
//  One chunk.
//
//  The ray is given in chunk-local voxel units and is already known to be inside the box
//  [bmin, bmax) for t in [tStart, tEnd]. entryAxis is the axis of the face it came in
//  through (-1 if it starts inside).
//
//  Each iteration looks at the cell the ray is in. If the 8^3 cell, the 4^3 block or the voxel
//  is empty, the ray jumps to the exit face of that whole cube - so empty space costs one
//  step per cube, not one per voxel. The exit position is recomputed from the plane it
//  crosses (never accumulated), and the next cell is derived from it with the crossed axis
//  set exactly, so there is no drift and no epsilon tuning.
//
//  `skip` is an id the ray passes through (0 = none). Its cells and blocks are empty in the liquid masks, so only a
//  voxel of it beside another material costs a step of its own.
// -----------------------------------------------------------------------------
bool VxTraceChunk(uint slot, vec3 ro, vec3 rd, vec3 invRd, float tStart, float tEnd,
                  int entryAxis, ivec3 bmin, ivec3 bmax, uint skip, VX_INOUT(VxHit) hit) {
    ivec3 cell = clamp(ivec3(floor(ro + rd * tStart)), bmin, bmax - ivec3(1));
    if (entryAxis >= 0) {
        cell[entryAxis] = (rd[entryAxis] > 0.0f) ? bmin[entryAxis] : bmax[entryAxis] - 1;
    }

    vec3 stepPos = vec3(rd.x >= 0.0f ? 1.0f : 0.0f, rd.y >= 0.0f ? 1.0f : 0.0f, rd.z >= 0.0f ? 1.0f : 0.0f);
    float t = tStart;
    int axis = entryAxis;

    for (int i = 0; i < VX_MAX_CHUNK_STEPS; ++i) {
        hit.steps += 1;

        int size = 1;
        ivec3 c8 = cell >> 3;
        uint ci = uint(c8.x + c8.y * 4 + c8.z * 16);
        uint cells = (skip == 0u) ? VX_OCC_WORD(slot, ci >> 5u) : VX_LIQUID_WORD(slot, ci >> 5u);
        if (((cells >> (ci & 31u)) & 1u) == 0u) {
            size = 8;
        } else {
            ivec3 b4 = cell >> 2;
            uint bi = uint(b4.x + b4.y * 8 + b4.z * 64);
            uint blocks = (skip == 0u) ? VX_OCC_WORD(slot, VX_OCC_BLOCK_OFFSET + (bi >> 5u)) : VX_LIQUID_WORD(slot, VX_OCC_BLOCK_OFFSET + (bi >> 5u));
            if (((blocks >> (bi & 31u)) & 1u) == 0u) {
                size = 4;
            } else {
                ivec3 l = cell & 3;
                uint li = uint(l.x + l.y * 4 + l.z * 16);
                // One word holds the 32 voxels of the block's lower or upper half (z < 2 / z >= 2).
                uint word = VX_OCC_WORD(slot, VX_OCC_VOXEL_OFFSET + bi * 2u + (li >> 5u));
                if (((word >> (li & 31u)) & 1u) != 0u && (skip == 0u || VX_VOXEL_ID(slot, bi * 64u + li) != skip)) {
                    hit.t = t;
                    hit.normal = VxFaceNormal(axis, rd);
                    hit.voxel = cell;
                    hit.slot = slot;
                    hit.material = VX_VOXEL_ID(slot, bi * 64u + li);
                    return true;
                }
                // Free extra level: the 2^3 group this voxel belongs to lies entirely in the word
                // just fetched. If none of its eight bits is set, leave the whole group at once.
                ivec3 g = l & 2;
                uint groupShift = uint(g.x + g.y * 4);   // both z layers of the group are in this word
                if ((word & (0x00330033u << groupShift)) == 0u) size = 2;
            }
        }

        // Leave the empty cube of edge `size` that contains `cell`.
        ivec3 cubeMin = cell & ivec3(~(size - 1));
        vec3 exitPlane = vec3(cubeMin) + stepPos * float(size);
        vec3 tAxis = (exitPlane - ro) * invRd;
        axis = VxMinAxis(tAxis);
        float tNext = tAxis[axis];
        if (tNext >= tEnd) return false;
        t = max(t, tNext);

        ivec3 next = clamp(ivec3(floor(ro + rd * t)), cubeMin, cubeMin + ivec3(size - 1));
        next[axis] = (rd[axis] >= 0.0f) ? cubeMin[axis] + size : cubeMin[axis] - 1;
        if (next[axis] < bmin[axis] || next[axis] >= bmax[axis]) return false;
        cell = next;
    }
    return false;
}

// -----------------------------------------------------------------------------
//  The world: a DDA over the chunk grid, descending into VxTraceChunk for chunks that
//  contain geometry. `ro` is in window-local voxel units (the window minimum is the origin).
// -----------------------------------------------------------------------------
bool VxTraceWorld(vec3 ro, vec3 rdIn, float tMin, float tMax, VX_INOUT(VxHit) hit) {
    vec3 rd = VxSafeDirection(rdIn);
    vec3 invRd = vec3(1.0f) / rd;
    ivec3 gridSize = VX_GRID_SIZE;
    float cs = float(VX_CHUNK_SIZE);

    float tEnter;
    float tExit;
    int axis;
    if (!VxRayBox(ro, invRd, vec3(0.0f), vec3(gridSize) * cs, tEnter, tExit, axis)) return false;
    float t = max(tEnter, tMin);
    float tEnd = min(tExit, tMax);
    if (t >= tEnd) return false;
    if (tEnter <= tMin) axis = -1;

    ivec3 cc = clamp(ivec3(floor((ro + rd * t) / cs)), ivec3(0), gridSize - ivec3(1));
    if (axis >= 0) cc[axis] = (rd[axis] > 0.0f) ? 0 : gridSize[axis] - 1;

    vec3 stepPos = vec3(rd.x >= 0.0f ? 1.0f : 0.0f, rd.y >= 0.0f ? 1.0f : 0.0f, rd.z >= 0.0f ? 1.0f : 0.0f);
    ivec3 stepDir = ivec3(rd.x >= 0.0f ? 1 : -1, rd.y >= 0.0f ? 1 : -1, rd.z >= 0.0f ? 1 : -1);
    ivec3 gridMin = VX_GRID_MIN_CHUNK;
    // The toroidal phase of the window, once per ray: cell cc (always in [0, gridSize)) lives at
    // phase + cc, wrapped once (perf.md G2; the old form took six modulos per grid step).
    ivec3 phase = ivec3(VxPosMod(gridMin.x, gridSize.x), VxPosMod(gridMin.y, gridSize.y), VxPosMod(gridMin.z, gridSize.z));
    int contentTop = int(VX_GRID_CONTENT_TOP);

    for (int i = 0; i < VX_MAX_GRID_STEPS; ++i) {
        hit.steps += 1;

        // The grid is addressed toroidally, so moving the window never copies entries.
        // (The phase is a positive modulo, not a mask: the window size need not be a power of two.)
        ivec3 w = phase + cc;
        w.x -= (w.x >= gridSize.x) ? gridSize.x : 0;
        w.y -= (w.y >= gridSize.y) ? gridSize.y : 0;
        w.z -= (w.z >= gridSize.z) ? gridSize.z : 0;
        int columnTop = int(VX_GRID_COLUMN_TOP(uint(w.x + w.z * gridSize.x)));

        if (cc.y >= columnTop) {
            // Above everything in this column: a rising ray above every column is done, any
            // other ray crosses an air prism in one step - out through x / z, or down onto the
            // top. The prism is the whole 4 x 4 column region when the ray is above all of it.
            if (rd.y > 0.0f && cc.y >= contentTop) return false;
            ivec3 r0 = ivec3((cc.x >> 2) << 2, 0, (cc.z >> 2) << 2);
            int regionTop = int(VX_GRID_REGION_TOP(uint((cc.x >> 2) + (cc.z >> 2) * ((gridSize.x + 3) >> 2))));
            ivec3 pmin = cc;
            ivec3 pmax = cc + ivec3(1);
            int prismTop = columnTop;
            if (cc.y >= regionTop) {
                pmin = r0;
                pmax = min(r0 + ivec3(4, 0, 4), gridSize);
                prismTop = regionTop;
            }
            vec3 prismExit = vec3(rd.x >= 0.0f ? float(pmax.x) : float(pmin.x), 0.0f, rd.z >= 0.0f ? float(pmax.z) : float(pmin.z)) * cs;
            prismExit.y = (rd.y >= 0.0f) ? float(gridSize.y) * cs : float(prismTop) * cs;
            vec3 tPrism = (prismExit - ro) * invRd;
            int prismAxis = VxMinAxis(tPrism);
            float tPrismExit = tPrism[prismAxis];
            if (tPrismExit >= tEnd) return false;
            t = max(t, tPrismExit);
            axis = prismAxis;
            // The cell the ray enters: the crossed axis from the prism's face, the others from
            // the position, kept inside the prism's extent.
            vec3 at = (ro + rd * t) / cs;
            ivec3 next = clamp(ivec3(floor(at)), ivec3(pmin.x, 0, pmin.z), ivec3(pmax.x - 1, gridSize.y - 1, pmax.z - 1));
            if (prismAxis == 1) {
                if (rd.y >= 0.0f || prismTop <= 0) return false;      // out of the top / the bottom
                next.y = prismTop - 1;
            } else {
                next[prismAxis] = (rd[prismAxis] >= 0.0f) ? pmax[prismAxis] : pmin[prismAxis] - 1;
                if (next[prismAxis] < 0 || next[prismAxis] >= gridSize[prismAxis]) return false;
            }
            cc = next;
            continue;
        }

        vec3 exitPlane = (vec3(cc) + stepPos) * cs;
        vec3 tAxis = (exitPlane - ro) * invRd;
        int exitAxis = VxMinAxis(tAxis);
        float tCellExit = tAxis[exitAxis];

        uint entry = VX_GRID_ENTRY(uint((w.x + w.z * gridSize.x) * gridSize.y + w.y));   // column-major
        if (entry != 0u) {
            ivec3 chunkMin = cc * VX_CHUNK_SIZE;
            if (VX_SKIP_ID != 0u && entry == (VX_GRID_UNIFORM_FLAG | VX_SKIP_ID)) {
                // A chunk full of the skipped id: crossed in one step, like air.
            } else if ((entry & VX_GRID_UNIFORM_FLAG) != 0u) {
                // A chunk made of a single material has no storage: its surface is its box.
                // (VX_GRID_PENDING lands here too, with material 0.)
                ivec3 v = clamp(ivec3(floor(ro + rd * t)), chunkMin, chunkMin + ivec3(VX_CHUNK_SIZE - 1));
                if (axis >= 0) v[axis] = (rd[axis] > 0.0f) ? chunkMin[axis] : chunkMin[axis] + VX_CHUNK_SIZE - 1;
                hit.t = t;
                hit.normal = VxFaceNormal(axis, rd);
                hit.voxel = v;
                hit.slot = VX_INVALID;
                hit.material = entry & 0xFFu;
                hit.instance = VX_INVALID;
                return true;
            } else if (VxTraceChunk(entry - 1u, ro - vec3(chunkMin), rd, invRd, t, min(tCellExit, tEnd), axis,
                                    ivec3(0), ivec3(VX_CHUNK_SIZE), VX_SKIP_ID, hit)) {
                hit.voxel += chunkMin;
                hit.instance = VX_INVALID;
                return true;
            }
        }

        if (tCellExit >= tEnd) return false;
        t = max(t, tCellExit);
        axis = exitAxis;
        cc[axis] += stepDir[axis];
        if (cc[axis] < 0 || cc[axis] >= gridSize[axis]) return false;
    }
    return false;
}

// -----------------------------------------------------------------------------
//  Dynamic objects: BVH over instance bounds, then VxTraceChunk in each candidate's
//  local space. Rays keep their world parametrisation (the local direction is not
//  re-normalised), so `t` values from different instances are directly comparable.
// -----------------------------------------------------------------------------
bool VxTraceInstances(vec3 ro, vec3 rdIn, float tMin, float tMax, bool anyHit, VX_INOUT(VxHit) hit) {
    uint nodeCount = VX_BVH_NODE_COUNT;
    if (nodeCount == 0u) return false;

    vec3 rd = VxSafeDirection(rdIn);
    vec3 invRd = vec3(1.0f) / rd;

    uint stack[VX_BVH_STACK_SIZE];
    int sp = 0;
    stack[sp] = 0u;
    sp += 1;

    bool found = false;
    float tBest = tMax;

    while (sp > 0) {
        sp -= 1;
        uint node = stack[sp];
        hit.steps += 1;

        float tn;
        float tf;
        int ax;
        if (!VxRayBox(ro, invRd, VX_BVH_MIN(node), VX_BVH_MAX(node), tn, tf, ax)) continue;
        if (tf < tMin || tn > tBest) continue;

        uint a = VX_BVH_A(node);
        if (VX_BVH_B(node) == 0u) {
            if (sp + 2 <= VX_BVH_STACK_SIZE) {
                stack[sp] = a;
                stack[sp + 1] = a + 1u;
                sp += 2;
            }
            continue;
        }

        mat4 toLocal = VX_INSTANCE_WORLD_TO_LOCAL(a);
        vec3 lro = VxTransformPoint(toLocal, ro);
        vec3 lrd = VxSafeDirection(VxTransformVector(toLocal, rd));
        vec3 linv = vec3(1.0f) / lrd;
        ivec3 bmin = VX_INSTANCE_BOUNDS_MIN(a);
        ivec3 bmax = VX_INSTANCE_BOUNDS_MAX(a);

        float te;
        float tx;
        int entryAxis;
        if (!VxRayBox(lro, linv, vec3(bmin), vec3(bmax), te, tx, entryAxis)) continue;
        float ts = max(te, tMin);
        float tEnd = min(tx, tBest);
        if (ts >= tEnd) continue;
        if (te <= tMin) entryAxis = -1;

        VxHit h = hit;
        if (VxTraceChunk(VX_INSTANCE_SLOT(a), lro, lrd, linv, ts, tEnd, entryAxis, bmin, bmax, 0u, h)) {
            // Normals transform with the inverse transpose of local->world, i.e. the
            // transpose of the 3x3 part of world->local.
            vec3 n = vec3(dot(vec3(toLocal[0]), h.normal), dot(vec3(toLocal[1]), h.normal), dot(vec3(toLocal[2]), h.normal));
            h.normal = normalize(n);
            h.instance = a;
            hit = h;
            tBest = h.t;
            found = true;
            if (anyHit) return true;
        } else {
            hit.steps = h.steps;
        }
    }
    return found;
}

// -----------------------------------------------------------------------------
//  The water column under a liquid surface (water.md, presentation only).
//
//  `surface` is a window-local voxel of id `liquid`. The column is that voxel and the voxels of
//  the same id straight below it, at most VX_WATER_MAX_DEPTH. Returns depth | bed << 8: depth is
//  the column's length in voxels (1..VX_WATER_MAX_DEPTH), bed the id of the voxel under it, 0 for
//  air, a chunk not loaded yet, the window's floor, or a column of the full depth (no bed seen).
//  One grid read per chunk crossed, one id read per voxel.
// -----------------------------------------------------------------------------
VX_CONST_INT(VX_WATER_MAX_DEPTH, 15)

uint VxWaterColumn(ivec3 surface, uint liquid) {
    ivec3 gridSize = VX_GRID_SIZE;
    ivec3 gridMin = VX_GRID_MIN_CHUNK;
    int cx = surface.x >> 5;
    int cz = surface.z >> 5;
    if (cx < 0 || cz < 0 || cx >= gridSize.x || cz >= gridSize.z || surface.y < 0 || surface.y >= gridSize.y * VX_CHUNK_SIZE) return 1u;
    int column = (VxPosMod(gridMin.x + cx, gridSize.x) + VxPosMod(gridMin.z + cz, gridSize.z) * gridSize.x) * gridSize.y;
    int lx = surface.x & 31;
    int lz = surface.z & 31;
    uint blockXZ = uint((lx >> 2) + (lz >> 2) * 64);
    uint voxelXZ = uint((lx & 3) + (lz & 3) * 16);

    uint depth = 1u;
    int chunkY = -1;
    uint entry = 0u;
    for (int i = 1; i < VX_WATER_MAX_DEPTH; ++i) {
        int y = surface.y - i;
        if (y < 0) return depth;
        int cy = y >> 5;
        if (cy != chunkY) {
            chunkY = cy;
            entry = VX_GRID_ENTRY(uint(column + VxPosMod(gridMin.y + cy, gridSize.y)));
        }
        uint id = entry;
        if (entry != 0u) {
            if ((entry & VX_GRID_UNIFORM_FLAG) != 0u) {
                id = entry & 0xFFu;
            } else {
                int ly = y & 31;
                id = VX_VOXEL_ID(entry - 1u, (blockXZ + uint(ly >> 2) * 8u) * 64u + voxelXZ + uint(ly & 3) * 4u);
            }
        }
        if (id != liquid) return depth | (id << 8u);
        depth += 1u;
    }
    return depth;
}

// -----------------------------------------------------------------------------
//  The primary ray of a camera inside a liquid (water.md "The view under water"): it runs through the voxels of
//  id `liquid` and ends where they end. On air it reports the liquid's own surface seen from inside: material =
//  `liquid`, voxel = the last liquid voxel, the normal against the ray. On any other voxel it reports that voxel.
//  A chunk that is not loaded ends it with material 0. False: still in the liquid at tMax, or out of the window.
//
//  `ro` is in window-local voxel units, inside a voxel of the liquid. One step per chunk, 8^3 cell or 4^3 block full of
//  the liquid, one id read per voxel elsewhere. tMax bounds it.
// -----------------------------------------------------------------------------
bool VxTraceLiquid(vec3 ro, vec3 rdIn, float tMax, uint liquid, VX_INOUT(VxHit) hit) {
    vec3 rd = VxSafeDirection(rdIn);
    vec3 invRd = vec3(1.0f) / rd;
    ivec3 gridSize = VX_GRID_SIZE;
    ivec3 gridMin = VX_GRID_MIN_CHUNK;
    ivec3 phase = ivec3(VxPosMod(gridMin.x, gridSize.x), VxPosMod(gridMin.y, gridSize.y), VxPosMod(gridMin.z, gridSize.z));
    vec3 stepPos = vec3(rd.x >= 0.0f ? 1.0f : 0.0f, rd.y >= 0.0f ? 1.0f : 0.0f, rd.z >= 0.0f ? 1.0f : 0.0f);

    ivec3 cell = ivec3(floor(ro));
    ivec3 from = cell;
    ivec3 chunk = ivec3(-1);
    uint entry = 0u;
    float t = 0.0f;
    int axis = -1;
    for (int i = 0; i < VX_MAX_GRID_STEPS; ++i) {
        hit.steps += 1;
        ivec3 cc = cell >> 5;
        if (cc.x < 0 || cc.y < 0 || cc.z < 0 || cc.x >= gridSize.x || cc.y >= gridSize.y || cc.z >= gridSize.z) return false;
        if (cc.x != chunk.x || cc.y != chunk.y || cc.z != chunk.z) {
            chunk = cc;
            ivec3 w = phase + cc;
            w.x -= (w.x >= gridSize.x) ? gridSize.x : 0;
            w.y -= (w.y >= gridSize.y) ? gridSize.y : 0;
            w.z -= (w.z >= gridSize.z) ? gridSize.z : 0;
            entry = VX_GRID_ENTRY(uint((w.x + w.z * gridSize.x) * gridSize.y + w.y));
        }

        int size = 1;
        uint id = 0u;
        if ((entry & VX_GRID_UNIFORM_FLAG) != 0u) {
            id = entry & 0xFFu;
            size = VX_CHUNK_SIZE;
        } else if (entry != 0u) {
            ivec3 v = cell & 31;
            ivec3 b4 = v >> 2;
            ivec3 l = v & 3;
            uint bi = uint(b4.x + b4.y * 8 + b4.z * 64);
            uint ci = uint((v.x >> 3) + (v.y >> 3) * 4 + (v.z >> 3) * 16);
            if (((VX_LIQUID_WORD(entry - 1u, VX_LIQUID_FULL_OFFSET + (ci >> 5u)) >> (ci & 31u)) & 1u) != 0u) {
                id = liquid;
                size = 8;
            } else if (((VX_LIQUID_WORD(entry - 1u, VX_LIQUID_FULL_OFFSET + VX_OCC_BLOCK_OFFSET + (bi >> 5u)) >> (bi & 31u)) & 1u) != 0u) {
                id = liquid;
                size = 4;
            } else {
                id = VX_VOXEL_ID(entry - 1u, bi * 64u + uint(l.x + l.y * 4 + l.z * 16));
            }
        }
        if (id != liquid) {
            bool air = id == 0u && entry != VX_GRID_PENDING;
            hit.t = t;
            hit.normal = VxFaceNormal(axis, rd);
            hit.voxel = air ? from : cell;
            hit.slot = (entry == 0u || size > 1) ? VX_INVALID : entry - 1u;
            hit.material = air ? liquid : id;
            hit.instance = VX_INVALID;
            return true;
        }

        ivec3 cubeMin = cell & ivec3(~(size - 1));
        vec3 tAxis = (vec3(cubeMin) + stepPos * float(size) - ro) * invRd;
        axis = VxMinAxis(tAxis);
        t = max(t, tAxis[axis]);
        if (t >= tMax) return false;
        ivec3 next = clamp(ivec3(floor(ro + rd * t)), cubeMin, cubeMin + ivec3(size - 1));
        next[axis] = (rd[axis] >= 0.0f) ? cubeMin[axis] + size - 1 : cubeMin[axis];
        from = next;
        next[axis] += (rd[axis] >= 0.0f) ? 1 : -1;
        cell = next;
    }
    return false;
}

// -----------------------------------------------------------------------------
//  World + objects. `ro` / `rd` are in ray space (render space on the GPU), distances in
//  the same units; rd must be normalised.
// -----------------------------------------------------------------------------
bool VxTraceScene(vec3 ro, vec3 rd, float tMin, float tMax, bool anyHit, VX_INOUT(VxHit) hit) {
    bool found = false;
    float tBest = tMax;
    float inv = VX_INV_VOXEL_SIZE;

    VxHit wh = hit;
    if (VxTraceWorld((ro - VX_GRID_ORIGIN) * inv, rd, tMin * inv, tMax * inv, wh)) {
        wh.t = wh.t * VX_VOXEL_SIZE;
        hit = wh;
        tBest = wh.t;
        found = true;
        if (anyHit) return true;
    } else {
        hit.steps = wh.steps;
    }

    VxHit ih = hit;
    if (VxTraceInstances(ro, rd, tMin, tBest, anyHit, ih)) {
        hit = ih;
        found = true;
    } else {
        hit.steps = ih.steps;
    }
    return found;
}

#endif // VX_SHARED_TRACE_GLSL
