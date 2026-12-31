#include "common.wgsl"

struct Scene {
  view_proj: mat4x4f,
  model: mat4x4f,
  light_dir: vec4f,
  light_color: vec4f,
  ambient: vec4f,
  tint: vec4f,
  params: vec4f,
};
@group(0) @binding(0) var<uniform> scene: Scene;
@group(1) @binding(0) var base_tex: texture_2d<f32>;
@group(1) @binding(1) var normal_tex: texture_2d<f32>;
@group(1) @binding(2) var mat_sampler: sampler;

struct VsIn {
  @location(0) pos: vec3f,
  @location(1) normal: vec3f,
  @location(2) uv: vec2f,
};

struct VsOut {
  @builtin(position) pos: vec4f,
  @location(0) normal: vec3f,
  @location(1) uv: vec2f,
  @location(2) world_pos: vec3f,
};

@vertex
fn vs_main(in: VsIn) -> VsOut {
  var out: VsOut;
  let world = scene.model * vec4f(in.pos, 1.0);
  out.pos = scene.view_proj * world;
  out.normal = (scene.model * vec4f(in.normal, 0.0)).xyz;
  out.uv = in.uv;
  out.world_pos = world.xyz;
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4f {
  let base = hemora_tint(textureSample(base_tex, mat_sampler, in.uv), vec4f(scene.tint.rgb, 1.0));
  let n = normalize(in.normal);

  // Cotangent frame from derivatives: T follows +u, B follows +v (image down).
  // WebGPU's dpdy points down the framebuffer, which flips both axes relative
  // to the usual GL-style frame, so negate T and B to get T = +u, B = +v.
  let dp1 = dpdx(in.world_pos);
  let dp2 = dpdy(in.world_pos);
  let duv1 = dpdx(in.uv);
  let duv2 = dpdy(in.uv);
  let dp2perp = cross(dp2, n);
  let dp1perp = cross(n, dp1);
  let t_raw = dp2perp * duv1.x + dp1perp * duv2.x;
  let b_raw = dp2perp * duv1.y + dp1perp * duv2.y;
  let invmax = inverseSqrt(max(max(dot(t_raw, t_raw), dot(b_raw, b_raw)), 1e-7));
  let t = -t_raw * invmax;
  let b = -b_raw * invmax;

  // glTF normal maps use +Y up; B points down the image, so negate Y.
  let nm = textureSample(normal_tex, mat_sampler, in.uv).xyz * 2.0 - 1.0;
  let nxy = nm.xy * scene.params.x;
  let nt = normalize(t * nxy.x - b * nxy.y + n * nm.z);

  let l = normalize(-scene.light_dir.xyz);
  let ndl = max(dot(nt, l), 0.0);
  let lit = scene.ambient.rgb + scene.light_color.rgb * scene.light_color.a * ndl;
  return vec4f(base.rgb * lit, 1.0);
}
