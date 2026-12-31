// Minimal dlopen/dlsym bridge for native Blood hot-reload images. The engine's hot image
// exports `hemora_hot_step` and `hemora_hot_version`; the host passes the shared std.hot
// box handle to `hemora_hot_step` so runtime state survives image swaps.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t (*hemora_step_fn)(uint64_t, float);
typedef uint32_t (*hemora_version_fn)(void);

struct HemoraNativeImage {
    void *handle;
    hemora_step_fn step;
    hemora_version_fn version;
};

static char hemora_native_err[512];

const char *hemora_native_last_error(void) {
    return hemora_native_err;
}

int32_t hemora_native_last_error_copy(char *out, size_t cap) {
    if (out == NULL || cap == 0) return 0;
    size_t n = strlen(hemora_native_err);
    if (n >= cap) n = cap - 1;
    memcpy(out, hemora_native_err, n);
    out[n] = 0;
    return (int32_t)n;
}

uint64_t hemora_native_open(const char *path, size_t len) {
    if (path == NULL || len == 0 || len >= 4096) {
        snprintf(hemora_native_err, sizeof hemora_native_err, "invalid image path");
        return 0;
    }
    char buf[4096];
    memcpy(buf, path, len);
    buf[len] = 0;
    void *handle = dlopen(buf, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        const char *e = dlerror();
        snprintf(hemora_native_err, sizeof hemora_native_err, "%s", e ? e : "dlopen failed");
        return 0;
    }
    hemora_step_fn step = (hemora_step_fn)dlsym(handle, "hemora_hot_step");
    hemora_version_fn version = (hemora_version_fn)dlsym(handle, "hemora_hot_version");
    if (step == NULL || version == NULL) {
        snprintf(hemora_native_err, sizeof hemora_native_err, "image is missing hemora_hot_step/hemora_hot_version");
        dlclose(handle);
        return 0;
    }
    struct HemoraNativeImage *img = (struct HemoraNativeImage *)malloc(sizeof(struct HemoraNativeImage));
    if (img == NULL) {
        snprintf(hemora_native_err, sizeof hemora_native_err, "out of memory");
        dlclose(handle);
        return 0;
    }
    img->handle = handle;
    img->step = step;
    img->version = version;
    hemora_native_err[0] = 0;
    return (uint64_t)(uintptr_t)img;
}

void hemora_native_close(uint64_t raw) {
    if (raw == 0) return;
    struct HemoraNativeImage *img = (struct HemoraNativeImage *)(uintptr_t)raw;
    if (img->handle != NULL) dlclose(img->handle);
    free(img);
}

uint64_t hemora_native_step(uint64_t raw, uint64_t state, float dt) {
    if (raw == 0) return 0;
    struct HemoraNativeImage *img = (struct HemoraNativeImage *)(uintptr_t)raw;
    if (img->step == NULL) return 0;
    return img->step(state, dt);
}

uint32_t hemora_native_version(uint64_t raw) {
    if (raw == 0) return 0;
    struct HemoraNativeImage *img = (struct HemoraNativeImage *)(uintptr_t)raw;
    if (img->version == NULL) return 0;
    return img->version();
}
