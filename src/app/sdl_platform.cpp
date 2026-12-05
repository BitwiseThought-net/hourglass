#include "sdl_platform.hpp"

#ifdef HOURGLASS_WITH_SDL

#define SDL_MAIN_HANDLED  // we have our own main()
#include <SDL.h>

#include <cstdio>

namespace hg {

namespace {

class SdlPlatform : public Platform {
public:
    ~SdlPlatform() override {
        for (SDL_Texture* t : {backdrop_, overlay_, sprite_, shadow_sprite_, stream_})
            if (t) SDL_DestroyTexture(t);
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_) SDL_DestroyWindow(window_);
        if (inited_) SDL_Quit();
    }

    bool open(const DisplayCfg& cfg, const std::string& render_mode, int* w, int* h,
              std::string* error) override {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            if (error) *error = std::string("SDL_Init failed: ") + SDL_GetError();
            return false;
        }
        inited_ = true;
        Uint32 wflags = SDL_WINDOW_ALLOW_HIGHDPI;
        if (cfg.resizable) wflags |= SDL_WINDOW_RESIZABLE;
        if (cfg.fullscreen) wflags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        window_ = SDL_CreateWindow(cfg.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   cfg.width, cfg.height, wflags);
        if (!window_) {
            if (error) *error = std::string("cannot create the window: ") + SDL_GetError();
            return false;
        }
        const Uint32 vsync = cfg.vsync ? SDL_RENDERER_PRESENTVSYNC : 0;
        if (render_mode != "off") renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | vsync);
        if (!renderer_ && render_mode == "on") {
            if (error) *error = std::string("gpu.render is \"on\" but no accelerated renderer is available: ") + SDL_GetError();
            return false;
        }
        if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
        if (!renderer_) {
            if (error) *error = std::string("cannot create a renderer: ") + SDL_GetError();
            return false;
        }
        SDL_RendererInfo info;
        accelerated_ = false;
        info_name_ = "unknown";
        if (SDL_GetRendererInfo(renderer_, &info) == 0) {
            accelerated_ = (info.flags & SDL_RENDERER_ACCELERATED) != 0;
            info_name_ = info.name ? info.name : "unknown";
        }
#if SDL_VERSION_ATLEAST(2, 0, 18)
        geometry_ok_ = accelerated_;
#else
        geometry_ok_ = false;  // SDL_RenderGeometry needs SDL 2.0.18 or newer
#endif
        if (render_mode == "on" && !geometry_ok_) {
            if (error) *error = "gpu.render is \"on\" but this SDL build cannot draw batches on the GPU (needs SDL 2.0.18+ and an accelerated renderer)";
            return false;
        }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
        SDL_GetRendererOutputSize(renderer_, w, h);
        return true;
    }

    std::vector<Event> poll() override {
        std::vector<Event> out;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                out.push_back(Event::quit());
            } else if (e.type == SDL_MOUSEMOTION) {
                out.push_back(Event::mouse_move(e.motion.xrel, e.motion.yrel));
            } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN) {
                out.push_back(Event::mouse_button());
            } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                Key k = Key::None;
                switch (e.key.keysym.sym) {
                    case SDLK_ESCAPE: case SDLK_q: k = Key::Escape; break;
                    case SDLK_SPACE: case SDLK_p: k = Key::Space; break;
                    case SDLK_f: k = Key::Flip; break;
                    case SDLK_r: k = Key::Reset; break;
                    case SDLK_h: k = Key::Hud; break;
                    case SDLK_F11: k = Key::Fullscreen; break;
                    case SDLK_LEFT: k = Key::TiltLeft; break;
                    case SDLK_RIGHT: k = Key::TiltRight; break;
                    default: break;
                }
                out.push_back(Event::key_down(k));  // unmapped keys still count as input (screensaver)
            } else if (e.type == SDL_WINDOWEVENT && (e.display.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                                                     e.window.event == SDL_WINDOWEVENT_RESIZED)) {
                int w = 0, h = 0;
                SDL_GetRendererOutputSize(renderer_, &w, &h);
                if (w > 0 && h > 0) out.push_back(Event::resize(w, h));
            }
        }
        return out;
    }

    double now() const override {
        return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency());
    }
    void sleep(double seconds) override {
        if (seconds > 0) SDL_Delay(static_cast<Uint32>(seconds * 1000.0));
    }
    bool gpu_draw() const override { return geometry_ok_; }

    void present(const Framebuffer& fb) override {
        if (!stream_ || stream_w_ != fb.w || stream_h_ != fb.h) {
            if (stream_) SDL_DestroyTexture(stream_);
            stream_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, fb.w, fb.h);
            stream_w_ = fb.w;
            stream_h_ = fb.h;
        }
        if (!stream_) return;
        SDL_UpdateTexture(stream_, nullptr, fb.px.data(), fb.w * 4);
        SDL_RenderClear(renderer_);
        SDL_RenderCopy(renderer_, stream_, nullptr, nullptr);
        SDL_RenderPresent(renderer_);
    }

    void draw_layers(const LayerFrame& f) override {
#if SDL_VERSION_ATLEAST(2, 0, 18)
        ensure_sprites();
        if (f.backdrop) upload(backdrop_, bw_, bh_, *f.backdrop, f.backdrop_changed, false);
        if (f.overlay) upload(overlay_, ow_, oh_, *f.overlay, f.overlay_changed, true);
        SDL_RenderClear(renderer_);
        if (backdrop_) SDL_RenderCopy(renderer_, backdrop_, nullptr, nullptr);
        if (f.shadow_verts) geometry(shadow_sprite_, *f.shadow_verts);
        if (f.grain_verts) geometry(sprite_, *f.grain_verts);
        if (overlay_) SDL_RenderCopy(renderer_, overlay_, nullptr, nullptr);
        SDL_RenderPresent(renderer_);
#else
        (void)f;
#endif
    }

    void toggle_fullscreen() override {
        const Uint32 flags = SDL_GetWindowFlags(window_);
        SDL_SetWindowFullscreen(window_, (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    void set_fullscreen(bool f) override {
        if (window_) SDL_SetWindowFullscreen(window_, f ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    void set_window_size(int w, int h) override {
        if (window_ && w > 0 && h > 0) SDL_SetWindowSize(window_, w, h);
    }
    void set_cursor_visible(bool v) override { SDL_ShowCursor(v ? SDL_ENABLE : SDL_DISABLE); }
    void set_title(const std::string& t) override {
        if (window_) SDL_SetWindowTitle(window_, t.c_str());
    }
    void beep() override {
        std::fputc('\a', stdout);
        std::fflush(stdout);
    }
    std::string describe() const override {
        return "SDL " + info_name_ + (geometry_ok_ ? " (GPU drawing)" : accelerated_ ? " (accelerated, software layers)" : " (software)");
    }

private:
    void ensure_sprites() {
        if (sprite_) return;
        sprite_ = make_texture(Renderer::grain_sprite(32));
        shadow_sprite_ = make_texture(Renderer::shadow_sprite(32));
    }
    SDL_Texture* make_texture(const Framebuffer& fb) {
        SDL_Texture* t = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, fb.w, fb.h);
        if (!t) return nullptr;
        SDL_UpdateTexture(t, nullptr, fb.px.data(), fb.w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        return t;
    }
    void upload(SDL_Texture*& tex, int& tw, int& th, const Framebuffer& fb, bool changed, bool blend) {
        if (!tex || tw != fb.w || th != fb.h) {
            if (tex) SDL_DestroyTexture(tex);
            tex = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, fb.w, fb.h);
            if (tex) SDL_SetTextureBlendMode(tex, blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            tw = fb.w;
            th = fb.h;
            changed = true;
        }
        if (tex && changed) SDL_UpdateTexture(tex, nullptr, fb.px.data(), fb.w * 4);
    }
#if SDL_VERSION_ATLEAST(2, 0, 18)
    void geometry(SDL_Texture* tex, const std::vector<GrainVertex>& v) {
        if (v.empty() || !tex) return;
        verts_.resize(v.size());
        for (size_t i = 0; i < v.size(); ++i) {
            SDL_Vertex& o = verts_[i];
            o.position = {v[i].x, v[i].y};
            o.color = {v[i].r, v[i].g, v[i].b, v[i].a};
            o.tex_coord = {v[i].u, v[i].v};
        }
        SDL_RenderGeometry(renderer_, tex, verts_.data(), static_cast<int>(verts_.size()), nullptr, 0);
    }
    std::vector<SDL_Vertex> verts_;
#endif

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture *backdrop_ = nullptr, *overlay_ = nullptr, *sprite_ = nullptr, *shadow_sprite_ = nullptr,
                *stream_ = nullptr;
    int bw_ = 0, bh_ = 0, ow_ = 0, oh_ = 0, stream_w_ = 0, stream_h_ = 0;
    bool inited_ = false, accelerated_ = false, geometry_ok_ = false;
    std::string info_name_;
};

}  // namespace

std::unique_ptr<Platform> make_sdl_platform() { return std::make_unique<SdlPlatform>(); }
bool built_with_sdl() { return true; }

}  // namespace hg

#else  // built without SDL2

namespace hg {
std::unique_ptr<Platform> make_sdl_platform() { return nullptr; }
bool built_with_sdl() { return false; }
}  // namespace hg

#endif
