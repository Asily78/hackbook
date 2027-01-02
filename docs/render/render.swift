// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the pictures of the website: a laptop that exists only as a formula, lit by following the light.
// swiftc -O render.swift -o render; ./render SHOT OUT.png WIDTH HEIGHT SAMPLES SCREEN.png KEYS.png [t]
import AppKit
import MetalKit

let shader = """
#include <metal_stdlib>
using namespace metal;
struct Shot { float4 eye, at, lens; float4 lid; float4 light; float4 more; uint4 n; };
// n.z: which Mac. 0 the laptop, 1 a desktop with a screen, 2 the two small desktops, 3 all of them
// lens: fov, aperture, focus, exposure. lid: angle, screen, spill, key light. light: top, left, right, front. more: floor, metal r g b
struct Rand { uint s; float f() { s = s * 747796405u + 2891336453u; uint w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; return float((w >> 22) ^ w) * 2.3283064e-10; } };
static float box2(float2 p, float2 b, float r) { float2 q = abs(p) - b + r; return length(max(q, 0)) + min(max(q.x, q.y), 0.) - r; }
static float slab(float d, float y, float h, float r) { float2 w = float2(d + r, abs(y) - h + r); return min(max(w.x, w.y), 0.) + length(max(w, 0)) - r; }
// A MacBook Air 13-inch in centimetres: 30.41 wide, 21.5 deep, 1.13 high when it is closed
constant float U = 1.9, PITCH = 1.86, SPAN = 27.55, BACK = -9.25;
constant float edges[69] = {0,1.5,2.5,3.5,4.5,5.5,6.5,7.5,8.5,9.5,10.5,11.5,12.5,13.5,14.5, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14.5, 0,1.5,2.5,3.5,4.5,5.5,6.5,7.5,8.5,9.5,10.5,11.5,12.5,13.5,14.5,
  0,1.75,2.75,3.75,4.75,5.75,6.75,7.75,8.75,9.75,10.75,11.75,12.75,14.5, 0,1,2,3,4.25,9.25,10.5,11.5,12.5,13.5};
constant float last4[13] = {0,2.25,3.25,4.25,5.25,6.25,7.25,8.25,9.25,10.25,11.25,12.25,14.5};
constant int first[6] = {0, 15, 30, 45, 0, 59}, many[6] = {14, 14, 14, 13, 12, 9};
static float key(float x, float z, float y, float a, float b, float z0, float z1) { return slab(box2(float2(x - (a + b) / 2, z - (z0 + z1) / 2), float2((b - a) / 2 - .135, (z1 - z0) / 2 - .135), .17), y - .70, .07, .03); }
static float keys(float3 p) {
  float x = p.x + SPAN / 2, z = p.z - BACK, row = clamp(floor(z / PITCH), 0., 5.), best = 1e3;
  for (int k = -1; k <= 1; k++) {
    int r = int(row) + k; if (r < 0 || r > 5) continue;
    for (int i = 0; i < many[r]; i++) {
      float a = (r == 4 ? last4[i] : edges[first[r] + i]) * U, b = (r == 4 ? last4[i + 1] : edges[first[r] + i + 1]) * U;
      if (x < a - 1.2 || x > b + 1.2) continue;
      float z0 = r * PITCH, z1 = z0 + PITCH;
      if (r == 5 && i > 6) { // The arrows are half as high
        best = min(best, key(x, z, p.y, a, b, z0 + PITCH / 2 - .06, z1)); if (i == 7) { best = min(best, key(x, z, p.y, b, b + U, z0, z0 + PITCH / 2 + .06)); best = min(best, key(x, z, p.y, b + U, b + 2 * U, z0 + PITCH / 2 - .06, z1)); }
      } else best = min(best, key(x, z, p.y, a, b, z0, z1));
    }
  }
  return best;
}
static float3 tolid(float3 p, float a) { float3 q = p - float3(0, .765, -10.35); float c = cos(a), s = sin(a); return float3(q.x, c * q.y - s * q.z, s * q.y + c * q.z); }
// The desktops. Centimetres again: 54.7 wide and 46.1 high, 12.7 square and 5 high, 19.7 square and 9.5 high
constant float3 LAP = float3(-33, 0, 9), ALL = float3(0, 0, -12), SMALL = float3(36.5, 0, 12), BIG = float3(40, 0, -9);
static float port(float3 p, float x, float y, float z, float w, float r) { return max(length(float2(max(abs(p.x - x) - w, 0.), p.y - y)) - r, z - .5 - p.z); }
static float2 desktop(float3 p) {
  float b = slab(box2(p.xy - float2(0, 27.3), float2(27.35, 18.8), 1.1), p.z, .575, .12);
  float foot = slab(box2(p.xz - float2(0, -1.2), float2(7.3, 7.3), .7), p.y - .3, .25, .1);
  float3 q = p - float3(0, 9.6, -6.6); float c = cos(.20), d = sin(.20); q = float3(q.x, c * q.y - d * q.z, d * q.y + c * q.z);
  float neck = slab(box2(q.xy, float2(7.3, 9.9), .5), q.z, .25, .1), arm = slab(box2(p.xy - float2(0, 18.6), float2(4, 2.4), .6), p.z + 2.4, 2, .1);
  float m = min(foot, min(neck, arm));
  return b < m ? float2(b, 7) : float2(m, 8);
}
static float2 small(float3 p) {
  float b = slab(box2(p.xz, float2(6.35), 2.4), p.y - 2.7, 2.3, .35), foot = slab(box2(p.xz, float2(5.4), 1.8), p.y - .2, .25, .05);
  b = max(b, -min(min(port(p, -3.1, 2.2, 6.35, .30, .15), port(p, -1.5, 2.2, 6.35, .30, .15)), port(p, 3.2, 2.2, 6.35, 0, .19)));
  return b < foot ? float2(b, 9) : float2(foot, 4);
}
static float2 big(float3 p) {
  float b = slab(box2(p.xz, float2(9.85), 2.3), p.y - 5, 4.5, .35), foot = slab(box2(p.xz, float2(8.8), 1.8), p.y - .3, .35, .05);
  b = max(b, -min(min(port(p, -6.2, 2.4, 9.85, .30, .15), port(p, -4.4, 2.4, 9.85, .30, .15)), port(p, -1.0, 2.4, 9.85, 1.2, .11)));
  return b < foot ? float2(b, 9) : float2(foot, 4);
}
static float2 laptop(float3 p, constant Shot &s);
static float3 home(float3 p, int m, constant Shot &s) { return s.n.z == 3 ? (m < 4 ? p - LAP : m == 7 ? p - ALL : p) : p; }
static float2 scene(float3 p, constant Shot &s) {
  if (s.n.z == 0) return laptop(p, s);
  float2 r = float2(s.more.x > 0 ? p.y : 1e3, 6), o;
  if (s.n.z == 1) { o = desktop(p); return o.x < r.x ? o : r; }
  float k = s.n.z == 3; float3 a = k ? SMALL : float3(-11, 0, 5), b = k ? BIG : float3(7, 0, -3);
  o = small(p - a); if (o.x < r.x) r = o;
  o = big(p - b); if (o.x < r.x) r = o;
  if (k) {
    o = desktop(p - ALL); if (o.x < r.x) r = o;
    float far = length(max(abs(p - LAP - float3(0, 9, -4)) - float3(16, 11, 16), 0));
    o = far > 3 ? float2(far, 1) : laptop(p - LAP - float3(0, .07, 0), s); if (o.x < r.x) r = o;
  }
  return r;
}
static float2 laptop(float3 p, constant Shot &s) {
  float2 r = float2(1e3, 0);
  float plan = box2(p.xz, float2(15.205, 10.75), 1.15), b = slab(plan, p.y - .37, .37, .13);
  if (b < .5) {
    float well = max(box2(p.xz - float2(0, BACK + 3 * PITCH), float2(SPAN / 2 + .09, 3 * PITCH + .09), .28), .60 - p.y);
    b = max(b, -well);
    float pad = box2(p.xz - float2(0, 6.28), float2(6.1, 3.95), .42);
    b = max(b, -max(abs(pad) - .018, .69 - p.y));
    b = max(b, -(length((p - float3(0, .92, 10.86)) * float3(.13, 1, 1)) - .30));
    if (p.x < 0) { float c = 1e3; float w[3] = {.62, .30, .30}, at[3] = {-8.1, -6.1, -4.75};
      for (int i = 0; i < 3; i++) c = min(c, length(float2(max(abs(p.z - at[i]) - w[i], 0.), p.y - .37)) - (i ? .13 : .19));
      b = max(b, -max(c, p.x + 14.9)); }
    else b = max(b, -max(length(float2(p.z + 8.2, p.y - .37)) - .18, 14.9 - p.x));
    r = float2(b, 1);
    float k = keys(p); if (k < r.x) r = float2(k, 2);
  } else r = float2(b - .1, 1);
  float h = slab(box2(p.xz - float2(0, -10.38), float2(13.2, .30), .1), p.y - .62, .16, .1); if (h < r.x) r = float2(h, 4);
  float3 q = tolid(p, s.lid.x);
  float l = slab(box2(q.xz - float2(0, 10.55), float2(15.205, 10.55), 1.15), q.y - .185, .175, .10);
  if (l < r.x) r = float2(l, 3);
  if (s.n.z == 0 && s.more.x > 0 && p.y + .06 < r.x) r = float2(p.y + .06, 6);
  return r;
}
static float3 normal(float3 p, constant Shot &s) { float2 e = float2(1, -1) * .0012; return normalize(e.xyy * scene(p + e.xyy, s).x + e.yyx * scene(p + e.yyx, s).x + e.yxy * scene(p + e.yxy, s).x + e.xxx * scene(p + e.xxx, s).x); }
static float patchy(float3 d, float3 c, float a, float soft) { return smoothstep(a, a + soft, dot(d, normalize(c))); }
static float3 sky(float3 d, constant Shot &s) {
  float3 c = float3(.004, .005, .008);
  c += s.light.x * float3(.80, .88, 1.1) * patchy(d, float3(.1, 1, -.35), .72, .22);
  c += s.light.y * float3(.55, .72, 1.2) * patchy(d, float3(-1, .32, .1), .86, .1);
  c += s.light.z * float3(1.1, .92, .85) * patchy(d, float3(1, .30, -.1), .88, .1);
  c += s.light.w * float3(.9, .95, 1.05) * patchy(d, float3(0, .45, 1), .90, .08);
  return c;
}
static bool plain(float3 p) { return abs(p.x) < 15.15; }
static float3 around(float3 n, float2 u) { float z = 1 - 2 * u.x, r = sqrt(max(0., 1 - z * z)), a = 6.2831853 * u.y; return normalize(n + float3(r * cos(a), r * sin(a), z) * .9999); }
kernel void trace(texture2d<float, access::read_write> out [[texture(0)]], texture2d<float> screen [[texture(1)]], texture2d<float> legend [[texture(2)]],
  constant Shot &s [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {
  constexpr sampler sm(filter::linear, address::clamp_to_edge, mip_filter::linear);
  float2 size = float2(out.get_width(), out.get_height());
  Rand R; R.s = (g.x * 1973u + g.y * 9277u + s.n.x * 26699u) | 1u; R.f(); R.f();
  float3 F = normalize(s.at.xyz - s.eye.xyz), X = normalize(cross(F, float3(0, 1, 0))), Y = cross(X, F), sum = 0;
  for (uint k = 0; k < s.n.y; k++) {
    float2 uv = (float2(g) + float2(R.f(), R.f()) - size / 2) / size.y * 2 * tan(s.lens.x / 2);
    float3 d = normalize(F + X * uv.x - Y * uv.y);
    float a = 6.2831853 * R.f(), rr = sqrt(R.f()) * s.lens.y;
    float3 o = s.eye.xyz + d * 0, focus = o + d * s.lens.z / dot(d, F);
    o += (X * cos(a) + Y * sin(a)) * rr; d = normalize(focus - o);
    float3 T = 1, L = 0;
    for (int bounce = 0; bounce < 5; bounce++) {
      float t = 0; float2 h = 0; bool hit = false;
      for (int i = 0; i < 190; i++) { h = scene(o + d * t, s); if (h.x < .0006 + t * .00002) { hit = true; break; } t += h.x * .93; if (t > (s.n.z ? 260 : 150)) break; }
      if (!hit) { L += T * (bounce == 0 ? float3(0) : sky(d, s)); break; }
      float3 p = o + d * t, n = normal(p, s), base = s.more.yzw, em = 0; float rough = .36, metal = 1;
      if (dot(n, d) > 0) n = -n;
      int m = int(h.y);
      float3 world = p; p = home(p, m, s);
      float3 q = tolid(p, s.lid.x); float ca = cos(s.lid.x), sa = sin(s.lid.x); float3 qn = float3(n.x, ca * n.y - sa * n.z, sa * n.y + ca * n.z);
      if (m == 3 && qn.y < -.7 && q.y < .08) {
        float2 e = float2(q.x, q.z - 11.05); float edge = box2(float2(q.x, q.z - 10.55), float2(15.12, 10.46), 1.07);
        if (edge < 0) {
          base = .006; metal = 0; rough = .06;
          if (box2(e, float2(14.51, 9.43), .55) < 0 && max(box2(e - float2(0, 9.33), float2(1.75, .55), .17), -e.y) > 0) { float2 w = float2(e.x / 29.02 + .5, .5 - e.y / 18.86); em = pow(screen.sample(sm, w, level(bounce ? 5. : 0.)).rgb, 2.2) * (bounce ? s.lid.z : s.lid.y); }
          else if (length(e - float2(0, 9.12)) < .09) { base = float3(.03, .04, .10); rough = .04; }
        }
      } else if (m == 7) {
        base *= float3(.50, .68, 1);
        if (p.z > .5 && n.z > .7 && p.y > 14.9) {
          metal = 0; rough = .07; base = .006; float2 e = float2(p.x, p.y - 30.4);
          if (box2(e, float2(26.0, 14.62), .12) < 0) { float y = .5 - e.y / 29.24, v = y * .8654 + .1346 * smoothstep(.66, .93, y);	// Only the wallpaper is made lower, so that the icons stay round
            em = pow(screen.sample(sm, float2(e.x / 52. + .5, v), level(bounce ? 5. : 0.)).rgb, 2.2) * (bounce ? s.lid.z : s.lid.y); }
        }
      } else if (m == 8) { base *= float3(.50, .68, 1);
      } else if (m == 9) {	// Inside the ports it is dark
        bool all = s.n.z == 3, mini = all ? p.z > 3 : p.x < -3.7; float3 k = p - (mini ? (all ? SMALL : float3(-11, 0, 5)) : all ? BIG : float3(7, 0, -3)); float front = mini ? 6.35 : 9.85;
        if (k.z < front - .05 && k.z > front - .6 && abs(k.x) < front - 2.5 && abs(k.y - 2.3) < .32) { base = .012; metal = 0; }
      } else if (m == 2) {
        base = float3(.012, .0125, .014); metal = 0; rough = .48;
        if (n.y > .8) { float2 w = float2((p.x + SPAN / 2) / SPAN, (p.z - BACK) / (6 * PITCH)); float v = legend.sample(sm, w, level(0)).r;
          float2 c = float2(p.x + SPAN / 2 - 14 * U, p.z - BACK - PITCH / 2); if (abs(length(c) - .60) < .012) base = .05; base = mix(base, float3(.75), v); em = v * s.lid.w * float3(.8, .88, 1); }
      } else if (m == 4) { base = float3(.03); metal = 0; rough = .4; }
      else if (m == 6) { base = float3(.018, .02, .026); metal = 0; rough = s.more.x; }
      else if (m == 1) {
        if (p.y < .69 && p.y > .55 && abs(p.x) < 13.86 && p.z < 2.0 && p.z > -9.4) { base = float3(.014); metal = 0; rough = .6; em = s.lid.w * .035 * float3(.7, .8, 1); }
        else if (abs(p.x) > 14.9 && p.z < -4 && abs(n.x) < .5 && p.y > .15 && p.y < .6 && plain(p)) { base = .02; metal = 0; }
        else if (n.y > .9 && box2(p.xz - float2(0, 6.28), float2(6.1, 3.95), .42) < 0) rough = .27;
      }
      L += T * em;
      float3 f0 = mix(float3(.04), base, metal); float fr = pow(1 - max(dot(-d, n), 0.), 5.);
      float ps = metal > .5 ? 1. : clamp(.25 + .75 * fr, 0., 1.);
      if (R.f() < ps) {
        float al = rough * rough, u = R.f(), ph = 6.2831853 * R.f(), ct = sqrt((1 - u) / (1 + (al * al - 1) * u)), st = sqrt(max(0., 1 - ct * ct));
        float3 up = abs(n.y) < .9 ? float3(0, 1, 0) : float3(1, 0, 0), tx = normalize(cross(up, n)), ty = cross(n, tx), hh = normalize(tx * st * cos(ph) + ty * st * sin(ph) + n * ct);
        float3 nd = reflect(d, hh); float nl = dot(nd, n); if (nl <= 0) break;
        T *= (f0 + (1 - f0) * pow(1 - max(dot(-d, hh), 0.), 5.)) / ps * min(1., 1.15 * nl / (nl * (1 - al / 2) + al / 2)); d = nd;
      } else { T *= base / (1 - ps); d = around(n, float2(R.f(), R.f())); }
      o = world + n * .003;
      float mx = max(T.x, max(T.y, T.z)); if (mx < .01) break;
    }
    sum += min(L, 6.);
  }
  out.write(out.read(g) + float4(sum, float(s.n.y)), g);
}
"""

