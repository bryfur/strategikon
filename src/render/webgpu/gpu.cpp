// The graphics card through WebGPU: Dawn when run natively, the browser's own when built with Emscripten. Differences from the Vulkan
// one, all inside this file: constants are a uniform buffer with a moving offset; this frame's memory is written on the CPU and sent in one go;
// timings come by the pass; 16-bit heights are kept as 32-bit floats, since the former cannot be filtered everywhere.
#include <strategikon/profile.hpp>
#include "render/gpu.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <webgpu/webgpu_cpp.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

wgpu::Surface surfaceOf(const wgpu::Instance& instance, SDL_Window* window);       // window.cpp

namespace {
constexpr uint64_t kRing = 24 << 20;
constexpr uint32_t kBuffers = 8, kQueries = 32, kFrameBlock = 512;
constexpr int kFrames = 2;                              // bound the number of submitted frames on every platform
constexpr int kTimers = 4;
#ifdef __EMSCRIPTEN__
constexpr wgpu::CallbackMode kLater = wgpu::CallbackMode::AllowSpontaneous;      // from the browser's own loop, between our frames
#else
constexpr wgpu::CallbackMode kLater = wgpu::CallbackMode::AllowProcessEvents;
#endif
constexpr wgpu::ShaderStage kStages = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;

struct WBuffer { wgpu::Buffer buffer; std::shared_ptr<int> fate; };        // fate: Gpu::there(); none: made before the first picture
struct WImage { wgpu::Texture texture; wgpu::TextureView view; bool array = false; std::shared_ptr<int> fate; };
struct WTextures { wgpu::BindGroup group; wgpu::BindGroupLayout layout; };
struct WPipeline { wgpu::RenderPipeline pipeline; int buffers; PipelineInfo of; wgpu::PipelineLayout layout; };         // no pipeline: not made yet, from `of`
WBuffer& of(const Buffer& b) { return *static_cast<WBuffer*>(b.handle); }
WImage& of(const Image& i) { return *static_cast<WImage*>(i.handle); }

[[noreturn]] void fail(const char* what, wgpu::StringView why = {}) {
    char s[600];
    snprintf(s, sizeof s, "%s%s%.*s", what, why.length ? ": " : "", int(std::min<size_t>(why.length, 500)), why.data ? why.data : "");
    fprintf(stderr, "WebGPU: %s\n", s);
#ifdef __APPLE__                                        // started by a click there is nobody who reads the line above
    if (SDL_WasInit(SDL_INIT_VIDEO)) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Strategikon", s, nullptr);
#endif
    std::exit(1);
}
wgpu::TextureFormat of(Format f) {
    using T = wgpu::TextureFormat;
    switch (f) {
    case Format::None: return T::Undefined;
    case Format::R8: return T::R8Unorm;
    case Format::R8U: return T::R8Uint;
    case Format::RG8U: return T::RG8Uint;
    case Format::R16: return T::R32Float;
    case Format::RGBA8: return T::RGBA8Unorm;
    case Format::RGBA8S: return T::RGBA8UnormSrgb;
    case Format::BGRA8S: return T::BGRA8UnormSrgb;
    case Format::Hdr: return T::RG11B10Ufloat;
    case Format::Depth: return T::Depth32Float;
    case Format::Bc7: return T::BC7RGBAUnorm;
    case Format::Bc7S: return T::BC7RGBAUnormSrgb;
    }
    return T::Undefined;
}
wgpu::TextureSampleType sampled(Format f) {
    return f == Format::R8U || f == Format::RG8U ? wgpu::TextureSampleType::Uint : f == Format::Depth ? wgpu::TextureSampleType::Depth : wgpu::TextureSampleType::Float;
}
}  // namespace

struct Gpu::Impl {
    SDL_Window* window = nullptr;
    wgpu::Instance instance;
    wgpu::Adapter adapter;
    wgpu::Device device;
    wgpu::Queue queue;
    wgpu::Surface surface;
    wgpu::TextureFormat plain = wgpu::TextureFormat::Undefined;     // of the window, without sRGB
    WImage shown;                                       // the window's picture this frame

    Buffer ring;                                        // this frame's memory: gathered in `memory`, sent before the frame
    std::vector<uint8_t> memory;
    uint64_t used = 0;

    wgpu::BindGroupLayout commonSet, nothing;
    wgpu::BindGroupLayout bufferSet[kBuffers + 1];
    std::map<std::string, wgpu::BindGroupLayout> textureSets;       // by the kinds of their images
    std::map<std::vector<WGPUBindGroupLayout>, wgpu::PipelineLayout> layouts;
    std::map<const void*, wgpu::ShaderModule> modules;              // by their text: the land's is 230 kB, read and checked anew for each pipeline
    std::map<std::vector<void*>, wgpu::BindGroup> groups;           // of buffers used together
    wgpu::BindGroup common, empty;
    std::vector<wgpu::Texture> oldTextures;             // to free after this frame; the rest goes with its last user
    std::vector<wgpu::Buffer> oldBuffers;

