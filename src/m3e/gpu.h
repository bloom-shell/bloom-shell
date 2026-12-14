// The GPU backend of m3e::Canvas: OpenGL ES 3 on an EGL device display, frames handed to the compositor as dmabufs.
//
// The driver never touches the shell's Wayland connection: the EGL display is made on the graphics card itself (EGL_EXT_platform_device),
// not on the wl_display, and each frame is rendered into a texture of ours that is exported as a dmabuf (EGL_MESA_image_dma_buf_export)
// and attached through zwp_linux_dmabuf_v1 by this code. An EGL window surface would not do: NVIDIA's EGL makes Wayland roundtrips
// inside eglSwapBuffers, and the shell draws between wl_display_prepare_read and wl_display_read_events (src/main.cpp), so such a
// roundtrip waits on the main thread itself forever.
//
// Each surface's buffers, layers and upload texture exist while that surface does (m3e::Target::release). The shared context
// and the driver's pool stay warm while the GPU renderer is selected; the last surface drops the shared picture and text textures.
//
// The picture aims at CairoCanvas's: rounded rectangles get analytic coverage (pixel centres against the exact outline, which is what
// cairo's scan converter approximates), colours are premultiplied and blended in the same non-linear space as cairo. Drawing that goes
// through cairo() is rasterized by cairo into a frame-sized CPU layer and composited at its place in the paint order. Every texture
// here keeps row 0 at the top of the picture, like cairo and like the buffers the compositor reads.
#pragma once

#include "../cairoutil.h"
#include "canvas.h"
#include "linux-dmabuf-v1-client-protocol.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <unordered_map>
#include <cstring>
#include <unistd.h>
#include <vector>

namespace m3e::gpu {

constexpr const char* kVertex = R"(#version 300 es
uniform vec4 bounds;   // the quad to cover, in device pixels (x, y, w, h), y down
uniform vec2 target;   // the size of what is drawn into, in device pixels
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1));
    vec2 p = bounds.xy + corner * bounds.zw;
    gl_Position = vec4(p / target * 2.0 - 1.0, 0.0, 1.0);  // (row 0 of the target is the top of the picture)
}
)";

constexpr const char* kFragment = R"(#version 300 es
precision highp float;
uniform vec2 target;
uniform int mode;          // 0 rounded rectangle, 1 layer, 2 cairo upload, 3 tinted mask, 4 picture, 5 linear gradient, 6 arc
                           // (mode 6: rect = centre, radius, half the width; radii = the middle's direction, sin and cos of half the sweep)
uniform vec4 rect;         // modes 0, 3, 4, 5: the rectangle (x, y, w, h), device pixels, y down
uniform vec4 radii;        // mode 0: its corner radii (top-left, top-right, bottom-right, bottom-left), device pixels, clamped
uniform float ring;        // mode 0: 0 fills it, else the width of its outline (centred on the edge), device pixels
uniform vec4 color;        // modes 0, 3: premultiplied colour; mode 5: the colour (rgb)
uniform sampler2D picture; // modes 1, 2, 3, 4
uniform int channel;       // modes 3, 4: 0 the red channel (A8), 1 alpha (ARGB32), 2 opaque (RGB24)
uniform float alpha;       // modes 1, 2, 4
uniform vec4 ramp;         // mode 5: the line from (x, y) to (z, w), device pixels
uniform vec2 rampAlpha;    // mode 5: the opacity at its start and at its end
uniform vec3 move;         // mode 1: the layer's scale and offset (frame = layer * scale + offset), device pixels
uniform vec4 layerRect;    // mode 1: the part of the layer that was cleared for this use (outside it is stale)
uniform int clipCount;      // the clips in force (the innermost kMaxClips of them), each a rounded rectangle
uniform vec4 clipRects[4];
uniform vec4 clipRadii[4];
out vec4 pixel;

float cornerOf(vec2 p, vec4 r, vec4 k) {
    vec2 c = r.xy + r.zw * 0.5;
    return p.x < c.x ? (p.y < c.y ? k.x : k.w) : (p.y < c.y ? k.y : k.z);
}
// Signed distance from `p` to the outline of a rounded rectangle (negative inside).
float roundedBox(vec2 p, vec4 r, vec4 k) {
    float rad = cornerOf(p, r, k);
    vec2 halfSize = r.zw * 0.5;
    vec2 q = abs(p - (r.xy + halfSize)) - halfSize + rad;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - rad;
}
// Signed distance from `p` to an arc stroke (iq's sdArc, turned so the arc's middle points along +y).
float arcDistance(vec2 p, vec4 a, vec4 d) {
    vec2 q = p - a.xy;
    q = vec2(abs(q.x * d.y - q.y * d.x), dot(q, d.xy));
    vec2 sc = d.zw;
    return ((sc.y * q.x > sc.x * q.y) ? length(q - sc * a.z) : abs(length(q) - a.z)) - a.w;
}
float coverage(vec2 p, vec4 r, vec4 k) { return clamp(0.5 - roundedBox(p, r, k), 0.0, 1.0); }

void main() {
    vec2 p = gl_FragCoord.xy;  // pixel centre, y down
    float clip = 1.0;
    for (int i = 0; i < clipCount; ++i) clip *= coverage(p, clipRects[i], clipRadii[i]);
    if (mode == 0) {
        float cov = ring > 0.0 ? clamp(min(ring, ring * 0.5 - abs(roundedBox(p, rect, radii)) + 0.5), 0.0, 1.0) : coverage(p, rect, radii);
        pixel = color * (cov * clip);
    } else if (mode == 1) {
        vec2 q = (p - move.yz) / move.x;
        bool inside = all(greaterThanEqual(q, layerRect.xy)) && all(lessThan(q, layerRect.xy + layerRect.zw));
        pixel = inside ? texture(picture, q / target) * (alpha * clip) : vec4(0.0);
    } else if (mode == 2) {
        pixel = texture(picture, p / target).bgra * (alpha * clip);
    } else if (mode == 3) {
        vec4 t = texture(picture, (p - rect.xy) / rect.zw);
        pixel = color * ((channel == 0 ? t.r : t.a) * clip);
    } else if (mode == 4) {
        vec4 t = texture(picture, (p - rect.xy) / rect.zw).bgra;
        if (channel == 2) t.a = 1.0;
        pixel = t * (alpha * clip);
    } else if (mode == 6) {
        pixel = color * (clamp(0.5 - arcDistance(p, rect, radii), 0.0, 1.0) * clip);
    } else {
        vec2 dir = ramp.zw - ramp.xy;
        float a = mix(rampAlpha.x, rampAlpha.y, clamp(dot(p - ramp.xy, dir) / max(dot(dir, dir), 1e-6), 0.0, 1.0));
        pixel = vec4(color.rgb, 1.0) * (a * coverage(p, rect, vec4(0.0)) * clip);
    }
}
)";

