// Private test client. Send the first fullscreen request before the first
// surface commit, as a media viewer can do when it creates a separate window.
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_output *output;
static struct xdg_wm_base *wm;
static int width, height, fullscreen, maximized, configured;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
    if (!strcmp(interface, "wl_compositor"))
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
    if (!strcmp(interface, "wl_shm"))
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    if (!strcmp(interface, "wl_output"))
        output = wl_registry_bind(registry, name, &wl_output_interface, 1);
    if (!strcmp(interface, "xdg_wm_base"))
        wm = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
}

static void removed(void *data, struct wl_registry *registry, uint32_t name) {}
static void ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
    xdg_wm_base_pong(base, serial);
}
static void ack(void *data, struct xdg_surface *surface, uint32_t serial) {
    xdg_surface_ack_configure(surface, serial);
    configured++;
}
static void configure(void *data, struct xdg_toplevel *top, int32_t w, int32_t h,
                      struct wl_array *states) {
    width = w;
    height = h;
    fullscreen = maximized = 0;
    uint32_t *state;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_FULLSCREEN)
            fullscreen = 1;
        if (*state == XDG_TOPLEVEL_STATE_MAXIMIZED)
            maximized = 1;
    }
}
static void closed(void *data, struct xdg_toplevel *top) { _exit(2); }

static void draw(struct wl_surface *surface) {
    int w = width ? width : 600, h = height ? height : 420;
    assert(w > 0 && h > 0 && w <= 4096 && h <= 4096);
    int size = w * h * 4;
    int fd = memfd_create("fullscreen-test", MFD_CLOEXEC);
    assert(fd >= 0 && ftruncate(fd, size) == 0);
    uint32_t *pixels = mmap(NULL, size, PROT_WRITE, MAP_SHARED, fd, 0);
    assert(pixels != MAP_FAILED);
    for (int i = 0; i < w * h; i++)
        pixels[i] = 0xffc040c0;
    munmap(pixels, size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    close(fd);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, 4*w, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, w, h);
    wl_surface_commit(surface);
    wl_buffer_destroy(buffer);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    alarm(25);
    struct wl_display *display = wl_display_connect(NULL);
    assert(display);
    struct wl_registry *registry = wl_display_get_registry(display);
    const struct wl_registry_listener globals = { .global = global, .global_remove = removed };
    wl_registry_add_listener(registry, &globals, NULL);
    assert(wl_display_roundtrip(display) >= 0);
    assert(compositor && output && shm && wm);
    const struct xdg_wm_base_listener wm_events = { .ping = ping };
    xdg_wm_base_add_listener(wm, &wm_events, NULL);
    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(wm, surface);
    const struct xdg_surface_listener xdg_events = { .configure = ack };
    xdg_surface_add_listener(xdg, &xdg_events, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xdg);
    const struct xdg_toplevel_listener top_events = { .configure = configure, .close = closed };
    xdg_toplevel_add_listener(top, &top_events, NULL);
    xdg_toplevel_set_app_id(top, "test.luma.video");
    xdg_toplevel_set_fullscreen(top, !strcmp(argv[1], "explicit") ? output : NULL);
    if (!strcmp(argv[1], "cancel"))
        xdg_toplevel_unset_fullscreen(top);
    wl_surface_commit(surface);
    do {
        assert(wl_display_roundtrip(display) >= 0 && configured);
        draw(surface);
        // Include any configure caused by first mapping or activation.
        assert(wl_display_roundtrip(display) >= 0);
        printf("%d %d %d %d\n", width, height, fullscreen, maximized);
        fflush(stdout);
        int cmd = getchar();
        if (cmd == 'u')
            xdg_toplevel_unset_fullscreen(top);
        else if (cmd == 'm')
            xdg_toplevel_set_maximized(top);
        else if (cmd == 'n')
            xdg_toplevel_unset_maximized(top);
        else if (cmd == 'r')
            continue;  // Dispatch a compositor-driven resize without requesting a new state.
        else if (cmd == 'f')
            xdg_toplevel_set_fullscreen(top, NULL);
        else
            break;
    } while (1);
    xdg_toplevel_destroy(top);
    xdg_surface_destroy(xdg);
    wl_surface_destroy(surface);
    wl_display_roundtrip(display);
    wl_display_disconnect(display);
    return 0;
}
