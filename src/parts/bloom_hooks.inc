// The calls upstream code makes into the parts of bloom-shell (src/parts/bloom_*.inc, included at the end of main.cpp). Each hook is one
// line in an upstream file, so merges from upstream stay cheap: the code lives in our files, upstream only gets the call.
// Part of main.cpp: included right after 01_types.inc, inside its anonymous namespace.

// The GPU backend's system headers belong at file scope (the parts are inside an anonymous namespace).
}  // namespace
#ifdef BLOOM_HAVE_WALLPAPER_EGL
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include "linux-dmabuf-v1-client-protocol.h"
#endif
namespace {

#include "../m3e/m3e.h"
#include "../m3e/target.h"

// Config keys of our own, kept in config.json next to upstream's (04_theme_config.inc reads, writes and sets them through these).
void bloomConfigRead(const std::string& text, Config& next);
std::string bloomConfigJson(const App& app);
bool bloomConfigSet(App& app, const std::string& key, const std::string& value, std::string& error);
std::string bloomBarStyleName(const Config& cfg);
std::string bloomGroupStyleName(const Config& cfg);

// The Material 3 Expressive bar (barStyle "m3e": the island layout, drawn by the M3E rules).
bool bloomM3eBar(const App& app);
double bloomIslandRadius(const App& app, double height, double fallback);
const char* bloomBarSurface(const App& app);
bool bloomLayoutBar(Bar& bar);  // true: our bar laid the widgets out (slots), upstream skips its layout
void bloomForgetBar(Bar& bar);
Hit bloomLegacyHover(const Bar& bar);
void bloomBarLayers(cairo_t* cr, const Bar& bar);
double bloomBarWidth(const Bar& bar, const char* module, double natural);
void bloomPaintActiveWindow(cairo_t* cr, const Bar& bar, PangoLayout* layout);
double bloomMediaDelta(const Bar& bar);
double bloomTrayProgress(const App& app);
double bloomPinWidth(const Bar& bar, size_t count);
struct BloomPin { double x, alpha; };
BloomPin bloomPin(const Bar& bar, int index, size_t position);
double bloomTrayOpacity(const App& app, double progress);
bool bloomTrayArrow(cairo_t* cr, const App& app, bool forward, double x, double y);
double bloomAvatarScale(const Bar& bar, double fallback);
bool bloomIslandStep(const App& app, double& value, double& velocity, double target, double dt);
bool bloomIslandRects(const Bar& bar, std::vector<Rect>& islands);  // true: the islands of our layout
bool bloomDrawCells(cairo_t* cr, const Bar& bar);  // true: our bar drew the widgets' backgrounds
bool bloomPaints(const App& app, const char* module);  // an upstream module our M3E bar draws itself (upstream skips its paint)

// Bar modules of our own: width (-1: not ours), paint, hit test.
double bloomModuleWidth(const App& app, const std::string& module);
void bloomBarPaint(cairo_t* cr, App& app, Bar& bar);
Hit bloomHitTest(const Bar& bar, double x);

// Input and the main loop.
void bloomOsdRegion(App& app);
bool bloomOsdHeld(const App& app);
void bloomOsdCancel(App& app);
bool bloomOsdEnter(App& app, wl_surface* surface, double x, double y);
void bloomOsdLeave(App& app, wl_surface* surface);
bool bloomOsdMotion(App& app, double x, double y);
bool bloomOsdButton(App& app, uint32_t button, bool pressed);
bool bloomOsdAxis(App& app, bool down);
void bloomPointerEnter(App& app, wl_surface* surface);
void bloomPointerLeave(App& app, wl_surface* surface);
bool bloomPointerMotion(App& app, double x, double y);
bool bloomPointerButton(App& app, uint32_t button, bool pressed);
bool bloomIpc(App& app, const std::string& cmd, std::string& reply);  // commands of our own parts (`bloom '<cmd>'`)
void bloomTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs);
void bloomAudioWatcher(int& fd, pollfd& pfd, std::chrono::steady_clock::time_point now, int& timeoutMs);  // restarts `pactl subscribe` when it ends