    wgpu::CommandEncoder encoder;
    wgpu::RenderPassEncoder pass;
    uint32_t frameAt = 0, constantsAt = 0;
    bool moved = true;                                  // the offsets above changed since they were bound
    // The browser tells of each frame when the card is done with it. That word may come late, and it may not come at all: so each carries its
    // frame's number, and one that comes speaks for all before it. Counted one by one, two lost words were a game that never drew again.
    uint64_t sent = 0, done = 0;
    uint64_t pending() const { return sent - done; }
#ifdef __EMSCRIPTEN__
    double asked = 0, since = 0, blind = 0;             // when begin() was last called, ms, how long before that, and for how many seconds the window gives no picture
    int tried = 0;                                      // frames sent without waiting any longer, since the last word
    bool patient(double& unheard);
    // A card that refuses something says so once, or not at all, and shows the last picture from then on. So once a second a number goes along with a picture, and is looked for afterwards.
    wgpu::Buffer mark, told;
    uint32_t number = 0;
    double looked = 0;
    bool looking = false;
#endif

    // Timings: a pass has two marks; stamp() names all passes since the one before.
    struct Timer { wgpu::QuerySet set; wgpu::Buffer resolve, read; std::vector<std::pair<const char*, uint32_t>> stamps; uint32_t passes = 0; bool busy = false; } timers[kTimers];
    Timer* timer = nullptr;
    bool timed = false;

    void make(WPipeline& w);
    std::vector<void*> waiting;                         // pipelines that are not made yet, the oldest first
    void ask();
    std::shared_ptr<int> answer(bool& full);
    void wait(wgpu::Future f) {
        if (instance.WaitAny(f, UINT64_MAX) != wgpu::WaitStatus::Success) fail("waiting");
    }
    wgpu::BindGroupLayout layoutOf(const std::vector<wgpu::BindGroupLayoutEntry>& e) {
        wgpu::BindGroupLayoutDescriptor d;
        d.entryCount = e.size(), d.entries = e.data();
        return device.CreateBindGroupLayout(&d);
    }
    void configure(Gpu& g, uint32_t w, uint32_t h) {
        g.target.width = w, g.target.height = h;
        if (!w || !h) return;
        wgpu::SurfaceConfiguration c;
        const wgpu::TextureFormat view = of(g.target.format);
        c.device = device, c.format = plain, c.width = w, c.height = h, c.viewFormatCount = 1, c.viewFormats = &view;
        c.presentMode = wgpu::PresentMode::Fifo, c.alphaMode = wgpu::CompositeAlphaMode::Opaque;
        surface.Configure(&c);
    }
};

Gpu::Gpu() : i_(std::make_unique<Impl>()) {}
uint64_t Gpu::windowFlags() {
#ifdef __APPLE__
    return SDL_WINDOW_METAL;
#else
    return 0;
#endif
}

