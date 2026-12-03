// Hourglass physics kernels (OpenCL C 1.2 subset).
//
// This file is also compiled as plain C++ by the test suite (through a tiny shim
// that defines __kernel, __global, get_global_id, ...) so the logic can be
// checked against the CPU reference without a GPU.  Keep it to scalar float code:
// no vector types, no images, no local memory.
//
// Contact solving is Jacobi style and written from each particle's own point of
// view (every pair is evaluated once per side), so no atomics are needed except
// for binning grains into grid cells.

#define HG_CAP 32  // grains kept per grid cell

typedef struct {
    float d, nx, ny;
} HgSdf;

static float hg_hash01(unsigned a, unsigned b) {
    unsigned x = a * 747796405u + b * 2891336453u + 12345u;
    x = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
    x = (x >> 22u) ^ x;
    return (float)(x & 0xFFFFFFu) * (1.0f / 16777216.0f);
}

static HgSdf hg_sdf(__global const float* field, int nx, int ny, float x0, float y0,
                    float inv_res, float x, float y) {
    float fx = (x - x0) * inv_res;
    float fy = (y - y0) * inv_res;
    fx = fmin(fmax(fx, 0.0f), (float)(nx - 1) - 0.001f);
    fy = fmin(fmax(fy, 0.0f), (float)(ny - 1) - 0.001f);
    int ix = (int)fx;
    int iy = (int)fy;
    float tx = fx - (float)ix;
    float ty = fy - (float)iy;
    int a = (iy * nx + ix) * 3;
    int b = a + 3;
    int c = a + nx * 3;
    int d = c + 3;
    float w00 = (1.0f - tx) * (1.0f - ty);
    float w10 = tx * (1.0f - ty);
    float w01 = (1.0f - tx) * ty;
    float w11 = tx * ty;
    HgSdf s;
    s.d = field[a] * w00 + field[b] * w10 + field[c] * w01 + field[d] * w11;
    float gx = field[a + 1] * w00 + field[b + 1] * w10 + field[c + 1] * w01 + field[d + 1] * w11;
    float gy = field[a + 2] * w00 + field[b + 2] * w10 + field[c + 2] * w01 + field[d + 2] * w11;
    float len = fmax(sqrt(gx * gx + gy * gy), 1e-6f);
    s.nx = gx / len;
    s.ny = gy / len;
    return s;
}

// Forces, drag, damping, optional agitation, speed limit, then predict positions.
__kernel void k_integrate(__global float* px, __global float* py, __global float* vx,
                          __global float* vy, __global float* qx, __global float* qy,
                          __global const float* size_ratio, int n, float h, float gax, float gay,
                          float drag_quad, float viscosity, float choke, float zone_half,
                          float kick_amp, unsigned seed, float vmax) {
    int i = get_global_id(0);
    if (i >= n) return;
    float u = vx[i];
    float v = vy[i];
    float sr = size_ratio[i];
    float ax = gax;
    float ay = gay;
    if (drag_quad > 0.0f) {
        float sp = sqrt(u * u + v * v);
        ax -= drag_quad * sp * u * sr;
        ay -= drag_quad * sp * v * sr;
    }
    u += ax * h;
    v += ay * h;
    float damp = 0.0f;
    int has = 0;
    if (viscosity > 0.0f) {
        damp = viscosity * sr;
        has = 1;
    }
    int in_zone = fabs(py[i]) < zone_half;
    if (choke > 0.0f) {
        if (in_zone) damp += choke;
        has = 1;
    }
    if (has) {
        float f = 1.0f / (1.0f + damp * h);
        u *= f;
        v *= f;
    }
    if (kick_amp > 0.0f && in_zone) {
        // uniform noise scaled to unit variance
        u += (hg_hash01((unsigned)i, seed) - 0.5f) * 3.4641016f * kick_amp;
        v += (hg_hash01((unsigned)i + 7919u, seed) - 0.5f) * 3.4641016f * kick_amp;
    }
    float sp2 = sqrt(u * u + v * v);
    if (sp2 > vmax) {
        float s = vmax / sp2;
        u *= s;
        v *= s;
    }
    vx[i] = u;
    vy[i] = v;
    qx[i] = px[i];
    qy[i] = py[i];
    px[i] += u * h;
    py[i] += v * h;
}