struct Shot { var eye = SIMD4<Float>(), at = SIMD4<Float>(), lens = SIMD4<Float>(), lid = SIMD4<Float>(), light = SIMD4<Float>(), more = SIMD4<Float>(), n = SIMD4<UInt32>() }
let a = CommandLine.arguments, W = Int(a[3])!, H = Int(a[4])!, samples = Int(a[5])!, t = a.count > 8 ? Float(a[8])! : 0
let blue = SIMD3<Float>(0.70, 0.76, 0.84), deg = Float.pi / 180
func mix(_ x: Float, _ y: Float, _ k: Float) -> Float { x + (y - x) * min(1, max(0, k)) }
func ease(_ k: Float) -> Float { let x = min(1, max(0, k)); return x * x * (3 - 2 * x) }
func shot(eye: SIMD3<Float>, at: SIMD3<Float>, fov: Float, blur: Float = 0, focus: Float? = nil, light: Float = 1, lid: Float, screen: Float = 1, spill: Float = 1, keys: Float = 0, top: Float = 1, left: Float = 1, right: Float = 1, front: Float = 0, floor: Float = 0, metal: SIMD3<Float> = blue, mac: UInt32 = 0) -> Shot {
  let far = focus ?? simd_length(at - eye)
  return Shot(eye: SIMD4(eye, 0), at: SIMD4(at, 0), lens: SIMD4(fov * deg, blur, far, light), lid: SIMD4(lid * deg, screen, spill, keys), light: SIMD4(top, left, right, front), more: SIMD4(floor, metal.x, metal.y, metal.z), n: SIMD4(0, 0, mac, 0))
}
let shots: [String: Shot] = [
  "hero": { let c = ease(t / 0.75), d = ease(t)
    return shot(eye: [0, mix(25, 6.2, d), mix(66, 71, d)], at: [0, mix(3.4, 1.2, d), 0], fov: 25, lid: mix(27, 0, c), screen: 1.5, spill: 7 * (1 - c * 0.6), top: 1.15, left: 0.7, right: 0.7, front: 0.25) }(),
  "keys": shot(eye: [-15, 11, 13], at: [-7.6, 0.8, -1.2], fov: 27, blur: 0.28, lid: 108, screen: 1, spill: 2.4, keys: 1.2, top: 0.55, left: 1.5, right: 0.8),
  "edge": shot(eye: [3, 3.2, 27], at: [0, 1.7, 9], fov: 34, blur: 0.12, lid: 7, screen: 2, spill: 14, top: 0.7, left: 0.5, right: 0.4),
  "turn": shot(eye: [-33, 21, 36], at: [1.5, 7.2, 0], fov: 31, lid: 108, screen: 1.05, spill: 1.6, keys: 0.6, top: 0.7, left: 1, right: 1, floor: 0.28),
  "corner": shot(eye: [-27, 7.5, 21], at: [-13.6, 0.7, 8.6], fov: 24, blur: 0.2, lid: 0, top: 0.8, left: 1.9, right: 0.6, front: 0.8),
  "pad": shot(eye: [9.5, 10, 23], at: [1.2, 1, 6], fov: 33, blur: 0.18, lid: 112, spill: 3, keys: 0.8, top: 0.45, left: 1.2, right: 0.6),
  "eye": shot(eye: [4.5, 19.5, 11], at: [0.4, 19.8, -16], fov: 21, blur: 0.22, focus: 27.6, lid: 108, screen: 1, spill: 1, top: 0.8, left: 0.8, right: 1.3),
  "night": shot(eye: [0, 17, 25], at: [0, 1.5, -1.8], fov: 40, blur: 0.12, lid: 112, screen: 0.8, spill: 0.9, keys: 2.4, top: 0.10, left: 0.25, right: 0.25),
  "desk": shot(eye: [0, 50, 40], at: [0, 6.6, -4.5], fov: 36, lid: 112, screen: 1.05, spill: 1.3, keys: 0.5, top: 0.6, left: 0.9, right: 0.9, floor: 0.34),
  "ports": shot(eye: [-34, 7.5, 6], at: [-13, 1.6, -4.6], fov: 27, blur: 0.2, lid: 60, screen: 1.4, spill: 5, keys: 0.6, top: 0.7, left: 1.6, right: 0.8, front: 0.4),
  "back": shot(eye: [31, 22, -47], at: [0, 8.2, -4], fov: 32, lid: 78, screen: 1.8, spill: 7, top: 1.1, left: 1.3, right: 1.3, front: 0.4),
  "front": shot(eye: [0, 13.5, 62], at: [0, 10.1, 0], fov: 25, lid: 98, screen: 1.0, spill: 1.6, keys: 0.5, top: 0.6, left: 1.1, right: 1.1, front: 0.15),
  "half": shot(eye: [7, 13.5, 50], at: [8.5, 9.9, 0], fov: 27, lid: 98, screen: 1.0, spill: 1.6, keys: 0.5, top: 0.6, left: 1.1, right: 1.1, front: 0.15),
  "all": shot(eye: [0, 27, 128], at: [1, 16.5, 0], fov: 29, lid: 108, screen: 1.0, spill: 1.6, keys: 0.5, top: 0.9, left: 1.2, right: 1.2, front: 0.5, floor: 0.30, mac: 3),
  "imac": shot(eye: [-38, 30, 78], at: [0, 23, 0], fov: 36, lid: 0, screen: 1.0, spill: 1.6, top: 0.9, left: 1.3, right: 1.1, front: 0.4, floor: 0.30, mac: 1),
  "small": shot(eye: [-16, 19, 50], at: [0, 3.8, 0], fov: 33, blur: 0.15, lid: 0, top: 1.0, left: 1.5, right: 1.2, front: 0.9, floor: 0.30, mac: 2),
  "button": shot(eye: [20, 9, 5], at: [11.2, 1.2, -6.6], fov: 29, blur: 0.22, lid: 108, spill: 2, keys: 1, top: 0.6, left: 0.8, right: 1.6),
]
guard var s = shots[a[1]] else { fatalError("no such picture") }
let gpu = MTLCreateSystemDefaultDevice()!, queue = gpu.makeCommandQueue()!
let options = MTLCompileOptions(); options.languageVersion = .version3_0
let pipe = try gpu.makeComputePipelineState(function: gpu.makeLibrary(source: shader, options: options).makeFunction(name: "trace")!)
let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba32Float, width: W, height: H, mipmapped: false); d.usage = [.shaderRead, .shaderWrite]; d.storageMode = .shared
let out = gpu.makeTexture(descriptor: d)!, loader = MTKTextureLoader(device: gpu)
let read: [MTKTextureLoader.Option: Any] = [.SRGB: false, .generateMipmaps: true, .allocateMipmaps: true]
let screen = try loader.newTexture(URL: URL(fileURLWithPath: a[6]), options: read), legend = try loader.newTexture(URL: URL(fileURLWithPath: a[7]), options: read)
let part = 8
for i in 0..<max(1, samples / part) {
  s.n = SIMD4(UInt32(i + 1), UInt32(part), s.n.z, 0)
  let c = queue.makeCommandBuffer()!, e = c.makeComputeCommandEncoder()!
  e.setComputePipelineState(pipe); e.setTexture(out, index: 0); e.setTexture(screen, index: 1); e.setTexture(legend, index: 2); e.setBytes(&s, length: MemoryLayout<Shot>.stride, index: 0)
  e.dispatchThreads(MTLSize(width: W, height: H, depth: 1), threadsPerThreadgroup: MTLSize(width: 8, height: 8, depth: 1)); e.endEncoding(); c.commit(); c.waitUntilCompleted()
  if let e = c.error { fatalError("\(e)") }
}
var f = [Float](repeating: 0, count: W * H * 4), b = [UInt8](repeating: 255, count: W * H * 4)
out.getBytes(&f, bytesPerRow: W * 16, from: MTLRegionMake2D(0, 0, W, H), mipmapLevel: 0)
for i in 0..<W * H { for k in 0..<3 {
  let x = f[i * 4 + k] / max(1, f[i * 4 + 3]) * s.lens.w, y = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14)
  b[i * 4 + k] = UInt8(min(255, max(0, powf(min(1, max(0, y)), 1 / 2.2) * 255 + Float.random(in: 0..<1) * (y > 0.0004 ? 1 : 0))))
} }
let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: W, pixelsHigh: H, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: W * 4, bitsPerPixel: 32)!
memcpy(rep.bitmapData!, b, b.count)
try rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: a[2]))