// The compositor's dmabuf global (bound by the shell's registry hook, bloomRegistryGlobal). Without it the GPU path is off.
inline zwp_linux_dmabuf_v1*& dmabuf() {
    static zwp_linux_dmabuf_v1* d = nullptr;
    return d;
}

// Binds the compositor's dmabuf global when the registry announces it (called from the shell's registry hook).
inline void registryGlobal(wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
    if (std::strcmp(interface, zwp_linux_dmabuf_v1_interface.name) == 0 && version >= 3)
        dmabuf() = static_cast<zwp_linux_dmabuf_v1*>(wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, 3));
}

// The process-wide part: display, context, program. Alive while `users` > 0.
struct Device {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0, vao = 0;
    GLint uBounds = -1, uTarget = -1, uMode = -1, uRect = -1, uRadii = -1, uColor = -1, uPicture = -1, uChannel = -1, uAlpha = -1,
          uRamp = -1, uClipCount = -1, uClipRects = -1, uClipRadii = -1, uMove = -1, uLayerRect = -1, uRing = -1, uRampAlpha = -1;
    PFNEGLCREATEIMAGEKHRPROC createImage = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroyImage = nullptr;
    PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC exportQuery = nullptr;
    PFNEGLEXPORTDMABUFIMAGEMESAPROC exportImage = nullptr;
    // Textures of cairo surfaces (pictures, icon masks), each dropped when its surface is destroyed (see pictureTexture), and of
    // rasterized texts, dropped when unused for a while.
    struct Texture {
        GLuint id = 0;
        int w = 0, h = 0;
        int channel = 1;
        bool mipmaps = false;
        int ox = 0, oy = 0;  // texts: the mask's top-left from the text's anchor, device pixels
        uint64_t used = 0;
    };
    std::unordered_map<cairo_surface_t*, Texture> pictures;
    std::unordered_map<std::string, Texture> texts;
    std::vector<GLuint> dead;  // textures of destroyed surfaces, deleted at the next frame
    uint64_t frame = 0;
    int users = 0;
    bool failed = false;  // once the GPU path failed, the surfaces stay on the CPU for the rest of the session
    // The device is made on a thread of its own (it takes 30-200 ms, mostly the driver), the surfaces drawing on the CPU meanwhile.
    enum State { kNone, kStarting, kReady, kFailed };
    std::atomic<int> state{kNone};
    bool bound = false;  // the context has been current on the main thread (the first time costs NVIDIA ~25 ms)
};

inline Device& device() {
    static Device d;
    return d;
}

inline cairo_user_data_key_t kTextureKey;
inline void onSurfaceGone(void* data) {
    Device& d = device();
    if (auto it = d.pictures.find(static_cast<cairo_surface_t*>(data)); it != d.pictures.end()) {
        d.dead.push_back(it->second.id);
        d.pictures.erase(it);
    }
}

// Drops every texture (the context is current) and forgets the surfaces they belonged to.
inline void dropTextures() {
    Device& d = device();
    std::unordered_map<cairo_surface_t*, Device::Texture> pictures;
    pictures.swap(d.pictures);
    for (auto& [surface, t] : pictures) {
        glDeleteTextures(1, &t.id);
        cairo_surface_set_user_data(surface, &kTextureKey, nullptr, nullptr);  // (runs onSurfaceGone, which finds nothing now)
    }
    for (auto& [key, t] : d.texts) glDeleteTextures(1, &t.id);
    d.texts.clear();
    if (!d.dead.empty()) glDeleteTextures(GLsizei(d.dead.size()), d.dead.data());
    d.dead.clear();
}

// Deletes the textures of destroyed surfaces and the texts not drawn for a while (the context is current).
inline void collectTextures() {
    Device& d = device();
    ++d.frame;
    if (!d.dead.empty()) glDeleteTextures(GLsizei(d.dead.size()), d.dead.data());
    d.dead.clear();
    if (d.frame % 64) return;
    for (auto it = d.texts.begin(); it != d.texts.end();) {
        if (d.frame - it->second.used > 240) {
            glDeleteTextures(1, &it->second.id);
            it = d.texts.erase(it);
        } else {
            ++it;
        }
    }
}

// Uploads the pixels of a cairo image surface (A8, RGB24, ARGB32) into a new texture.
inline Device::Texture upload(cairo_surface_t* s, bool mipmaps) {
    Device::Texture t;
    cairo_surface_flush(s);
    const cairo_format_t format = cairo_image_surface_get_format(s);
    t.w = cairo_image_surface_get_width(s), t.h = cairo_image_surface_get_height(s);
    t.channel = format == CAIRO_FORMAT_A8 ? 0 : format == CAIRO_FORMAT_RGB24 ? 2 : 1;
    t.mipmaps = mipmaps;
    if (t.w <= 0 || t.h <= 0 || (format != CAIRO_FORMAT_A8 && format != CAIRO_FORMAT_RGB24 && format != CAIRO_FORMAT_ARGB32)) return t;
    int levels = 1;
    if (mipmaps)
        for (int n = std::max(t.w, t.h); n > 1; n /= 2) ++levels;
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    const bool a8 = t.channel == 0;
    glTexStorage2D(GL_TEXTURE_2D, levels, a8 ? GL_R8 : GL_RGBA8, t.w, t.h);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, cairo_image_surface_get_stride(s) / (a8 ? 1 : 4));
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, t.w, t.h, a8 ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(s));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (levels > 1) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

// The texture of a cairo surface, uploaded at its first use and kept until the surface is destroyed. `mipmaps`: for pictures drawn
// smaller than they are (masks are drawn at their size).
inline Device::Texture* pictureTexture(cairo_surface_t* s, bool mipmaps) {
    Device& d = device();
    if (auto it = d.pictures.find(s); it != d.pictures.end()) return &it->second;
    Device::Texture t = upload(s, mipmaps && cairo_image_surface_get_format(s) != CAIRO_FORMAT_A8);
    if (!t.id) return nullptr;
    if (cairo_surface_set_user_data(s, &kTextureKey, s, onSurfaceGone) != CAIRO_STATUS_SUCCESS) {
        glDeleteTextures(1, &t.id);
        return nullptr;
    }
    return &(d.pictures[s] = t);
}