void Gpu::init(SDL_Window* window, uint32_t width, uint32_t height, bool validate) {
    Impl& i = *i_;
    i.window = window;
#ifdef __EMSCRIPTEN__
    // The page has asked for the device before it started us: asking takes turns of the browser's own loop.
    (void)validate;
    i.instance = wgpu::CreateInstance();
    i.device = wgpu::Device::Acquire(WGPUDevice(EM_ASM_PTR({ return WebGPU.importJsDevice(Module.ww2Device); })));
    name = "WebGPU in a browser", small = spare = std::getenv(STRATEGIKON_ENV "SPARE");
#else
    wgpu::InstanceDescriptor id;
    const wgpu::InstanceFeatureName waits = wgpu::InstanceFeatureName::TimedWaitAny;
    id.requiredFeatureCount = 1, id.requiredFeatures = &waits;
    i.instance = wgpu::CreateInstance(&id);
    if (!i.instance) fail("no instance");
    if (window) i.surface = surfaceOf(i.instance, window);
    wgpu::RequestAdapterOptions ao;
    ao.compatibleSurface = i.surface, ao.powerPreference = wgpu::PowerPreference::HighPerformance;
    i.wait(i.instance.RequestAdapter(&ao, wgpu::CallbackMode::WaitAnyOnly, [&](wgpu::RequestAdapterStatus s, wgpu::Adapter a, wgpu::StringView m) {
        if (s != wgpu::RequestAdapterStatus::Success) fail("no graphics card", m);
        i.adapter = std::move(a);
    }));
    wgpu::AdapterInfo info;
    i.adapter.GetInfo(&info);
    name = std::string(info.device.data, info.device.length) + " (WebGPU)", small = info.adapterType != wgpu::AdapterType::DiscreteGPU;
    // What we ask for beyond the least a browser offers. docs/webgpu.md says who has it. The same list is in web/index.html.
    std::vector<wgpu::FeatureName> want;
    const bool least = std::getenv(STRATEGIKON_ENV "LEAST");         // to test: as on a card with nothing beyond the default limits, and without BC7
    for (auto f : {wgpu::FeatureName::Float32Filterable, wgpu::FeatureName::RG11B10UfloatRenderable, wgpu::FeatureName::TextureCompressionBC, wgpu::FeatureName::TimestampQuery})
        if (i.adapter.HasFeature(f) && !(least && f == wgpu::FeatureName::TextureCompressionBC)) want.push_back(f);
    wgpu::Limits have, need;
    i.adapter.GetLimits(&have);
    need.maxTextureArrayLayers = std::min(have.maxTextureArrayLayers, least ? 256u : 2048u);
    need.maxTextureDimension2D = std::min(have.maxTextureDimension2D, 16384u);
    need.maxBufferSize = std::min<uint64_t>(have.maxBufferSize, 1u << 30), need.maxStorageBufferBindingSize = std::min<uint64_t>(have.maxStorageBufferBindingSize, 1u << 30);
    wgpu::DeviceDescriptor dd;
    dd.requiredFeatureCount = want.size(), dd.requiredFeatures = want.data(), dd.requiredLimits = &need;
    dd.SetUncapturedErrorCallback([](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView m) {
        static int n = 0;
        if (n++ < 20) fprintf(stderr, "validation: %.*s\n", int(m.length), m.data);
    });
    dd.SetDeviceLostCallback(wgpu::CallbackMode::AllowSpontaneous, [](const wgpu::Device&, wgpu::DeviceLostReason r, wgpu::StringView m) {
        if (r != wgpu::DeviceLostReason::Destroyed && r != wgpu::DeviceLostReason::CallbackCancelled) fail("the graphics card is lost", m);
    });
    wgpu::DawnTogglesDescriptor toggles;                // our own shaders index within bounds; a browser checks them all the same
    const char* off = "skip_validation";
    if (!validate && std::getenv(STRATEGIKON_ENV "UNCHECKED")) toggles.enabledToggleCount = 1, toggles.enabledToggles = &off, dd.nextInChain = &toggles;
    i.wait(i.adapter.RequestDevice(&dd, wgpu::CallbackMode::WaitAnyOnly, [&](wgpu::RequestDeviceStatus s, wgpu::Device d, wgpu::StringView m) {
        if (s != wgpu::RequestDeviceStatus::Success) fail("no device", m);
        i.device = std::move(d);
    }));
#endif
    i.queue = i.device.GetQueue(), costly = true;
#ifndef __EMSCRIPTEN__
    if (validate) for (auto& [f, n] : {std::pair{wgpu::FeatureName::Float32Filterable, "float32-filterable"}, {wgpu::FeatureName::RG11B10UfloatRenderable, "rg11b10ufloat-renderable"}, {wgpu::FeatureName::TextureCompressionBC, "texture-compression-bc"}, {wgpu::FeatureName::TimestampQuery, "timestamp-query"}})
        fprintf(stderr, "%s: %s %s\n", name.c_str(), i.device.HasFeature(f) ? "has" : "has NO", n);
#endif
    if (!i.device.HasFeature(wgpu::FeatureName::Float32Filterable)) fail("this graphics card or browser cannot filter 32-bit floats");
    if (!i.device.HasFeature(wgpu::FeatureName::RG11B10UfloatRenderable)) fail("this graphics card or browser cannot draw to small floats");
    i.timed = i.device.HasFeature(wgpu::FeatureName::TimestampQuery);
    wgpu::Limits got;
    i.device.GetLimits(&got);
    mostLayers = got.maxTextureArrayLayers, mostBytes = std::min(got.maxStorageBufferBindingSize, got.maxBufferSize), bc7 = i.device.HasFeature(wgpu::FeatureName::TextureCompressionBC);

    i.ring = {new WBuffer, kRing};
    wgpu::BufferDescriptor bd;
    bd.size = kRing, bd.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    of(i.ring).buffer = i.device.CreateBuffer(&bd);
    i.memory.resize(kRing);

#ifdef __EMSCRIPTEN__
    bd.size = 4, bd.usage = wgpu::BufferUsage::CopySrc | wgpu::BufferUsage::CopyDst, i.mark = i.device.CreateBuffer(&bd);
    bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst, i.told = i.device.CreateBuffer(&bd);
#endif
    // Set 0: the frame block, five samplers, the constants. As in shaders/common.glsl.
    std::vector<wgpu::BindGroupLayoutEntry> le(7);
    std::vector<wgpu::BindGroupEntry> ge(7);
    for (uint32_t k = 0; k < 7; ++k) le[k].binding = ge[k].binding = k, le[k].visibility = kStages;
    for (uint32_t k : {0u, 6u}) {
        le[k].buffer.type = wgpu::BufferBindingType::Uniform, le[k].buffer.hasDynamicOffset = true;
        ge[k].buffer = of(i.ring).buffer, ge[k].size = k ? kConstants : kFrameBlock;
    }
    for (uint32_t k = 1; k < 6; ++k) {
        le[k].sampler.type = k == 4 ? wgpu::SamplerBindingType::Comparison : k == 1 ? wgpu::SamplerBindingType::NonFiltering : wgpu::SamplerBindingType::Filtering;           // NEAREST gathers from pictures of whole numbers
        wgpu::SamplerDescriptor s;
        s.addressModeU = s.addressModeV = k == 3 || k == 5 ? wgpu::AddressMode::Repeat : wgpu::AddressMode::ClampToEdge;
        s.magFilter = s.minFilter = k == 1 ? wgpu::FilterMode::Nearest : wgpu::FilterMode::Linear;
        s.mipmapFilter = k == 3 || k == 5 ? wgpu::MipmapFilterMode::Linear : wgpu::MipmapFilterMode::Nearest;
        if (k == 4) s.compare = wgpu::CompareFunction::LessEqual;
        if (k == 5) s.maxAnisotropy = small ? 2 : 8;
        ge[k].sampler = i.device.CreateSampler(&s);
    }
    i.commonSet = i.layoutOf(le), i.nothing = i.layoutOf({});
    wgpu::BindGroupDescriptor gd;
    gd.layout = i.commonSet, gd.entryCount = ge.size(), gd.entries = ge.data();
    i.common = i.device.CreateBindGroup(&gd);
    gd.layout = i.nothing, gd.entryCount = 0;
    i.empty = i.device.CreateBindGroup(&gd);
    if (i.timed) for (auto& t : i.timers) {
        wgpu::QuerySetDescriptor q;
        q.type = wgpu::QueryType::Timestamp, q.count = kQueries;
        t.set = i.device.CreateQuerySet(&q);
        bd.size = kQueries * 8, bd.usage = wgpu::BufferUsage::QueryResolve | wgpu::BufferUsage::CopySrc;
        t.resolve = i.device.CreateBuffer(&bd);
        bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        t.read = i.device.CreateBuffer(&bd);
    }

    if (window) {
#ifdef __EMSCRIPTEN__
        i.surface = surfaceOf(i.instance, window);
        i.plain = wgpu::TextureFormat(EM_ASM_INT({ return navigator.gpu.getPreferredCanvasFormat() == 'bgra8unorm'; }) ? wgpu::TextureFormat::BGRA8Unorm : wgpu::TextureFormat::RGBA8Unorm);
#else
        wgpu::SurfaceCapabilities caps;
        i.surface.GetCapabilities(i.adapter, &caps);
        for (size_t k = 0; k < caps.formatCount && i.plain == wgpu::TextureFormat::Undefined; ++k)
            if (caps.formats[k] == wgpu::TextureFormat::BGRA8Unorm || caps.formats[k] == wgpu::TextureFormat::RGBA8Unorm) i.plain = caps.formats[k];
        if (i.plain == wgpu::TextureFormat::Undefined) fail("the window takes no picture we can make");
#endif
        target.format = i.plain == wgpu::TextureFormat::BGRA8Unorm ? Format::BGRA8S : Format::RGBA8S, target.handle = &i.shown;
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        i.configure(*this, uint32_t(w), uint32_t(h));
    } else target = image({.width = width, .height = height, .format = Format::RGBA8S, .target = true});
}