__kernel void k_clear_grid(__global int* cell_count, int ncell) {
    int c = get_global_id(0);
    if (c < ncell) cell_count[c] = 0;
}

// Put every grain into its grid cell (cell size >= interaction range).
__kernel void k_bin(__global const float* px, __global const float* py,
                    __global int* pcell, __global int* cell_count, __global int* cell_items,
                    int n, int ncx, int ncy, float gx0, float gy0, float inv_cell) {
    int i = get_global_id(0);
    if (i >= n) return;
    int cx = (int)floor((px[i] - gx0) * inv_cell) + 1;
    int cy = (int)floor((py[i] - gy0) * inv_cell) + 1;
    cx = cx < 1 ? 1 : (cx > ncx - 2 ? ncx - 2 : cx);
    cy = cy < 1 ? 1 : (cy > ncy - 2 ? ncy - 2 : cy);
    int c = cy * ncx + cx;
    pcell[i] = c;
    int slot = atomic_inc(&cell_count[c]);
    if (slot < HG_CAP) cell_items[c * HG_CAP + slot] = i;
}

// Moisture bridges and static repulsion: accumulate the force on each grain.
__kernel void k_pair_force(__global const float* px, __global const float* py,
                           __global const float* vx, __global const float* vy,
                           __global const float* r, __global const int* pcell,
                           __global const int* cell_count, __global const int* cell_items,
                           __global float* fx, __global float* fy, int n, int ncx, float cutoff,
                           float moisture, float coh_range, float static_k, float static_reach,
                           float contact, float g0) {
    int i = get_global_id(0);
    if (i >= n) return;
    float xi = px[i], yi = py[i];
    float sx = 0.0f, sy = 0.0f;
    int c0 = pcell[i];
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            int c = c0 + oy * ncx + ox;
            int cnt = cell_count[c];
            if (cnt > HG_CAP) cnt = HG_CAP;
            for (int k = 0; k < cnt; ++k) {
                int j = cell_items[c * HG_CAP + k];
                if (j == i) continue;
                float dx = xi - px[j], dy = yi - py[j];
                float d2 = dx * dx + dy * dy;
                if (!(d2 < cutoff * cutoff)) continue;
                float dist = fmax(sqrt(d2), 1e-6f);
                float nx = dx / dist, ny = dy / dist;
                float rs = r[i] + r[j];
                if (moisture > 0.0f) {
                    if (dist - rs < coh_range * rs) {
                        float a = 1.6f * g0 * moisture;
                        float c10 = 10.0f * moisture;
                        sx += -nx * a - (vx[i] - vx[j]) * c10;
                        sy += -ny * a - (vy[i] - vy[j]) * c10;
                    }
                }
                if (static_k > 0.0f && dist < static_reach) {
                    float q = contact / fmax(dist, 0.6f * contact);
                    float mag = static_k * 0.5f * g0 * q * q;
                    sx += nx * mag;
                    sy += ny * mag;
                }
            }
        }
    }
    fx[i] = sx;
    fy[i] = sy;
}

// Apply the pair forces, then the wall attraction of static electricity.
__kernel void k_apply_force(__global float* px, __global float* py, __global float* vx,
                            __global float* vy, __global const float* r,
                            __global const float* fx, __global const float* fy,
                            __global const float* field, int n, int nx, int ny, float x0,
                            float y0, float inv_res, float h, float static_k, float contact,
                            float g0) {
    int i = get_global_id(0);
    if (i >= n) return;
    float dvx = fx[i] * h, dvy = fy[i] * h;
    vx[i] += dvx;
    vy[i] += dvy;
    px[i] += dvx * h;
    py[i] += dvy * h;
    if (static_k > 0.0f) {
        HgSdf s = hg_sdf(field, nx, ny, x0, y0, inv_res, px[i], py[i]);
        if (s.d < contact * 2.5f && s.d > -contact) {
            float q = contact / fmax(s.d + r[i], 0.8f * contact);
            float mag = static_k * 0.6f * g0 * q * q;
            vx[i] -= s.nx * mag * h;
            vy[i] -= s.ny * mag * h;
            px[i] -= s.nx * mag * h * h;
            py[i] -= s.ny * mag * h * h;
        }
    }
}