// Destroys the context and terminates the display: the driver gives back what it held for this process.
inline void teardown() {
    Device& d = device();
    if (d.display == EGL_NO_DISPLAY) return;
    if (d.context != EGL_NO_CONTEXT && eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, d.context)) {
        dropTextures();
        if (d.program) glDeleteProgram(d.program);
        if (d.vao) glDeleteVertexArrays(1, &d.vao);
    }
    eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (d.context != EGL_NO_CONTEXT) eglDestroyContext(d.display, d.context);
    eglTerminate(d.display);
    eglReleaseThread();
    d.display = EGL_NO_DISPLAY;
    d.context = EGL_NO_CONTEXT;
    d.program = d.vao = 0;
    d.bound = false;
    d.state = Device::kNone;
}

// Turns the GPU path off for the session and gives back what it took.
inline bool fail(const char* what) {
    std::fprintf(stderr, "bloom: GPU rendering off, %s failed (EGL 0x%x)\n", what, eglGetError());
    Device& d = device();
    d.failed = true;
    if (d.users == 0) teardown();
    return false;
}

inline GLuint compile(GLenum kind, const char* source) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &source, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "bloom: shader: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

inline bool hasExtension(const char* list, const char* name) {
    if (!list) return false;
    const size_t n = std::strlen(name);
    for (const char* p = list; (p = std::strstr(p, name)); p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0')) return true;
    return false;
}

// The display of the first hardware graphics card that can export its textures as dmabufs (not Mesa's software device).
inline EGLDisplay openDisplay() {
    auto queryDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(eglGetProcAddress("eglQueryDevicesEXT"));
    auto queryDeviceString = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(eglGetProcAddress("eglQueryDeviceStringEXT"));
    if (!queryDevices || !queryDeviceString) return EGL_NO_DISPLAY;
    EGLDeviceEXT devices[16];
    EGLint count = 0;
    if (!queryDevices(16, devices, &count)) return EGL_NO_DISPLAY;
    for (EGLint i = 0; i < count; ++i) {
        if (hasExtension(queryDeviceString(devices[i], EGL_EXTENSIONS), "EGL_MESA_device_software")) continue;
        EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_DEVICE_EXT, devices[i], nullptr);
        if (d == EGL_NO_DISPLAY || !eglInitialize(d, nullptr, nullptr)) continue;
        const char* ext = eglQueryString(d, EGL_EXTENSIONS);
        if (hasExtension(ext, "EGL_MESA_image_dma_buf_export") && hasExtension(ext, "EGL_KHR_gl_texture_2D_image") &&
            hasExtension(ext, "EGL_KHR_surfaceless_context"))
            return d;
        eglTerminate(d);
    }
    return EGL_NO_DISPLAY;
}

// Makes the device (on the device's own thread): display, context, program. On success the context is current on no thread.
inline bool initFail(const char* what) {
    std::fprintf(stderr, "bloom: GPU rendering off, %s failed (EGL 0x%x)\n", what, eglGetError());
    teardown();
    return false;
}
inline bool initDevice() {
    Device& d = device();
    d.display = openDisplay();
    if (d.display == EGL_NO_DISPLAY) return initFail("finding a graphics card with dmabuf export");
    d.createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    d.destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    d.exportQuery = reinterpret_cast<PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC>(eglGetProcAddress("eglExportDMABUFImageQueryMESA"));
    d.exportImage = reinterpret_cast<PFNEGLEXPORTDMABUFIMAGEMESAPROC>(eglGetProcAddress("eglExportDMABUFImageMESA"));
    if (!d.createImage || !d.destroyImage || !d.exportQuery || !d.exportImage) return initFail("loading the dmabuf export functions");
    const EGLint contextAttribs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return initFail("eglBindAPI");
    EGLConfig config = EGL_NO_CONFIG_KHR;  // (no surfaces: any config does, none at all where EGL_KHR_no_config_context is there)
    if (!hasExtension(eglQueryString(d.display, EGL_EXTENSIONS), "EGL_KHR_no_config_context")) {
        const EGLint configAttribs[] = {EGL_SURFACE_TYPE, EGL_DONT_CARE, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
        EGLint count = 0;
        if (!eglChooseConfig(d.display, configAttribs, &config, 1, &count) || count != 1) return initFail("eglChooseConfig");
    }
    d.context = eglCreateContext(d.display, config, EGL_NO_CONTEXT, contextAttribs);
    if (d.context == EGL_NO_CONTEXT) return initFail("eglCreateContext");
    if (!eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, d.context)) return initFail("eglMakeCurrent");
    GLuint vs = compile(GL_VERTEX_SHADER, kVertex), fs = compile(GL_FRAGMENT_SHADER, kFragment);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return initFail("compiling the shaders");
    }
    d.program = glCreateProgram();
    glAttachShader(d.program, vs);
    glAttachShader(d.program, fs);
    glLinkProgram(d.program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(d.program, GL_LINK_STATUS, &linked);
    if (!linked) return initFail("linking the shaders");
    glGenVertexArrays(1, &d.vao);
    auto at = [&](const char* n) { return glGetUniformLocation(d.program, n); };
    d.uBounds = at("bounds"), d.uTarget = at("target"), d.uMode = at("mode"), d.uRect = at("rect"), d.uRadii = at("radii");
    d.uColor = at("color"), d.uPicture = at("picture"), d.uChannel = at("channel"), d.uAlpha = at("alpha"), d.uRamp = at("ramp");
    d.uClipCount = at("clipCount"), d.uClipRects = at("clipRects"), d.uClipRadii = at("clipRadii");
    d.uMove = at("move"), d.uLayerRect = at("layerRect"), d.uRing = at("ring"), d.uRampAlpha = at("rampAlpha");
    eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglReleaseThread();
    return true;
}