Gpu::~Gpu() {
    Impl& i = *i_;
    if (!i.device) return;
    waitIdle();
    if (!i.window) destroy(target);
    destroy(i.ring);
}

#ifdef __EMSCRIPTEN__
// Whether the next frame may be drawn. Nobody waits for ever: after a second without a word one more frame goes out, and another each second. It asks
// anew, and carries the game over a word that was lost. If the card never answers again, `unheard` grows, and it is for the game to say so.
// Only time in which the page is drawn counts: a computer may have slept between two calls.
bool Gpu::Impl::patient(double& unheard) {
    const double now = emscripten_get_now();
    since = std::min(now - asked, 100.0), asked = now;
    if (pending() < kFrames) return unheard = 0, tried = 0, true;
    unheard += since / 1000;
    if (unheard > tried + 1) {
        if (++tried % 5 == 1) printf("The card has not said for %.1f s that it is done: one more picture\n", unheard);
        return true;
    }
    queue.Submit(0, nullptr);                           // Firefox looks ten times a second whether the card is done, and whenever something is sent
    return false;
}
#endif
bool Gpu::begin() {
    Impl& i = *i_;
#ifdef __EMSCRIPTEN__
    // The completion callbacks run between animation frames. Yield instead of
    // waiting here or adding more work behind frames the player has yet to see.
    if (!i.patient(unheard)) return false;
#else
    while (i.pending() >= kFrames) i.instance.ProcessEvents();
#endif
    for (auto& t : i.oldTextures) t.Destroy();
    for (auto& b : i.oldBuffers) b.Destroy();
    i.oldTextures.clear(), i.oldBuffers.clear();
    if (i.window) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(i.window, &w, &h);
        if (uint32_t(w) != target.width || uint32_t(h) != target.height) i.configure(*this, uint32_t(w), uint32_t(h));
        if (!target.width) return false;
        wgpu::SurfaceTexture t;
        i.surface.GetCurrentTexture(&t);
        if (t.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal && t.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) {
            i.configure(*this, uint32_t(w), uint32_t(h));
#ifdef __EMSCRIPTEN__
            unheard = i.blind += i.since / 1000;
#endif
            return false;
        }
#ifdef __EMSCRIPTEN__
        i.blind = 0;
#endif
        wgpu::TextureViewDescriptor v;
        v.format = of(target.format);
        i.shown.texture = t.texture, i.shown.view = t.texture.CreateView(&v);
    }
    i.used = 0;
    i.encoder = i.device.CreateCommandEncoder();
    i.timer = nullptr;
    if (i.timed) for (auto& t : i.timers) if (!t.busy) { i.timer = &t, t.stamps.clear(), t.passes = 0; break; }
    return true;
}

