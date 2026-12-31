This is a Blood workspace (`workspace.blood`) with members `pkg/core` (hemora.core), `pkg/gpu` (hemora.gpu), `pkg/sdl` (hemora.sdl), and `examples/demo` (hemora.demo).
Run `blood guide` for syntax/laws, `blood guide std` for typed stdlib signatures, and `blood guide list` for all topics.
Run `blood check` and `blood test` after edits (both auto-sync disk).

## Hemora engine notes

- Build deps (Linux): Clang 19+, SDL3 (`libsdl3-dev`), wgpu-native v29 in `/usr/local/lib` (headers vendored in `pkg/gpu/vendor/include/webgpu/`). See `README.md` and `scripts/setup-linux.sh`.
- Commands: `blood check`, `blood test`, `blood build hemora.demo.main -o out/hemora_demo`, `./out/hemora_demo --headless`, `./out/hemora_demo --3d --headless`, `./out/hemora_demo --frames 120`, `./out/hemora_demo --3d --frames 120` (windowed modes need a display or `xvfb-run`).
- Package boundaries: `hemora.core` is pure Blood (no FFI; ECS, 2D, PNG, OBJ/mesh, 3D camera/light, synth); `hemora.script` is pure Blood and depends on core (`graph.blood`: Graph IR, Builder, JSON, step); `hemora.gpu` depends on core/math and owns wgpu FFI (`wgpu.blood`, `gpu.blood`, `wgpu_shim.c`); `hemora.sdl` owns SDL3 FFI (`sdl.blood`, `input.blood`, `audio.blood`, `sdl_shim.c`); `hemora.demo` wires them together (`--headless`, `--frames N`, `--3d`).
- Keep mirrored `@repr(C)` structs in sync with `pkg/gpu/vendor/include/webgpu/webgpu.h` (layout tests in `pkg/gpu/wgpu.blood`).