// Focus grabs (bloom_focus.inc): a surface that takes keyboard and pointer for itself while it is open.
void bloomRegistryGlobal(App& app, wl_registry* registry, uint32_t name, const char* interface, uint32_t version);
bool bloomFocusGrabs();  // the compositor has them (Hyprland)
void bloomFocusGrab(App& app, wl_surface* surface, std::function<void(App&)> cleared, std::vector<wl_surface*> extra = {});
void bloomFocusRelease(wl_surface* surface);
void dockGridClose(App& app);  // (upstream's, declared for the grab of the app grid, which opens above its definition)

// Starting apps through the user's wrapper command (bloom_launch.inc). False: no wrapper set, upstream starts the app as before.
bool bloomLaunchApp(const std::string& desktopId, const std::string& exec, bool terminal);

// Animation frames at the screen's refresh rate (bloom_framepace.inc): the refresh of each screen's mode, and the loop's wait for a frame.
void bloomOutputRefresh(const void* output, uint32_t flags, int32_t mHz);
void bloomFramePace(int& timeoutMs);
std::chrono::steady_clock::duration bloomFramePeriod();
std::chrono::steady_clock::duration bloomMediaFrameInterval(const App& app);

// The launcher's size and place (bloom_launcher.inc): metrics set on open, the surface's anchor (false: upstream's top), where the pill,
// its field and its list are painted (the field at the bottom when the launcher is), the pointer mapped back, an app's description.
struct LaunLayout;
void bloomLauncherMetrics(App& app);
bool bloomLauncherPlace(App& app, zwlr_layer_surface_v1* layer);
double bloomLauncherPillTop(const App& app, const LaunLayout& g);
double bloomLauncherFieldShift(const App& app, const LaunLayout& g);
double bloomLauncherListShift(const App& app, const LaunLayout& g);
double bloomLauncherDividerY(const App& app, const LaunLayout& g);
double bloomLauncherOriginY(const App& app, const LaunLayout& g);
void bloomLauncherShadow(cairo_t* cr, App& app, const LaunLayout& g);
void bloomShadow(cairo_t* cr, const void* owner, double w, double h, double radius, double cardX, double cardY);
bool bloomLauncherPopFrame(App& app, const LaunLayout& g, double rev, double ox, double oy);
void bloomLauncherClosed();
double bloomLauncherPy(const App& app);
std::string bloomLauncherDescription(const LauncherResult& r);

// The launcher's calculator (bloom_math.inc): qalc or Rechenkern, which query is asked and whether its answer goes on top, Rechenkern's
// row and card (false / 0: qalc's, upstream handles it), the card's extra height, and the child's exec (Rechenkern does not return).
bool bloomRechenkern();  // the chosen calculator is Rechenkern, and it is installed
bool bloomIsMathQuery(const App& app, const std::string& q);
bool bloomMathFirst(const App& app, const std::string& q);
bool bloomMathRow(App& app, bool queryIsMath, std::vector<LauncherResult>& results);
int bloomMathActivate(App& app, const LauncherResult& r);
double bloomMathCardExtra(const App& app);
bool bloomDrawMathCard(App& app, cairo_t* cr, PangoLayout* layout, const LauncherResult& r, const Rect& it, bool sel, bool hot);
void bloomMathExec(const std::string& expr, bool clock24);
void bloomMathTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs);