void Gpu::end() {
    Impl& i = *i_;
    Impl::Timer* t = i.timer;
    if (t && t->passes) {
        i.encoder.ResolveQuerySet(t->set, 0, t->passes * 2, t->resolve, 0);
        i.encoder.CopyBufferToBuffer(t->resolve, 0, t->read, 0, t->passes * 16);
    }
    if (i.used) i.queue.WriteBuffer(of(i.ring).buffer, 0, i.memory.data(), (i.used + 3) / 4 * 4);
#ifdef __EMSCRIPTEN__
    const bool look = !i.looking && emscripten_get_now() > i.looked + 1000;
    if (look) ++i.number, i.queue.WriteBuffer(i.mark, 0, &i.number, 4), i.encoder.CopyBufferToBuffer(i.mark, 0, i.told, 0, 4);
#endif
    wgpu::CommandBuffer c = i.encoder.Finish();
    i.queue.Submit(1, &c);
    i.encoder = nullptr;
#ifdef __EMSCRIPTEN__
    if (look) i.looking = true, i.looked = emscripten_get_now(), i.told.MapAsync(wgpu::MapMode::Read, 0, 4, kLater, [this](wgpu::MapAsyncStatus s, wgpu::StringView) {
        i_->looking = false;
        if (s != wgpu::MapAsyncStatus::Success) return;
        refused = *static_cast<const uint32_t*>(i_->told.GetConstMappedRange(0, 4)) == i_->number ? 0 : refused + 1;
        i_->told.Unmap();
    });
#endif
    i.queue.OnSubmittedWorkDone(kLater, [p = &i.done, n = ++i.sent](wgpu::QueueWorkDoneStatus, wgpu::StringView) { *p = std::max(*p, n); });
    if (t && t->passes) {
        t->busy = true;
        t->read.MapAsync(wgpu::MapMode::Read, 0, t->passes * 16, kLater, [this, t](wgpu::MapAsyncStatus s, wgpu::StringView) {
            t->busy = false;
            if (s != wgpu::MapAsyncStatus::Success) return;
            auto* q = static_cast<const uint64_t*>(t->read.GetConstMappedRange(0, t->passes * 16));
            timings.clear(), gpuMs = 0;
            uint32_t from = 0;
            for (auto& [n, to] : t->stamps) {
                double ms = 0;
                for (; from < to; ++from) ms += double(int64_t(q[from * 2 + 1] - q[from * 2])) / 1e6;
                timings.push_back({n, ms}), gpuMs += ms;
            }
            t->read.Unmap();
        });
    }
#ifndef __EMSCRIPTEN__
    if (i.window) i.surface.Present();
#endif
    i.instance.ProcessEvents();
    ++frame;
}

Gpu::Raw Gpu::take(uint64_t size, uint64_t align) {
    Impl& i = *i_;
    const uint64_t at = (i.used + align - 1) / align * align;
    if (at + size > kRing) fail("frame memory is full");
    static const bool tells = std::getenv(STRATEGIKON_ENV "TAKES");     // for tests: who fills it, by the size of his things, every 300 pictures
    if (tells) {
        static std::map<uint64_t, uint64_t> by;
        static uint64_t told = 0;
        by[align] += size;
        if (frame >= told + 300) { for (auto& [a, n] : by) if (n > 300 * 1024) printf("frame memory: things of %llu bytes: %.0f kB a picture\n", (unsigned long long)a, double(n) / double(frame - told) / 1024); by.clear(), told = frame; }
    }
    i.used = at + size;
    return {i.memory.data() + at, i.ring, at};
}
void Gpu::stamp(const char* n) { if (i_->timer) i_->timer->stamps.push_back({n, i_->timer->passes}); }

// What is asked for between these two, and whether there was room for it.
void Gpu::Impl::ask() { device.PushErrorScope(wgpu::ErrorFilter::Validation), device.PushErrorScope(wgpu::ErrorFilter::OutOfMemory); }
std::shared_ptr<int> Gpu::Impl::answer(bool& full) {
    auto f = std::make_shared<int>(0);
    device.PopErrorScope(kLater, [f, &full](wgpu::PopErrorScopeStatus, wgpu::ErrorType t, wgpu::StringView) { *f = t == wgpu::ErrorType::NoError ? 1 : -1, full |= t != wgpu::ErrorType::NoError; });
    device.PopErrorScope(kLater, [](wgpu::PopErrorScopeStatus, wgpu::ErrorType, wgpu::StringView) {});        // a view of a picture that is not there
    return f;
}
int Gpu::there(const Buffer& b) const { return !b.handle ? 0 : of(b).fate ? *of(b).fate : 1; }
int Gpu::there(const Image& m) const { return !m.handle ? 0 : of(m).fate ? *of(m).fate : 1; }