// Before solving: remember the velocity and collect bounce impulses of touching pairs.
__kernel void k_pre_bounce(__global const float* px, __global const float* py,
                           __global const float* vx, __global const float* vy,
                           __global const float* r, __global const int* pcell,
                           __global const int* cell_count, __global const int* cell_items,
                           __global float* pvx, __global float* pvy, __global float* bx,
                           __global float* by, int n, int ncx, float e, float thr) {
    int i = get_global_id(0);
    if (i >= n) return;
    pvx[i] = vx[i];
    pvy[i] = vy[i];
    float ax = 0.0f, ay = 0.0f;
    int c0 = pcell[i];
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            int c = c0 + oy * ncx + ox;
            int cnt = cell_count[c];
            if (cnt > HG_CAP) cnt = HG_CAP;
            for (int k = 0; k < cnt; ++k) {
                int j = cell_items[c * HG_CAP + k];
                if (j == i) continue;
                float dx = px[i] - px[j], dy = py[i] - py[j];
                float rs = r[i] + r[j];
                float d2 = dx * dx + dy * dy;
                if (!(d2 < rs * rs)) continue;
                float dist = fmax(sqrt(d2), 1e-6f);
                float nx = dx / dist, ny = dy / dist;
                float closing = -((vx[i] - vx[j]) * nx + (vy[i] - vy[j]) * ny);
                if (closing > thr) {
                    ax += e * closing * nx * 0.5f;
                    ay += e * closing * ny * 0.5f;
                }
            }
        }
    }
    bx[i] = ax;
    by[i] = ay;
}

// One Jacobi pass over grain-grain contacts.  Reads (px,py), writes (ox,oy).
__kernel void k_contacts(__global const float* px, __global const float* py,
                         __global const float* qx, __global const float* qy,
                         __global float* ox, __global float* oy, __global const float* r,
                         __global const float* invm, __global const int* pcell,
                         __global const int* cell_count, __global const int* cell_items, int n,
                         int ncx, float mu_g, float sor) {
    int i = get_global_id(0);
    if (i >= n) return;
    float xi = px[i], yi = py[i], ri = r[i], wi = invm[i];
    float sx = 0.0f, sy = 0.0f;
    int cnt_hits = 0;
    int c0 = pcell[i];
    for (int cyo = -1; cyo <= 1; ++cyo) {
        for (int cxo = -1; cxo <= 1; ++cxo) {
            int c = c0 + cyo * ncx + cxo;
            int cnt = cell_count[c];
            if (cnt > HG_CAP) cnt = HG_CAP;
            for (int k = 0; k < cnt; ++k) {
                int j = cell_items[c * HG_CAP + k];
                if (j == i) continue;
                float dx = xi - px[j], dy = yi - py[j];
                float rs = ri + r[j];
                float d2 = dx * dx + dy * dy;
                if (!(d2 < rs * rs)) continue;
                float dist = fmax(sqrt(d2), 1e-6f);
                float nx = dx / dist, ny = dy / dist;
                float pen = rs - dist;
                float ws = wi + invm[j];
                float share = wi / ws;
                float cx = nx * pen * share, cy = ny * pen * share;
                if (mu_g > 0.0f) {
                    float rx = (xi - qx[i]) - (px[j] - qx[j]);
                    float ry = (yi - qy[i]) - (py[j] - qy[j]);
                    float rn = rx * nx + ry * ny;
                    float tx = rx - rn * nx, ty = ry - rn * ny;
                    float tl = sqrt(tx * tx + ty * ty);
                    float sc = tl < mu_g * pen ? 1.0f : fmin(0.8f * mu_g * pen / fmax(tl, 1e-9f), 1.0f);
                    cx -= tx * sc * share;
                    cy -= ty * sc * share;
                }
                sx += cx;
                sy += cy;
                cnt_hits += 1;
            }
        }
    }
    float avg = sor / (float)(cnt_hits > 1 ? cnt_hits : 1);
    ox[i] = xi + sx * avg;
    oy[i] = yi + sy * avg;
}

