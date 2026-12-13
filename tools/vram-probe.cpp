// vram-probe: measures how much video memory an EGL/GLES context costs this process, and how much of it comes back at each
// teardown step. It answers whether a lazily created GPU renderer can give its memory back while the shell keeps running.
//
// Build (on NixOS inside `nix-shell`):
//   c++ -std=c++20 -O1 tools/vram-probe.cpp -o build/vram-probe $(pkg-config --cflags --libs wayland-client wayland-egl egl glesv2)
// Run inside a Wayland session: build/vram-probe [cycles] [width] [height]
//
// Memory is read per process from `nvidia-smi -q -d PIDS` (NVIDIA only). The window surface has no role, so nothing is shown,
// but the driver still allocates its swapchain on the first swaps.

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>

namespace {

wl_compositor* compositor = nullptr;

void onGlobal(void*, wl_registry* registry, uint32_t name, const char* interface, uint32_t) {
    if (std::strcmp(interface, wl_compositor_interface.name) == 0)
        compositor = static_cast<wl_compositor*>(wl_registry_bind(registry, name, &wl_compositor_interface, 4));
}
void onGlobalRemove(void*, wl_registry*, uint32_t) {}
const wl_registry_listener registryListener = {onGlobal, onGlobalRemove};

// Used GPU memory of this process in MiB, or -1 when the process is not listed (it holds no GPU memory).
int usedMiB() {
    FILE* p = popen("nvidia-smi -q -d PIDS", "r");
    if (!p) return -2;
    const std::string want = std::to_string(getpid());
    char line[512];
    bool ours = false;
    int result = -1;
    while (std::fgets(line, sizeof line, p)) {
        const char* colon = std::strchr(line, ':');
        if (!colon) continue;
        std::string value = colon + 1;
        value.erase(0, value.find_first_not_of(' '));
        value.erase(value.find_last_not_of(" \n") + 1);
        if (std::strstr(line, "Process ID")) ours = value == want;
        else if (ours && std::strstr(line, "Used GPU Memory")) result = std::atoi(value.c_str());
    }
    pclose(p);
    return result;
}

void report(const char* step) {
    std::this_thread::sleep_for(std::chrono::milliseconds(700));  // let the driver settle before reading
    const int mib = usedMiB();
    if (mib >= 0) std::printf("  %-34s %5d MiB\n", step, mib);
    else std::printf("  %-34s     - (not listed)\n", step);
    std::fflush(stdout);
}

bool check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "vram-probe: %s failed (EGL 0x%x, GL 0x%x)\n", what, eglGetError(), glGetError());
    return ok;
}

bool cycle(wl_display* display, int width, int height) {
    auto getPlatformDisplay =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay egl = getPlatformDisplay ? getPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, nullptr)
                                        : eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(display));
    if (!check(egl != EGL_NO_DISPLAY && eglInitialize(egl, nullptr, nullptr), "eglInitialize")) return false;
    report("eglInitialize");

    const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    if (!check(eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(egl, configAttribs, &config, 1, &count) && count == 1,
               "eglChooseConfig")) return false;
    const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(egl, config, EGL_NO_CONTEXT, contextAttribs);
    if (!check(context != EGL_NO_CONTEXT && eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context),
               "eglCreateContext")) return false;
    report("context current (surfaceless)");

    wl_surface* surface = wl_compositor_create_surface(compositor);
    wl_egl_window* window = wl_egl_window_create(surface, width, height);
    EGLSurface eglSurface = eglCreateWindowSurface(egl, config, reinterpret_cast<EGLNativeWindowType>(window), nullptr);
    if (!check(eglSurface != EGL_NO_SURFACE && eglMakeCurrent(egl, eglSurface, eglSurface, context), "window surface"))
        return false;
    eglSwapInterval(egl, 0);  // a surface without a role never gets frame callbacks, so a vsynced swap would block forever
    for (int i = 0; i < 3; ++i) {
        glClearColor(0.2f, 0.3f, 0.4f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        eglSwapBuffers(egl, eglSurface);
        wl_display_roundtrip(display);
    }
    report("window surface + 3 swaps");

    // What a renderer keeps besides the swapchain: a glyph/shape atlas and an offscreen layer the size of a panel.
    GLuint textures[2], framebuffer;
    glGenTextures(2, textures);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2048, 2048);
    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glFinish();
    report("atlas 2048^2 + offscreen layer");

    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(2, textures);
    glFinish();
    report("GL objects deleted");

    eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
    eglDestroySurface(egl, eglSurface);
    wl_egl_window_destroy(window);
    wl_surface_destroy(surface);
    wl_display_roundtrip(display);
    report("window surface destroyed");

    eglMakeCurrent(egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(egl, context);
    report("context destroyed");

    eglTerminate(egl);
    eglReleaseThread();
    report("eglTerminate + eglReleaseThread");
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    const int cycles = argc > 1 ? std::atoi(argv[1]) : 3;
    const int width = argc > 2 ? std::atoi(argv[2]) : 1920;
    const int height = argc > 3 ? std::atoi(argv[3]) : 1080;

    wl_display* display = wl_display_connect(nullptr);
    if (!display) {
        std::fprintf(stderr, "vram-probe: no Wayland display\n");
        return 1;
    }
    wl_registry* registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registryListener, nullptr);
    wl_display_roundtrip(display);
    if (!compositor) {
        std::fprintf(stderr, "vram-probe: no wl_compositor\n");
        return 1;
    }

    std::printf("vram-probe: pid %d, %d cycles, surface %dx%d\n", getpid(), cycles, width, height);
    report("start (Wayland only)");
    for (int i = 1; i <= cycles; ++i) {
        std::printf("cycle %d\n", i);
        if (!cycle(display, width, height)) return 1;
    }
    std::printf("idle 5 s after the last cycle\n");
    std::this_thread::sleep_for(std::chrono::seconds(5));
    report("after idle");
    wl_display_disconnect(display);
    return 0;
}