// The look of the snip overlay (bloom_capture.inc): upstream's, or the QML shell's (each returns false / does nothing for upstream's).
// The open and the close, the veil's dimness, the frame's clip and damage, the veil fading in, the hint, the windows, the area's frame,
// the aim lines and the guide on top, a pointer move that only moves them, the guide's animation.
struct CapBuf;
void bloomCaptureOpened(App& app);
void bloomCaptureReset();
double bloomCaptureDim();
bool bloomCaptureClip(App& app, cairo_t* cr, const CapBuf* cb, int& left, int& top, int& right, int& bottom);
void bloomCapturePaintVeil(App& app, cairo_t* cr);
bool bloomCaptureHint(App& app, cairo_t* cr, PangoLayout* layout);
bool bloomCaptureWindows(cairo_t* cr, const App& app);
bool bloomCaptureFrame(App& app, cairo_t* cr, PangoLayout* layout);
void bloomCaptureOverlay(App& app, cairo_t* cr, PangoLayout* layout);
bool bloomCaptureFollow(App& app, bool other, bool otherWindow);
bool bloomCaptureAnimating(App& app);
void bloomCaptureTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs);
// A window clicked in the snip: cut from the frozen screen when grim cannot capture one window (true: done, upstream does nothing), the
// command that captures it (Hyprland's grim: `-w` and the window's address, instead of upstream's `-T`), and where its image goes.
bool bloomCaptureCropWindow(App& app, int index);
void bloomCaptureWindowCommand(const Capture& c, int index, std::string& id, std::string& script);
void bloomCaptureWindowPlace(Capture& c, const CapWindow& window);
// A window shot that is copied or saved gets a frame (rounded corners, a shadow, a transparent margin; Settings: captureWindowFrame): the
// next write may frame, the frame put around the image (it takes the image and gives the one to write), and a fast PNG writer.
void bloomCaptureFrameNext(App& app);
cairo_surface_t* bloomCaptureFramed(const App& app, cairo_surface_t* image);
bool bloomWritePng(cairo_surface_t* image, const std::string& file);
// A snip that is only copied is saved to the screenshots folder as well (Settings: screenshotAlwaysSave), from the file just copied.
void bloomCaptureAlwaysSave(const App& app, const std::string& copied);
// The snip's bars sit on whole device pixels: centred under an area the pointer drew (fractional positions), their icon masks were
// sampled between pixels and came out soft. Moves `lead` onto the pixel grid and the `rest` with it.
void bloomCaptureSnap(const Capture& c, Rect& lead, Rect* rest, int count);
// An area let go of, or a window picked, is copied at once, as Enter would (Settings: captureInstant; Ctrl or Shift held keeps the editor
// when captureInstantEdit is on). true: the snip is done and closed. A window captured by grim comes later, and is shown first.
bool bloomCaptureInstant(App& app);
void bloomCaptureWindowShown(App& app);
// The QR codes found on the frozen screen (bloom_capture_qr.inc): a press or a release on their cards (true: theirs, upstream does nothing),
// and the pointer's shape over them (0: upstream's).
bool bloomCaptureQrButton(App& app, uint32_t button, bool pressed);
int bloomCaptureCursor(const App& app);

// The QR card's code in the expressive style (bloom_qr_card.inc, src/m3qr.h): made in the shell (false: zxing-cpp cannot write codes,
// upstream asks qrencode), drawn alive in the theme's colours (false: upstream draws its image), the next frame of its animation, a PNG
// of it for Copy and Save, and the card closing.
// The close buttons of the shell's windows (src/closebutton.h): the plain cross of M3E, and whether they are shown (hideCloseButtons).
bool bloomCloseShown();

bool bloomQrCardMake(const std::string& text);
bool bloomQrCardDraw(App& app, cairo_t* cr, const Rect& r);
void bloomQrCardFrame(App& app);
bool bloomQrCardWrite(App& app, const std::string& file);
void bloomQrCardClosed();

// The side panel of the desktop menu (bloom_dmenu_motion.inc): its container, the morph between its kinds and its entrance and exit.
void bloomDmSubDraw(cairo_t* cr, App& app, DesktopMenu& D, double alpha, const std::function<void(int)>& content);
bool bloomDmSubMoving();
void bloomDmSubBlur(cairo_t* m, const DesktopMenu& D);
double bloomDmSubAnchor(const DesktopMenu& D);  // the top of the panel: the row that opened it, like the QML shell's
double bloomDmSubLowest(double cardY);           // the lowest bottom a panel may reach, for the size of the surface