// A first draw in every mode and every way upload() fills a texture, on the thread that will draw (the driver finishes building
// programs and upload paths when they are first used, per thread: ~100 ms on NVIDIA that would otherwise land on a panel's first frame).
inline void warmUp() {
    Device& d = device();
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glViewport(0, 0, 4, 4);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(d.program);
    glBindVertexArray(d.vao);
    glUniform2f(d.uTarget, 4, 4);
    glUniform4f(d.uBounds, 0, 0, 4, 4);
    glUniform4f(d.uRect, 0, 0, 4, 4);
    glUniform1i(d.uClipCount, 1);
    const GLfloat clip[4] = {0, 0, 4, 4}, none[4] = {0, 0, 0, 0};
    glUniform4fv(d.uClipRects, 1, clip);
    glUniform4fv(d.uClipRadii, 1, none);
    for (int mode = 0; mode <= 5; ++mode) {
        glUniform1i(d.uMode, mode);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    // And every way upload() fills a texture (each costs tens of ms the first time): A8 and ARGB32 from cairo, mipmaps.
    for (cairo_format_t format : {CAIRO_FORMAT_A8, CAIRO_FORMAT_ARGB32}) {
        for (bool mipmaps : {false, true}) {
            cairo_surface_t* sample = cairo_image_surface_create(format, 8, 8);
            Device::Texture t = upload(sample, mipmaps);
            cairo_surface_destroy(sample);
            if (t.id) {
                glBindTexture(GL_TEXTURE_2D, t.id);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
                glUniform1i(d.uMode, 4);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glDeleteTextures(1, &t.id);
            }
        }
    }
    glFinish();
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// Moves the device on: starts making it, and once it is made binds the context to this (the main) thread. true when it is ready here.
inline bool advance() {
    Device& d = device();
    if (d.failed || !dmabuf()) return false;
    switch (d.state.load()) {
    case Device::kNone:
        d.state = Device::kStarting;
        std::thread([] {
            const bool ok = initDevice();
            device().state = ok ? Device::kReady : Device::kFailed;
        }).detach();
        return false;
    case Device::kStarting:
        return false;
    case Device::kFailed:
        d.failed = true;
        return false;
    default:
        break;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API) || !eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, d.context)) return fail("eglMakeCurrent");
    if (!d.bound) warmUp();
    d.bound = true;
    return true;
}

// Takes a user of the device. Until it is ready (made, and bound here) the call gives false and the surface draws on the CPU; then
// the context is current on this thread and the call gives true.
inline bool acquire() {
    if (!advance()) return false;
    ++device().users;
    return true;
}

// The shell's idle hook (every turn of its loop). With the GPU renderer chosen, the device is made and bound ahead of the first surface
// and kept between surfaces: what stays is the context, about 2 MiB of video memory, and binding a new context to the main thread would
// cost a visible ~25 ms at a panel's first frame. Without it the device goes as soon as no surface uses it.
inline void keepWarm(bool wanted) {
    Device& d = device();
    if (d.failed) return;
    if (!wanted) {
        if (d.users == 0 && d.state == Device::kReady) teardown();
        return;
    }
    if (d.users == 0 && (d.state != Device::kReady || !d.bound)) advance();
}

// Gives a user back. When the last one goes, so does the video memory the surfaces used (the textures of pictures and texts; each
// surface frees its own buffers and layers); the context stays for keepWarm, which ends it when the GPU renderer is not wanted.
inline void releaseDevice() {
    Device& d = device();
    if (d.users <= 0 || --d.users > 0) return;
    if (eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, d.context)) {
        dropTextures();
        glFinish();  // (deletions take effect once the GPU is done with the objects)
    }
}

// A frame-sized offscreen colour buffer: a group (pushLayer) draws into one.
struct Layer {
    GLuint fbo = 0, texture = 0;
    int w = 0, h = 0;
    int cx = 0, cy = 0, cw = 0, ch = 0;  // the part cleared at pushLayer (the scissor of the clips then, a little wider), device pixels
};

// A texture the compositor shows: exported as a dmabuf, wrapped in a wl_buffer once the compositor accepted it.
struct ScreenBuffer {
    GLuint texture = 0, fbo = 0;
    EGLImageKHR image = EGL_NO_IMAGE_KHR;
    zwp_linux_buffer_params_v1* params = nullptr;  // while the compositor has not answered yet
    wl_buffer* buffer = nullptr;
    int w = 0, h = 0;
    bool busy = false;    // attached and not released by the compositor yet
    bool failed = false;  // the compositor refused it
};

class GlCanvas final : public Canvas {
public:
    using Canvas::popLayer;
    using Canvas::pushClip;
    static constexpr size_t kMaxClips = 4;  // (the size of the shader's clip arrays)

    GlCanvas() = default;
    GlCanvas(const GlCanvas&) = delete;
    GlCanvas& operator=(const GlCanvas&) = delete;
    ~GlCanvas() { detach(); }

    // Reserve only the buffers an opening animation will use, after its surface has been configured.
    bool prepareFrames(int pw, int ph) {
        if (!makeCurrent()) return false;
        pruneBuffers(pw, ph);
        size_t matching = 0, accepted = 0;
        bool available = false;
        for (const ScreenBuffer* b : buffers_) {
            if (b->w != pw || b->h != ph || b->failed) continue;
            ++matching;
            if (b->buffer) {
                ++accepted;
                available = available || !b->busy;
            }
        }
        while (matching < 2 && buffers_.size() < 4 && !device().failed) {
            ScreenBuffer* b = makeBuffer(pw, ph);
            if (!b) break;
            buffers_.push_back(b);
            ++matching;
        }
        return accepted >= 2 && available;
    }

    // Makes the GPU state ready for a frame of pw x ph and starts it. false when this frame cannot be drawn on the GPU (no device, or
    // no buffer the compositor has accepted and released yet): it goes to the CPU then, which the surface may mix freely.
    bool beginFrame(int pw, int ph, double scale) {
        if (!makeCurrent()) return false;
        current_ = freeBuffer(pw, ph);
        if (!current_) return false;
        pw_ = pw, ph_ = ph, scale_ = scale;
        clips_.clear();
        depth_ = 0;
        Device& d = device();
        collectTextures();
        glBindFramebuffer(GL_FRAMEBUFFER, current_->fbo);
        glViewport(0, 0, pw, ph);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(d.program);
        glBindVertexArray(d.vao);
        glUniform2f(d.uTarget, float(pw), float(ph));
        glUniform1i(d.uPicture, 0);
        glUniform1i(d.uClipCount, 0);
        return true;
    }