void Gpu::none(const char* what) { fail(what); }
Buffer Gpu::buffer(uint64_t size, bool) {
    wgpu::BufferDescriptor d;
    d.size = (std::max<uint64_t>(size, 16) + 3) / 4 * 4, d.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::Index | wgpu::BufferUsage::CopyDst;
    if (!frame) return {new WBuffer{i_->device.CreateBuffer(&d), nullptr}, size};
    i_->ask();
    auto* w = new WBuffer{i_->device.CreateBuffer(&d), nullptr};
    return w->fate = i_->answer(full), Buffer{w, size};
}
Image Gpu::image(const ImageInfo& f) {
    Image m{nullptr, f.format, f.width, f.height, f.layers, f.mips};
    wgpu::TextureDescriptor d;
    d.size = {f.width, f.height, f.layers}, d.mipLevelCount = f.mips, d.sampleCount = uint32_t(f.samples), d.format = of(f.format);
    d.usage = f.target ? wgpu::TextureUsage::RenderAttachment : wgpu::TextureUsage::CopyDst;
    if (f.samples == 1) d.usage |= wgpu::TextureUsage::TextureBinding;
    if ((f.format == Format::RGBA8S || f.format == Format::BGRA8S) && f.target) d.usage |= wgpu::TextureUsage::CopySrc;     // for readBack()
    if (frame) i_->ask();
    auto* w = new WImage{i_->device.CreateTexture(&d), nullptr, f.array, nullptr};
    wgpu::TextureViewDescriptor v;
    v.dimension = f.array ? wgpu::TextureViewDimension::e2DArray : wgpu::TextureViewDimension::e2D;
    w->view = w->texture.CreateView(&v);
    if (frame) w->fate = i_->answer(full);
    m.handle = w;
    return m;
}
Textures Gpu::textures(std::initializer_list<const Image*> images) {
    std::string kind;
    std::vector<wgpu::BindGroupLayoutEntry> le;
    std::vector<wgpu::BindGroupEntry> ge;
    for (auto* m : images) {
        wgpu::BindGroupLayoutEntry l;
        wgpu::BindGroupEntry g;
        l.binding = g.binding = uint32_t(le.size()), l.visibility = kStages;
        l.texture.sampleType = sampled(m->format), l.texture.viewDimension = of(*m).array ? wgpu::TextureViewDimension::e2DArray : wgpu::TextureViewDimension::e2D;
        g.textureView = of(*m).view;
        kind += char('a' + int(l.texture.sampleType) * 2 + of(*m).array);
        le.push_back(l), ge.push_back(g);
    }
    auto& layout = i_->textureSets[kind];
    if (!layout) layout = i_->layoutOf(le);
    wgpu::BindGroupDescriptor d;
    d.layout = layout, d.entryCount = ge.size(), d.entries = ge.data();
    return {new WTextures{i_->device.CreateBindGroup(&d), layout}};
}
void Gpu::destroy(Buffer& b) {
    if (auto* w = static_cast<WBuffer*>(b.handle)) {
        std::erase_if(i_->groups, [&](auto& g) { return std::find(g.first.begin(), g.first.end(), b.handle) != g.first.end(); });
        i_->oldBuffers.push_back(w->buffer);
        delete w;
    }
    b = {};
}
void Gpu::destroy(Image& m) {
    if (auto* w = static_cast<WImage*>(m.handle)) i_->oldTextures.push_back(w->texture), delete w;
    m = {};
}
void Gpu::destroy(Textures& t) { delete static_cast<WTextures*>(t.handle), t = {}; }
void Gpu::destroy(Pipeline& p) { std::erase(i_->waiting, p.handle), delete static_cast<WPipeline*>(p.handle), p = {}; }
void Gpu::waitIdle() {
#ifndef __EMSCRIPTEN__
    while (i_->pending() > 0) i_->instance.ProcessEvents();
    for (auto& t : i_->timers) while (t.busy) i_->instance.ProcessEvents();
#endif
}

void Gpu::write(const Buffer& b, uint64_t at, const void* data, uint64_t bytes) {
    if (bytes) i_->queue.WriteBuffer(of(b).buffer, at, data, bytes);
}
void Gpu::write(const Image& m, const Part& p, const void* data, uint64_t bytes) {
    if (!bytes) return;
    if (bytes != uint64_t(p.width) * p.height * bytesOf(m.format)) fail("wrong size of data for an image");
    wgpu::TexelCopyTextureInfo to;
    to.texture = of(m).texture, to.mipLevel = p.mip, to.origin = {p.x, p.y, p.layer};
    wgpu::TexelCopyBufferLayout from;
    wgpu::Extent3D size{p.width, p.height, 1};
    from.bytesPerRow = p.width * bytesOf(m.format), from.rowsPerImage = p.height;
    if (m.format == Format::Bc7 || m.format == Format::Bc7S) from.bytesPerRow = p.width / 4 * 16, from.rowsPerImage = p.height / 4;
    if (m.format == Format::R16) {
        static std::vector<float> wide;
        wide.resize(bytes / 2);
        for (size_t k = 0; k < wide.size(); ++k) wide[k] = float(static_cast<const uint16_t*>(data)[k]) / 65535.0f;
        from.bytesPerRow *= 2;
        i_->queue.WriteTexture(&to, wide.data(), wide.size() * 4, &from, &size);
        return;
    }
    i_->queue.WriteTexture(&to, data, bytes, &from, &size);
}

