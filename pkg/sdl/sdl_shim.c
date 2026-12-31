// Small SDL3 helpers that need C pointer access.
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

static char spike_text[128];
static int spike_text_len = 0;
static float spike_wheel_y = 0.0f;

const char* spike_sdl_last_error(void) {
    return SDL_GetError();
}

int spike_sdl_key_down(int scancode) {
    if (scancode < 0) return 0;
    const bool* keys = SDL_GetKeyboardState(NULL);
    if (keys == NULL) return 0;
    return keys[scancode] ? 1 : 0;
}

// Polls one event into `out` (a 128-byte SDL_Event mirror) and buffers any
// SDL_EVENT_TEXT_INPUT text so Blood can drain it with spike_sdl_text_take.
int spike_sdl_poll(SDL_Event* out) {
    SDL_Event ev;
    if (!SDL_PollEvent(&ev)) return 0;
    if (out != NULL) memcpy(out, &ev, sizeof(SDL_Event));
    if (ev.type == SDL_EVENT_TEXT_INPUT && ev.text.text != NULL) {
        size_t n = strlen(ev.text.text);
        for (size_t i = 0; i < n && spike_text_len < (int)sizeof(spike_text); i++) {
            spike_text[spike_text_len++] = ev.text.text[i];
        }
    }
    if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
        spike_wheel_y += ev.wheel.y;
    }
    return 1;
}

// Returns the accumulated vertical wheel delta since the last call (positive = up)
// and resets the accumulator.
float spike_sdl_wheel_take(void) {
    float v = spike_wheel_y;
    spike_wheel_y = 0.0f;
    return v;
}

int spike_sdl_text_take(char* out, int cap) {
    int n = spike_text_len < cap ? spike_text_len : cap;
    if (out != NULL && n > 0) memcpy(out, spike_text, (size_t)n);
    spike_text_len = 0;
    return n;
}

void spike_sdl_clipboard_set(const char* text, size_t len) {
    char buf[512];
    size_t n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
    if (text != NULL && n > 0) memcpy(buf, text, n);
    buf[n] = 0;
    SDL_SetClipboardText(buf);
}

int spike_sdl_clipboard_get(char* out, int cap) {
    char* text = SDL_GetClipboardText();
    if (text == NULL) return 0;
    int n = (int)strlen(text);
    if (n > cap) n = cap;
    if (out != NULL && n > 0) memcpy(out, text, (size_t)n);
    SDL_free(text);
    return n;
}