    // Ends the frame and shows it on `surface`: waits for the GPU to finish it (the buffer carries no fence), then attaches and commits.
    bool present(wl_surface* surface, wp_viewport* viewport, int lw, int lh) {
        if (!current_) return false;
        flushEscape();
        while (depth_ > 0) popLayer(1);
        glFinish();
        ScreenBuffer* b = current_;
        current_ = nullptr;
        b->busy = true;
        wl_surface_attach(surface, b->buffer, 0, 0);
        wl_surface_damage_buffer(surface, 0, 0, b->w, b->h);
        if (viewport) wp_viewport_set_destination(viewport, lw, lh);
        wl_surface_commit(surface);
        return true;
    }

    // Gives everything back (before the surface goes, or when it moves to the CPU).
    void detach() {
        if (!attached_) return;
        Device& d = device();
        const bool current = eglMakeCurrent(d.display, EGL_NO_SURFACE, EGL_NO_SURFACE, d.context);
        for (ScreenBuffer* b : buffers_) destroyBuffer(b, current);
        buffers_.clear();
        if (current) {
            for (Layer& l : layers_) deleteLayer(l);
            if (upload_) glDeleteTextures(1, &upload_);
        }
        layers_.clear();
        upload_ = 0;
        uploadW_ = uploadH_ = 0;
        current_ = nullptr;
        dropEscape();
        attached_ = false;
        releaseDevice();
    }

    void clear() override {
        flushEscape();
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    void fill(const Box& b, const Corners& k, const Rgb& c, double alpha) override {
        if (alpha <= 0 || b.w <= 0 || b.h <= 0) return;
        flushEscape();
        Device& d = device();
        const float a = float(std::min(alpha, 1.0));
        setRect(d.uRect, b);
        setRadii(d.uRadii, b, k);
        glUniform1i(d.uMode, 0);
        glUniform1f(d.uRing, 0);
        glUniform4f(d.uColor, float(c.r) * a, float(c.g) * a, float(c.b) * a, a);
        quad(b.x * scale_ - 1, b.y * scale_ - 1, b.w * scale_ + 2, b.h * scale_ + 2);
    }

    void stroke(const Box& b, const Corners& k, double width, const Rgb& c, double alpha) override {
        if (alpha <= 0 || width <= 0 || b.w <= 0 || b.h <= 0) return;
        flushEscape();
        Device& d = device();
        const float a = float(std::min(alpha, 1.0));
        setRect(d.uRect, b);
        setRadii(d.uRadii, b, k);
        glUniform1i(d.uMode, 0);
        glUniform1f(d.uRing, float(width * scale_));
        glUniform4f(d.uColor, float(c.r) * a, float(c.g) * a, float(c.b) * a, a);
        const double out = width / 2 * scale_ + 1;
        quad(b.x * scale_ - out, b.y * scale_ - out, b.w * scale_ + 2 * out, b.h * scale_ + 2 * out);
    }

    void arc(double cx, double cy, double r, double a0, double a1, double width, const Rgb& c, double alpha) override {
        if (alpha <= 0 || width <= 0) return;
        flushEscape();
        Device& d = device();
        const float a = float(std::min(alpha, 1.0));
        const double mid = (a0 + a1) / 2, half = std::clamp(std::abs(a1 - a0) / 2, 0.0, M_PI);
        glUniform1i(d.uMode, 6);
        glUniform4f(d.uRect, float(cx * scale_), float(cy * scale_), float(r * scale_), float(width / 2 * scale_));
        glUniform4f(d.uRadii, float(std::cos(mid)), float(std::sin(mid)), float(std::sin(half)), float(std::cos(half)));
        glUniform4f(d.uColor, float(c.r) * a, float(c.g) * a, float(c.b) * a, a);
        const double out = (r + width / 2) * scale_ + 1;
        quad(cx * scale_ - out, cy * scale_ - out, 2 * out, 2 * out);
    }

    void gradient(const Box& b, double x0, double y0, double x1, double y1, const Rgb& c, double a0, double a1) override {
        if (b.w <= 0 || b.h <= 0) return;
        flushEscape();
        Device& d = device();
        setRect(d.uRect, b);
        glUniform1i(d.uMode, 5);
        glUniform4f(d.uColor, float(c.r), float(c.g), float(c.b), 1);
        glUniform4f(d.uRamp, float(x0 * scale_), float(y0 * scale_), float(x1 * scale_), float(y1 * scale_));
        glUniform2f(d.uRampAlpha, float(a0), float(a1));
        quad(b.x * scale_ - 1, b.y * scale_ - 1, b.w * scale_ + 2, b.h * scale_ + 2);
    }

    void image(cairo_surface_t* picture, const Box& dest, double alpha, bool) override {
        if (alpha <= 0 || dest.w <= 0 || dest.h <= 0) return;
        flushEscape();
        Device::Texture* t = pictureTexture(picture, true);
        if (!t) return;
        Device& d = device();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, t->id);
        // Mipmaps only where it shrinks: at its own size the picture is copied as it is.
        const bool shrinks = t->mipmaps && (dest.w * scale_ < t->w * 0.99 || dest.h * scale_ < t->h * 0.99);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, shrinks ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        setRect(d.uRect, dest);
        glUniform1i(d.uMode, 4);
        glUniform1i(d.uChannel, t->channel);
        glUniform1f(d.uAlpha, float(std::min(alpha, 1.0)));
        quad(dest.x * scale_, dest.y * scale_, dest.w * scale_, dest.h * scale_);
    }

    void mask(cairo_surface_t* m, double x, double y, const Rgb& c, double alpha) override {
        if (alpha <= 0) return;
        flushEscape();
        Device::Texture* t = pictureTexture(m, false);
        if (!t) return;
        double sx = 1, sy = 1;
        cairo_surface_get_device_scale(m, &sx, &sy);
        drawMask(*t, x * scale_, y * scale_, t->w * scale_ / sx, t->h * scale_ / sy, c, alpha);
    }

    // The text is rasterized by cairo (the same glyphs CairoCanvas draws) into an A8 mask, kept while it is drawn, and tinted here.
    // showLayout rounds x and each line's baseline in logical units (cairo_user_to_device leaves the device scale out), so at a
    // fractional scale the glyphs land on fractions of a device pixel. A mask is anchored on a whole device pixel and fits wherever the
    // same text lands on the same fractions from its anchor: the key holds them.
    void layout(PangoLayout* l, double x, double y, const Rgb& c, double alpha) override {
        if (alpha <= 0) return;
        flushEscape();
        const double ax = std::floor(std::round(x) * scale_), ay = std::floor(y * scale_);
        std::string key = textKey(l, x, y, ax, ay);
        Device& d = device();
        auto it = d.texts.find(key);
        if (it == d.texts.end()) {
            Device::Texture t = rasterize(l, x, y, ax, ay);
            if (!t.id) return;
            it = d.texts.emplace(std::move(key), t).first;
        }
        it->second.used = d.frame;
        const Device::Texture& t = it->second;
        drawMask(t, ax + t.ox, ay + t.oy, t.w, t.h, c, alpha);
    }