void Gpu::remember(const std::string&) {}              // a browser does that itself
void Gpu::keep() {}
// A browser compiles its shaders anew at every visit, and Firefox on the thread that shows the pictures: all at once they were a quarter of a minute before the first one.
Pipeline Gpu::pipeline(const PipelineInfo& p) {
    Impl& i = *i_;
    if (!i.bufferSet[p.buffers]) {
        std::vector<wgpu::BindGroupLayoutEntry> e(size_t(p.buffers));
        for (size_t k = 0; k < e.size(); ++k) e[k].binding = uint32_t(k), e[k].visibility = kStages, e[k].buffer.type = wgpu::BufferBindingType::ReadOnlyStorage;
        i.bufferSet[p.buffers] = e.empty() ? i.nothing : i.layoutOf(e);
    }
    std::vector<wgpu::BindGroupLayout> sets{i.commonSet, i.bufferSet[p.buffers]};
    const int last = p.textures[1] ? 2 : p.textures[0] ? 1 : 0;
    for (int k = 0; k < last; ++k) sets.push_back(p.textures[k] ? static_cast<WTextures*>(p.textures[k].handle)->layout : i.nothing);
    std::vector<WGPUBindGroupLayout> key;
    for (auto& s : sets) key.push_back(s.Get());
    auto& layout = i.layouts[key];
    if (!layout) {
        wgpu::PipelineLayoutDescriptor d;
        d.bindGroupLayoutCount = sets.size(), d.bindGroupLayouts = sets.data();
        layout = i.device.CreatePipelineLayout(&d);
    }
    auto* w = new WPipeline{nullptr, p.buffers, p, layout};
    if (p.first) i.make(*w); else i.waiting.push_back(w);
    return {w};
}
bool Gpu::makeOne() {
    if (i_->waiting.empty()) return false;
    i_->make(*static_cast<WPipeline*>(i_->waiting.front()));
    return i_->waiting.erase(i_->waiting.begin()), true;
}
void Gpu::Impl::make(WPipeline& w) {
    const PipelineInfo& p = w.of;
    wgpu::ShaderModule m[2];
    for (int k = 0; k < (p.frag.bytes ? 2 : 1); ++k) {
        const void* text = (k ? p.frag : p.vert).code;
        if (auto& known = modules[text]; known) m[k] = known;
        else {
            wgpu::ShaderSourceWGSL s;
            s.code = static_cast<const char*>(text);
            wgpu::ShaderModuleDescriptor d;
            d.nextInChain = &s;
            m[k] = known = device.CreateShaderModule(&d);
        }
    }
    wgpu::RenderPipelineDescriptor d;
    d.layout = w.layout, d.vertex.module = m[0], d.vertex.entryPoint = "main", d.multisample.count = uint32_t(p.samples), d.primitive.frontFace = wgpu::FrontFace::CW;
    wgpu::BlendState blend;                             // premultiplied alpha
    blend.color.srcFactor = blend.alpha.srcFactor = wgpu::BlendFactor::One, blend.color.dstFactor = blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
    wgpu::ColorTargetState colour;
    colour.format = of(p.colour), colour.blend = p.blend ? &blend : nullptr;
    wgpu::FragmentState frag;
    frag.module = m[1], frag.entryPoint = "main", frag.targetCount = p.colour != Format::None, frag.targets = &colour;
    if (p.frag.bytes) d.fragment = &frag;
    wgpu::DepthStencilState depth;
    depth.format = of(p.depth), depth.depthWriteEnabled = p.write;
    depth.depthCompare = p.compare == Compare::Always ? wgpu::CompareFunction::Always : p.compare == Compare::Less ? wgpu::CompareFunction::LessEqual : p.compare == Compare::Greater ? wgpu::CompareFunction::GreaterEqual : wgpu::CompareFunction::Equal;
    depth.depthBias = int32_t(std::lround(p.bias)), depth.depthBiasSlopeScale = p.bias;     // the constant part is a whole number here
    if (p.depth != Format::None) d.depthStencil = &depth;
    w.pipeline = device.CreateRenderPipeline(&d);
}