// The right sidebar (bloom_sidebar.inc): when it is on (Settings: sidebar) it takes the control center's calls (true: taken).
bool bloomSidebarInsteadOpen(App& app, const std::string& connector);
bool bloomSidebarInsteadToggle(App& app, const std::string& connector);
void bloomSidebarClose(App& app);
bool bloomSidebarShown();  // it is open: new notifications go into it, not up as popups
bool bloomPointerAxis(App& app, bool down);  // one notch of the wheel over a surface of ours (true: taken)

// Animated wallpapers through bloom-wall (bloom_wall.inc) and the Wallpaper Engine panel (bloom_workshop.inc): a Wallpaper Engine project
// is a live wallpaper like a video, the selector's tile picture and name of one, the selector's Wallpaper Engine category (added after
// Videos; opening it grows the panel out of the selector: true when the category was ours), and the keys while the panel is open (true: taken).
bool bloomLiveProject(const std::string& path);
std::string bloomThumbSource(const std::string& path);
std::string bloomTileName(const std::string& path, bool ext);
void bloomHeroNames(const std::string& wallpaper, std::string& title, std::string& place);  // a live wallpaper's still: its own name and place
void bloomSelectorCats(App& app);
bool bloomSelectCategory(App& app, const std::string& key);
void bloomSelectorFrame(App& app, cairo_surface_t* frame);  // each finished frame of the selector (the Wallpaper Engine panel grows out of it)
// The selector drawn through m3e::Canvas, on the CPU or the graphics card (bloom_selector.inc): every frame (true: drawn, upstream's
// body does not run), and its surface going.
bool bloomDrawSelector(App& app);
void bloomSelectorClosed();
bool bloomKeyboard(App& app, uint32_t key);

// Desktop layers Hyprland left invisible (bloom_layer_fade.inc): a line of its event socket, and the check it may ask for (main loop).
void bloomWmEvent(App& app, const std::string& line);
void bloomLayerFadeTick(App& app);

// A tray icon is a picture of whole pixels: its corner is put on the pixel grid (bloom_m3e_bar.inc), or the island layout's fractional places
// sample it between pixels and it comes out soft.
void bloomTraySnap(cairo_t* cr, double& x, double& y);
// The tinted tray (trayTint) as the QML shell drew it: the icon 80% desaturated, then 10% of on_surface over it (true: drawn).
bool bloomTrayTint(cairo_t* cr, const App& app, cairo_surface_t* surf, double x, double y, double alpha);

// The outline of the snip editor's text (bloom_capture.inc): a toggle after the sizes in the style bar while the Text tool is on, kept in
// config.json (captureTextOutline). The bar made wider for it, the toggle under the pointer (style index kCapColors + kCapSizes, -1:
// none), its paint, its click (true: taken), and whether new text gets the outline.
struct CapGeom;
void bloomCaptureStyleExtra(const Capture& c, CapGeom& g);
int bloomCaptureStyleAt(const Capture& c, const CapGeom& g, double x, double y);
void bloomCaptureStylePaint(App& app, cairo_t* cr, const CapGeom& g);
bool bloomCaptureStyleClick(App& app, int style);
bool bloomCaptureTextOutline();

// Screen recording (bloom_record.inc): gpu-screen-recorder chosen and installed, the recorder's command line (codec, container and the
// graphics card's encoder; `file` gets the container's extension), the muxer of the editor-friendly copy, and the run itself.
bool bloomRecGsr();
std::vector<std::string> bloomRecArgs(const App& app, const std::string& audioDev, bool wantDesktop, bool wantMic,
                                      const std::string& geometry, const std::string& output, std::string& file);
const char* bloomRecMuxer(const std::string& file);
void bloomRecRun(char* const argv[], const std::string& file, bool remux);  // runs the recorder, then says where the file is
