// Shared WGSL helpers for Hemora shaders. Included with `#include "common.wgsl"`.
fn hemora_tint(base: vec4f, tint: vec4f) -> vec4f {
  return base * tint;
}