void Gpu::frameBlock(const void* data, size_t bytes) {
    const Raw r = take(kFrameBlock, 256);
    std::memcpy(r.map, data, bytes);
    i_->frameAt = uint32_t(r.at), i_->moved = true;
}
void Gpu::pass(const Pass& p) {
    Impl& i = *i_;
    wgpu::RenderPassDescriptor d;
    wgpu::RenderPassColorAttachment col;
    wgpu::RenderPassDepthStencilAttachment dep;
    if (p.colour) {
        col.view = of(*p.colour).view, col.loadOp = wgpu::LoadOp::Clear, col.storeOp = p.resolve ? wgpu::StoreOp::Discard : wgpu::StoreOp::Store;
        if (p.resolve) col.resolveTarget = of(*p.resolve).view;
        d.colorAttachmentCount = 1, d.colorAttachments = &col;
    }
    if (p.depth) {
        dep.view = of(*p.depth).view, dep.depthLoadOp = wgpu::LoadOp::Clear, dep.depthStoreOp = p.keepDepth ? wgpu::StoreOp::Store : wgpu::StoreOp::Discard, dep.depthClearValue = p.far;
        d.depthStencilAttachment = &dep;
    }
    wgpu::PassTimestampWrites t;
    if (i.timer && i.timer->passes * 2 + 2 <= kQueries) t.querySet = i.timer->set, t.beginningOfPassWriteIndex = i.timer->passes * 2, t.endOfPassWriteIndex = i.timer->passes * 2 + 1, d.timestampWrites = &t, ++i.timer->passes;
    i.pass = i.encoder.BeginRenderPass(&d);
    if (p.wide && p.high) i.pass.SetViewport(0, 0, float(p.wide), float(p.high), 0, 1), i.pass.SetScissorRect(0, 0, p.wide, p.high);
    i.moved = true;
}
void Gpu::endPass() { i_->pass.End(), i_->pass = nullptr; }
void Gpu::use(const Pipeline& p, std::initializer_list<const Buffer*> buffers, std::initializer_list<Textures> textures) {
    Impl& i = *i_;
    auto& w = *static_cast<WPipeline*>(p.handle);
    if (!w.pipeline) i.make(w), std::erase(i.waiting, p.handle);
    if (int(buffers.size()) != w.buffers) fail("a pipeline is used with another number of buffers than it was made for");
    i.pass.SetPipeline(w.pipeline);
    if (buffers.size()) {
        std::vector<void*> key;
        for (auto* b : buffers) key.push_back(b->handle);
        auto& g = i.groups[key];
        if (!g) {
            std::vector<wgpu::BindGroupEntry> e(key.size());
            for (size_t k = 0; k < e.size(); ++k) e[k].binding = uint32_t(k), e[k].buffer = static_cast<WBuffer*>(key[k])->buffer;
            wgpu::BindGroupDescriptor d;
            d.layout = i.bufferSet[w.buffers], d.entryCount = e.size(), d.entries = e.data();
            g = i.device.CreateBindGroup(&d);
        }
        i.pass.SetBindGroup(1, g);
    } else i.pass.SetBindGroup(1, i.empty);
    uint32_t n = 2;
    for (auto& t : textures) i.pass.SetBindGroup(n++, t ? static_cast<WTextures*>(t.handle)->group : i.empty);
}
void Gpu::constants(const void* data, size_t bytes) {
    const Raw r = take(kConstants, 256);
    std::memcpy(r.map, data, bytes);
    i_->constantsAt = uint32_t(r.at), i_->moved = true;
}
// The offsets of the frame block and the constants go along with the next draw.
#define OFFSETS if (i.moved) { const uint32_t at[2] = {i.frameAt, i.constantsAt}; i.pass.SetBindGroup(0, i.common, 2, at); i.moved = false; }
void Gpu::draw(uint32_t v, uint32_t n, uint32_t fv, uint32_t fi) {
    Impl& i = *i_;
    OFFSETS
    i.pass.Draw(v, n, fv, fi);
}
void Gpu::indices(const Buffer& b, bool shorts) { i_->pass.SetIndexBuffer(of(b).buffer, shorts ? wgpu::IndexFormat::Uint16 : wgpu::IndexFormat::Uint32); }
void Gpu::drawIndexed(uint32_t c, uint32_t n, uint32_t first, int32_t v, uint32_t fi) {
    Impl& i = *i_;
    OFFSETS
    i.pass.DrawIndexed(c, n, first, v, fi);
}

std::vector<uint8_t> Gpu::readBack(const Image* one) {
    Impl& i = *i_;
    const Image& target = one ? *one : this->target;
    const uint32_t row = (target.width * 4 + 255) / 256 * 256;
    wgpu::BufferDescriptor bd;
    bd.size = uint64_t(row) * target.height, bd.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
    wgpu::Buffer b = i.device.CreateBuffer(&bd);
    wgpu::CommandEncoder e = i.device.CreateCommandEncoder();
    wgpu::TexelCopyTextureInfo from;
    from.texture = of(target).texture;
    wgpu::TexelCopyBufferInfo to;
    to.buffer = b, to.layout.bytesPerRow = row, to.layout.rowsPerImage = target.height;
    const wgpu::Extent3D size{target.width, target.height, 1};
    e.CopyTextureToBuffer(&from, &to, &size);
    wgpu::CommandBuffer c = e.Finish();
    i.queue.Submit(1, &c);
    std::vector<uint8_t> out(size_t(target.width) * target.height * 4);
    i.wait(b.MapAsync(wgpu::MapMode::Read, 0, bd.size, wgpu::CallbackMode::WaitAnyOnly, [&](wgpu::MapAsyncStatus s, wgpu::StringView m) {
        if (s != wgpu::MapAsyncStatus::Success) fail("reading the picture back", m);
        auto* p = static_cast<const uint8_t*>(b.GetConstMappedRange(0, bd.size));
        for (uint32_t y = 0; y < target.height; ++y) std::memcpy(out.data() + size_t(y) * target.width * 4, p + size_t(y) * row, size_t(target.width) * 4);
    }));
    return out;
}