// Grain-glass contacts with friction.  Reads (ox,oy), writes (px,py).
__kernel void k_walls(__global float* px, __global float* py, __global const float* ox,
                      __global const float* oy, __global const float* qx,
                      __global const float* qy, __global const float* r,
                      __global const float* field, int n, int nx, int ny, float x0, float y0,
                      float inv_res, float mu_w) {
    int i = get_global_id(0);
    if (i >= n) return;
    float x = ox[i], y = oy[i];
    HgSdf s = hg_sdf(field, nx, ny, x0, y0, inv_res, x, y);
    float pen = r[i] - s.d;
    if (pen > 0.0f) {
        x += s.nx * pen;
        y += s.ny * pen;
        if (mu_w > 0.0f) {
            float dx = x - qx[i], dy = y - qy[i];
            float dn = dx * s.nx + dy * s.ny;
            float tx = dx - dn * s.nx, ty = dy - dn * s.ny;
            float tl = sqrt(tx * tx + ty * ty);
            float sc = tl < mu_w * pen ? 1.0f : fmin(0.8f * mu_w * pen / fmax(tl, 1e-9f), 1.0f);
            x -= tx * sc;
            y -= ty * sc;
        }
    }
    px[i] = x;
    py[i] = y;
}

// Anything that ended up outside the glass is pushed back in.
__kernel void k_safety(__global float* px, __global float* py, __global const float* r,
                       __global const float* field, int n, int nx, int ny, float x0, float y0,
                       float inv_res) {
    int i = get_global_id(0);
    if (i >= n) return;
    HgSdf s = hg_sdf(field, nx, ny, x0, y0, inv_res, px[i], py[i]);
    if (s.d < 0.0f) {
        px[i] += s.nx * (r[i] - s.d);
        py[i] += s.ny * (r[i] - s.d);
    }
}

// Viscous plug in the throat: damp the net displacement of grains there.
__kernel void k_throat(__global float* px, __global float* py, __global const float* qx,
                       __global const float* qy, __global const float* r,
                       __global const float* field, int n, int nx, int ny, float x0, float y0,
                       float inv_res, float zone_half, float f) {
    int i = get_global_id(0);
    if (i >= n) return;
    if (!(fabs(py[i]) < zone_half)) return;
    float x = qx[i] + (px[i] - qx[i]) * f;
    float y = qy[i] + (py[i] - qy[i]) * f;
    HgSdf s = hg_sdf(field, nx, ny, x0, y0, inv_res, x, y);
    float pen = r[i] - s.d;
    if (pen > 0.0f) {
        x += s.nx * pen;
        y += s.ny * pen;
    }
    px[i] = x;
    py[i] = y;
}

// New velocity from the net displacement, plus restitution impulses.
__kernel void k_finalize(__global const float* px, __global const float* py,
                         __global const float* qx, __global const float* qy,
                         __global float* vx, __global float* vy, __global const float* pvx,
                         __global const float* pvy, __global const float* bx,
                         __global const float* by, __global const float* r,
                         __global const float* field, int n, int nx, int ny, float x0, float y0,
                         float inv_res, float h, float e, float thr) {
    int i = get_global_id(0);
    if (i >= n) return;
    float u = (px[i] - qx[i]) / h;
    float v = (py[i] - qy[i]) / h;
    if (e > 0.0f) {
        u += bx[i];
        v += by[i];
        HgSdf s = hg_sdf(field, nx, ny, x0, y0, inv_res, px[i], py[i]);
        if (s.d < r[i] * 1.01f) {
            float vn = pvx[i] * s.nx + pvy[i] * s.ny;
            if (-vn > thr) {
                float add = e * (-vn);
                u += add * s.nx;
                v += add * s.ny;
            }
        }
    }
    vx[i] = u;
    vy[i] = v;
}
