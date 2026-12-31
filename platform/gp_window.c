#include "gp_window.h"

#include <SDL.h>

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;

int gp_window_open(void)
{
    int full = SDL_getenv("GRIDCORE_FULLSCREEN") != NULL;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return -1;
    }
    g_window = SDL_CreateWindow("gridcore", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 480,
                                full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    g_renderer = g_window ? SDL_CreateRenderer(g_window, -1, 0) : NULL;
    g_texture = g_renderer ? SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, 640, 480)
                           : NULL;
    if (!g_texture) {
        SDL_Log("SDL2 setup: %s", SDL_GetError());
        return -1;
    }
    if (full) {
        SDL_ShowCursor(SDL_DISABLE);
        SDL_RenderSetLogicalSize(g_renderer, 640, 480); /* a larger screen: borders, the picture's proportions stay */
        int w = 0, h = 0;
        SDL_RendererInfo info = { 0 };
        SDL_GetRendererOutputSize(g_renderer, &w, &h);
        SDL_GetRendererInfo(g_renderer, &info);
        SDL_Log("screen: %d x %d, %s, %s", w, h, SDL_GetCurrentVideoDriver(), info.name ? info.name : "?");
    }
    return 0;
}

void gp_window_show(void)
{
    if (!g_texture)
        return;
    SDL_RenderClear(g_renderer); /* the borders of a larger screen */
    SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
    SDL_RenderPresent(g_renderer);
}

void gp_window_update(const uint16_t *px, int width, const PrRect *rects, int n)
{
    for (int k = 0; k < n; k++) {
        SDL_Rect r = { rects[k].x, rects[k].y, rects[k].w, rects[k].h };
        SDL_UpdateTexture(g_texture, &r, px + (size_t)r.y * width + r.x, width * (int)sizeof(uint16_t));
    }
    gp_window_show();
}

void gp_window_close(void)
{
    if (g_texture) SDL_DestroyTexture(g_texture);
    if (g_renderer) SDL_DestroyRenderer(g_renderer);
    if (g_window) SDL_DestroyWindow(g_window);
    g_texture = NULL, g_renderer = NULL, g_window = NULL;
}