    // Pango lays text out for the surface it is created from, its device scale included: the stand-in has the frame's scale, or
    // texts at fractional scales would get other widths and hinting than CairoCanvas gives them.
    PangoLayout* createLayout() override {
        cairo_surface_t* one = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        cairo_surface_set_device_scale(one, scale_, scale_);
        cairo_t* cr = mkcr(one);
        PangoLayout* l = pango_cairo_create_layout(cr);
        cairo_destroy(cr);
        cairo_surface_destroy(one);
        return l;
    }

    // The innermost kMaxClips clips shape the edges (their coverages multiply); all of them bound the drawing through the scissor box.
    void pushClip(const Box& b, const Corners& k) override {
        flushEscape();
        Clip c{b, k};
        c.x = b.x * scale_, c.y = b.y * scale_, c.w = b.w * scale_, c.h = b.h * scale_;
        if (!clips_.empty()) {
            const Clip& o = clips_.back();
            c.sx0 = std::max(o.sx0, c.x), c.sy0 = std::max(o.sy0, c.y);
            c.sx1 = std::min(o.sx1, c.x + c.w), c.sy1 = std::min(o.sy1, c.y + c.h);
        } else {
            c.sx0 = c.x, c.sy0 = c.y, c.sx1 = c.x + c.w, c.sy1 = c.y + c.h;
        }
        clips_.push_back(c);
        applyClip();
        if (escapeCr_) {
            cairo_save(escapeCr_);
            path(escapeCr_, b, k);
            cairo_clip(escapeCr_);
        }
    }

    void popClip() override {
        flushEscape();
        if (clips_.empty()) return;
        clips_.pop_back();
        applyClip();
        if (escapeCr_) cairo_restore(escapeCr_);
    }

    // Only the part under the clips is cleared (a layer is frame-sized; a tile's group would otherwise clear the whole frame).
    void pushLayer() override {
        flushEscape();
        if (layers_.size() <= size_t(depth_)) layers_.emplace_back();
        Layer& l = layers_[depth_];
        if (l.w != pw_ || l.h != ph_) {
            deleteLayer(l);
            l.w = pw_, l.h = ph_;
            l.texture = makeTexture(pw_, ph_);
            glGenFramebuffers(1, &l.fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, l.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, l.texture, 0);
        }
        l.cx = 0, l.cy = 0, l.cw = pw_, l.ch = ph_;
        if (!clips_.empty()) {  // (2 px wider: a moved layer is sampled smoothly, its edge reads its neighbours)
            const Clip& c = clips_.back();
            const int x0 = std::max(0, int(std::floor(c.sx0)) - 2), y0 = std::max(0, int(std::floor(c.sy0)) - 2);
            const int x1 = std::min(pw_, int(std::ceil(c.sx1)) + 2), y1 = std::min(ph_, int(std::ceil(c.sy1)) + 2);
            l.cx = x0, l.cy = y0, l.cw = std::max(0, x1 - x0), l.ch = std::max(0, y1 - y0);
        }
        ++depth_;
        glBindFramebuffer(GL_FRAMEBUFFER, l.fbo);
        glEnable(GL_SCISSOR_TEST);
        glScissor(l.cx, l.cy, l.cw, l.ch);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        applyClip();
    }

    void popLayer(double alpha, const Move& m) override {
        if (!leaveLayer()) return;
        putLayer(layers_[depth_], alpha, m);
    }

    void popLayer(const std::vector<Copy>& copies) override {
        if (!leaveLayer()) return;
        for (const Copy& c : copies) {
            if (c.alpha <= 0 || c.clip.w <= 0 || c.clip.h <= 0) continue;
            pushClip(c.clip);
            putLayer(layers_[depth_], c.alpha, c.move);
            popClip();
        }
    }

    cairo_t* cairo() override {
        if (!escape_ || cairo_image_surface_get_width(escape_) != pw_ || cairo_image_surface_get_height(escape_) != ph_) {
            dropEscape();
            escape_ = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pw_, ph_);
            cairo_surface_set_device_scale(escape_, scale_, scale_);
            escapeCr_ = mkcr(escape_);
            for (const Clip& c : clips_) {  // (the clips pushed before it existed)
                cairo_save(escapeCr_);
                path(escapeCr_, c.box, c.corners);
                cairo_clip(escapeCr_);
            }
        }
        escapeUsed_ = true;
        return escapeCr_;
    }

private:
    struct Clip {
        Box box;  // logical
        Corners corners;
        double x = 0, y = 0, w = 0, h = 0;  // device pixels
        double sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;  // the scissor box: this clip's bounds within the outer ones
    };

    static GLuint makeTexture(int w, int h) {
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return t;
    }

    // Back to what the layer is put down on.
    bool leaveLayer() {
        flushEscape();
        if (depth_ <= 0) return false;
        --depth_;
        glBindFramebuffer(GL_FRAMEBUFFER, depth_ > 0 ? layers_[depth_ - 1].fbo : current_->fbo);
        return true;
    }

    // Puts the layer down with `alpha`, moved (sampled smoothly then; only what was cleared at pushLayer shows).
    void putLayer(const Layer& l, double alpha, const Move& m) {
        if (alpha <= 0 || m.scale <= 0) return;
        Device& d = device();
        glBindTexture(GL_TEXTURE_2D, l.texture);
        const bool moved = !m.identity();
        const GLint filter = moved ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        const double ox = m.ox * scale_, oy = m.oy * scale_;
        glUniform3f(d.uMove, float(m.scale), float(ox * (1 - m.scale) + m.dx * scale_), float(oy * (1 - m.scale) + m.dy * scale_));
        const int in = moved && (l.cw < pw_ || l.ch < ph_) ? 1 : 0;  // (the outer pixel of a partial clear is only padding)
        glUniform4f(d.uLayerRect, float(l.cx + in), float(l.cy + in), float(l.cw - 2 * in), float(l.ch - 2 * in));
        composite(1, alpha);
    }

    static void deleteLayer(Layer& l) {
        if (l.fbo) glDeleteFramebuffers(1, &l.fbo);
        if (l.texture) glDeleteTextures(1, &l.texture);
        l = {};
    }

    // ---- Screen buffers

    bool makeCurrent() {
        if (device().failed) return false;
        if (attached_) return eglMakeCurrent(device().display, EGL_NO_SURFACE, EGL_NO_SURFACE, device().context);
        attached_ = acquire();
        return attached_;
    }

    static void onCreated(void* data, zwp_linux_buffer_params_v1* params, wl_buffer* buffer) {
        auto* b = static_cast<ScreenBuffer*>(data);
        zwp_linux_buffer_params_v1_destroy(params);
        b->params = nullptr;
        b->buffer = buffer;
        static const wl_buffer_listener release = {[](void* d, wl_buffer*) { static_cast<ScreenBuffer*>(d)->busy = false; }};
        wl_buffer_add_listener(buffer, &release, b);
    }
    static void onFailed(void* data, zwp_linux_buffer_params_v1* params) {
        auto* b = static_cast<ScreenBuffer*>(data);
        zwp_linux_buffer_params_v1_destroy(params);
        b->params = nullptr;
        b->failed = true;
        std::fprintf(stderr, "bloom: the compositor refused a GPU buffer; drawing on the CPU\n");
        device().failed = true;  // (it would refuse the next ones as well)
    }
    static constexpr zwp_linux_buffer_params_v1_listener kParams = {onCreated, onFailed};

    void pruneBuffers(int pw, int ph) {
        for (auto it = buffers_.begin(); it != buffers_.end();) {  // buffers of another size go once the compositor let them go
            ScreenBuffer* b = *it;
            if ((b->w != pw || b->h != ph || b->failed) && !b->busy && !b->params) {
                destroyBuffer(b, true);
                it = buffers_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // A buffer of pw x ph the compositor accepted and is not showing: one of ours, or a new one (asked for now, usable once the
    // compositor answers; until then the frames go to the CPU).
    ScreenBuffer* freeBuffer(int pw, int ph) {
        pruneBuffers(pw, ph);
        bool asked = false;
        for (ScreenBuffer* b : buffers_) {
            if (b->w != pw || b->h != ph) continue;
            if (b->buffer && !b->busy) return b;
            if (b->params) asked = true;
        }
        if (asked || buffers_.size() >= 4 || device().failed) return nullptr;
        if (ScreenBuffer* b = makeBuffer(pw, ph)) buffers_.push_back(b);
        return nullptr;
    }

    ScreenBuffer* makeBuffer(int pw, int ph) {
        Device& d = device();
        auto* b = new ScreenBuffer;
        b->w = pw, b->h = ph;
        b->texture = makeTexture(pw, ph);
        glGenFramebuffers(1, &b->fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, b->fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, b->texture, 0);
        b->image = d.createImage(d.display, d.context, EGL_GL_TEXTURE_2D_KHR, reinterpret_cast<EGLClientBuffer>(uintptr_t(b->texture)), nullptr);
        int fourcc = 0, planes = 0;
        EGLuint64KHR modifier = 0;
        int fds[4] = {-1, -1, -1, -1};
        EGLint strides[4] = {}, offsets[4] = {};
        if (b->image == EGL_NO_IMAGE_KHR || !d.exportQuery(d.display, b->image, &fourcc, &planes, &modifier) || planes < 1 || planes > 4 ||
            !d.exportImage(d.display, b->image, fds, strides, offsets)) {
            fail("exporting a texture as a dmabuf");
            destroyBuffer(b, true);
            return nullptr;
        }
        b->params = zwp_linux_dmabuf_v1_create_params(dmabuf());
        for (int i = 0; i < planes; ++i) {
            const int fd = fds[i] >= 0 ? fds[i] : fds[0];
            zwp_linux_buffer_params_v1_add(b->params, fd, i, offsets[i], strides[i], uint32_t(modifier >> 32), uint32_t(modifier & 0xffffffff));
        }
        zwp_linux_buffer_params_v1_add_listener(b->params, &kParams, b);
        zwp_linux_buffer_params_v1_create(b->params, pw, ph, uint32_t(fourcc), 0);
        for (int fd : fds)
            if (fd >= 0) close(fd);  // (the request has been queued with its own copies)
        return b;
    }

    static void destroyBuffer(ScreenBuffer* b, bool glCurrent) {
        Device& d = device();
        if (b->params) {  // the compositor's answer would come to a freed object: let the proxy go without a listener
            zwp_linux_buffer_params_v1_destroy(b->params);
            b->params = nullptr;
        }
        if (b->buffer) wl_buffer_destroy(b->buffer);
        if (b->image != EGL_NO_IMAGE_KHR) d.destroyImage(d.display, b->image);
        if (glCurrent) {
            if (b->fbo) glDeleteFramebuffers(1, &b->fbo);
            if (b->texture) glDeleteTextures(1, &b->texture);
        }
        delete b;
    }

    // ---- Drawing

    void quad(double x, double y, double w, double h) {
        glUniform4f(device().uBounds, float(x), float(y), float(w), float(h));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    void setRect(GLint at, const Box& b) {
        glUniform4f(at, float(b.x * scale_), float(b.y * scale_), float(b.w * scale_), float(b.h * scale_));
    }
    // The radii clamped as m3e::path clamps them, in device pixels.
    void setRadii(GLint at, const Box& b, const Corners& k) {
        const double most = std::max(0.0, std::min(b.w, b.h) / 2);
        auto r = [&](double v) { return float(std::clamp(v, 0.0, most) * scale_); };
        glUniform4f(at, r(k.tl), r(k.tr), r(k.br), r(k.bl));
    }

    // A mask texture at (x, y) device pixels, w x h of them.
    void drawMask(const Device::Texture& t, double x, double y, double w, double h, const Rgb& c, double alpha) {
        Device& d = device();
        const float a = float(std::min(alpha, 1.0));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glUniform4f(d.uRect, float(x), float(y), float(w), float(h));
        glUniform1i(d.uMode, 3);
        glUniform1i(d.uChannel, t.channel == 0 ? 0 : 1);
        glUniform4f(d.uColor, float(c.r) * a, float(c.g) * a, float(c.b) * a, a);
        quad(x, y, w, h);
    }

    // What makes two layouts draw the same pixels from their anchor (ax, ay): the text and its attributes, the box it is laid out in,
    // and where showLayout puts its lines from the anchor, in device pixels.
    std::string textKey(PangoLayout* l, double x, double y, double ax, double ay) const {
        std::string key = pango_layout_get_text(l);
        key += '\x1f';
        if (const PangoFontDescription* fd = pango_layout_get_font_description(l)) {
            char* f = pango_font_description_to_string(fd);
            key += f;
            g_free(f);
        }
        key += '\x1f';
        if (PangoAttrList* attrs = pango_layout_get_attributes(l)) {
            char* a = pango_attr_list_to_string(attrs);
            key += a;
            g_free(a);
        }
        char buf[64];
        std::snprintf(buf, sizeof buf, "\x1f%d,%d,%d,%d,%d,%.4f,%.4f", pango_layout_get_width(l), pango_layout_get_height(l),
                      int(pango_layout_get_wrap(l)), int(pango_layout_get_ellipsize(l)), int(pango_layout_get_alignment(l)), scale_,
                      std::round(x) * scale_ - ax);
        key += buf;
        PangoLayoutIter* it = pango_layout_get_iter(l);
        do {
            std::snprintf(buf, sizeof buf, ",%.4f", std::round(y + double(pango_layout_iter_get_baseline(it)) / PANGO_SCALE) * scale_ - ay);
            key += buf;
        } while (pango_layout_iter_next_line(it));
        pango_layout_iter_free(it);
        return key;
    }

    // Rasterizes `l` drawn at (x, y) (anchor (ax, ay) in device pixels) into an A8 mask around its ink, exactly as showLayout draws it.
    Device::Texture rasterize(PangoLayout* l, double x, double y, double ax, double ay) {
        PangoRectangle ink{}, logical{};
        pango_layout_get_pixel_extents(l, &ink, &logical);
        const double s = scale_;
        const int x0 = int(std::floor(std::min(ink.x, logical.x) * s)) - 3, y0 = int(std::floor(std::min(ink.y, logical.y) * s)) - 3;
        const int x1 = int(std::ceil(std::max(ink.x + ink.width, logical.x + logical.width) * s)) + 3;
        const int y1 = int(std::ceil(std::max(ink.y + ink.height, logical.y + logical.height) * s)) + 3;
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0) return {};
        cairo_surface_t* m = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
        cairo_surface_set_device_scale(m, scale_, scale_);
        cairo_surface_set_device_offset(m, -(ax + x0), -(ay + y0));
        cairo_t* cr = mkcr(m);
        cairo_set_source_rgba(cr, 1, 1, 1, 1);
        showLayout(cr, l, x, y);
        cairo_destroy(cr);
        Device::Texture t = upload(m, false);
        cairo_surface_destroy(m);
        t.ox = x0, t.oy = y0;
        return t;
    }

    void composite(int mode, double alpha) {
        Device& d = device();
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(d.uMode, mode);
        glUniform1f(d.uAlpha, float(alpha));
        quad(0, 0, pw_, ph_);
    }

    void applyClip() {
        Device& d = device();
        if (clips_.empty()) {
            glUniform1i(d.uClipCount, 0);
            glDisable(GL_SCISSOR_TEST);
            return;
        }
        const size_t n = std::min(clips_.size(), kMaxClips), first = clips_.size() - n;
        float rects[4 * kMaxClips], radii[4 * kMaxClips];
        for (size_t i = 0; i < n; ++i) {
            const Clip& c = clips_[first + i];
            const double most = std::max(0.0, std::min(c.box.w, c.box.h) / 2);
            auto r = [&](double v) { return float(std::clamp(v, 0.0, most) * scale_); };
            const float rect[4] = {float(c.x), float(c.y), float(c.w), float(c.h)}, rad[4] = {r(c.corners.tl), r(c.corners.tr), r(c.corners.br), r(c.corners.bl)};
            std::copy(rect, rect + 4, rects + 4 * i);
            std::copy(rad, rad + 4, radii + 4 * i);
        }
        glUniform1i(d.uClipCount, GLint(n));
        glUniform4fv(d.uClipRects, GLsizei(n), rects);
        glUniform4fv(d.uClipRadii, GLsizei(n), radii);
        const Clip& c = clips_.back();
        const int x0 = std::max(0, int(std::floor(c.sx0))), y0 = std::max(0, int(std::floor(c.sy0)));
        const int x1 = std::min(pw_, int(std::ceil(c.sx1))), y1 = std::min(ph_, int(std::ceil(c.sy1)));
        glEnable(GL_SCISSOR_TEST);
        glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));  // (row 0 is the top here)
    }

    // Puts what was drawn through cairo() down at this point of the paint order. Its own clip already shaped it, so the GL clip is
    // left out (it would cut the edge a second time).
    void flushEscape() {
        if (!escapeUsed_) return;
        escapeUsed_ = false;
        cairo_surface_flush(escape_);
        if (!upload_ || uploadW_ != pw_ || uploadH_ != ph_) {
            if (upload_) glDeleteTextures(1, &upload_);
            upload_ = makeTexture(pw_, ph_);
            uploadW_ = pw_, uploadH_ = ph_;
        }
        glBindTexture(GL_TEXTURE_2D, upload_);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, cairo_image_surface_get_stride(escape_) / 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw_, ph_, GL_RGBA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(escape_));
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glUniform1i(device().uClipCount, 0);
        glDisable(GL_SCISSOR_TEST);
        composite(2, 1);
        applyClip();
        // Transparent again for the next run of cairo drawing (the clip state of escapeCr_ stays).
        cairo_save(escapeCr_);
        cairo_reset_clip(escapeCr_);
        cairo_set_operator(escapeCr_, CAIRO_OPERATOR_CLEAR);
        cairo_paint(escapeCr_);
        cairo_restore(escapeCr_);
    }

    void dropEscape() {
        if (escapeCr_) cairo_destroy(escapeCr_);
        if (escape_) cairo_surface_destroy(escape_);
        escapeCr_ = nullptr;
        escape_ = nullptr;
        escapeUsed_ = false;
    }

    bool attached_ = false;
    std::vector<ScreenBuffer*> buffers_;
    ScreenBuffer* current_ = nullptr;
    std::vector<Layer> layers_;
    int depth_ = 0;
    std::vector<Clip> clips_;
    GLuint upload_ = 0;
    int uploadW_ = 0, uploadH_ = 0;
    cairo_surface_t* escape_ = nullptr;
    cairo_t* escapeCr_ = nullptr;
    bool escapeUsed_ = false;
    int pw_ = 0, ph_ = 0;
    double scale_ = 1;
};

}  // namespace m3e::gpu
