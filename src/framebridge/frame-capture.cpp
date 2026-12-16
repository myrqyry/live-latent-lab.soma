/*===========================================================================
  frame-capture.cpp
===========================================================================*/
#include "frame-capture.hpp"

#include <cstring>
#include <cmath>
#include <algorithm>

#include <obs-module.h>
#include <util/platform.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <graphics/matrix4.h>

// ────────────────────────────────────────────────────────────────────────────
// Construction / destruction
// ────────────────────────────────────────────────────────────────────────────

FrameCapture::FrameCapture()
{
    topology_signals_ = obs_get_signal_handler();
    if (topology_signals_) {
        signal_handler_connect(topology_signals_, "source_filter_add", topology_changed, this);
        signal_handler_connect(topology_signals_, "source_filter_remove", topology_changed, this);
    }
}

void FrameCapture::topology_changed(void *context, calldata_t *)
{
    static_cast<FrameCapture *>(context)->topology_epoch_.fetch_add(1);
}

void FrameCapture::disconnect_topology()
{
    if (!topology_signals_) return;
    signal_handler_disconnect(topology_signals_, "source_filter_add", topology_changed, this);
    signal_handler_disconnect(topology_signals_, "source_filter_remove", topology_changed, this);
    topology_signals_ = nullptr;
}

void FrameCapture::discover_provider(obs_source_t *source)
{
    provider_ = {};
    gpu_provider_ = {};
    if (!topology_signals_ || obs_source_get_type(source) != OBS_SOURCE_TYPE_INPUT)
        return;
    provider_.size = sizeof(provider_);
    provider_.abi = 1;
    uint8_t storage[128];
    calldata_t args;
    calldata_init_fixed(&args, storage, sizeof(storage));
    calldata_set_ptr(&args, "provider", &provider_);
    if (!proc_handler_call(obs_source_get_proc_handler(source),
                           "renderloom_revision_provider_v1", &args) ||
        provider_.size != sizeof(provider_) || provider_.abi != 1)
        provider_ = {};
    gpu_provider_.size = sizeof(gpu_provider_);
    gpu_provider_.abi = SYNAPSE_GPU_FRAME_ABI_V1;
    calldata_clear(&args);
    calldata_set_ptr(&args, "provider", &gpu_provider_);
    if (!proc_handler_call(obs_source_get_proc_handler(source), SYNAPSE_GPU_FRAME_PROC_V1, &args) ||
        gpu_provider_.size != sizeof(gpu_provider_) || gpu_provider_.abi != SYNAPSE_GPU_FRAME_ABI_V1)
        gpu_provider_ = {};
}

bool FrameCapture::has_filters(obs_source_t *source)
{
    bool found = false;
    obs_source_enum_filters(source, [](obs_source_t *, obs_source_t *, void *p) {
        *static_cast<bool *>(p) = true;
    }, &found);
    return found;
}

FrameCapture::Revision FrameCapture::read_revision(obs_source_t *source, uint64_t topology) const
{
    Revision result{};
    if (!provider_.read || topology_epoch_.load() != topology ||
        !obs_source_enabled(source) || obs_source_removed(source) ||
        gs_get_effect() || gs_get_color_space() != GS_CS_SRGB)
        return {};
    if (provider_.read(provider_.context, &result.generation, &result.revision) != 1)
        return {};
    result.topology = topology;
    return result.valid() ? result : Revision{};
}

FrameCapture::~FrameCapture()
{
    // destroy_graphics() must have been called from the graphics thread
    // before the destructor runs.
    disconnect_topology();
}

// ────────────────────────────────────────────────────────────────────────────
// Configuration setters/getters
// ────────────────────────────────────────────────────────────────────────────

void FrameCapture::set_source_name(const char *name)
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    const std::string next = name ? name : "";
    if (source_name_ == next && source_uuid_.empty()) return;
    source_uuid_.clear();
    source_name_ = next;
    cfg_region_={};
    invalidate_config();
}

void FrameCapture::set_capture_size(uint32_t w, uint32_t h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    if (cfg_width_ == w && cfg_height_ == h) return;
    cfg_width_  = w;
    cfg_height_ = h;
    cfg_region_={};
    invalidate_config();
}

void FrameCapture::set_enabled(bool enabled)
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    invalidate_config();
}

void FrameCapture::set_capture_hz(unsigned hz)
{
    if(hz>60)return;
    std::lock_guard<std::mutex> lock(cfg_mutex_);
    if(cfg_hz_==hz)return;
    cfg_hz_=hz;
    invalidate_config();
}

unsigned FrameCapture::capture_hz() const
{
    std::lock_guard<std::mutex> lock(cfg_mutex_);
    return cfg_hz_;
}

FrameCapture::Configuration FrameCapture::configuration() const
{
    std::lock_guard<std::mutex> lock(cfg_mutex_);
    return {source_name_,source_uuid_,cfg_width_,cfg_height_,enabled_,cfg_hz_};
}

bool FrameCapture::configure_uuid(const std::string &uuid,uint32_t w,uint32_t h,bool enabled,unsigned hz)
{
    return configure_region_uuid(uuid,w,h,enabled,hz,{});
}
bool FrameCapture::configure_region_uuid(const std::string &uuid,uint32_t w,uint32_t h,bool enabled,unsigned hz,Region region)
{
    if(!w || !h || uint64_t(w)*h>16*1024*1024 || hz>60)return false;
    if(region==Region{})region={0,0,w,h};
    if(!region.w||!region.h||uint64_t(region.x)+region.w>w||uint64_t(region.y)+region.h>h)return false;
    if(region.full(w,h))region={};
    std::lock_guard<std::mutex> lock(cfg_mutex_);
    if(source_uuid_==uuid && source_name_.empty() && cfg_width_==w &&
       cfg_height_==h && enabled_==enabled && cfg_hz_==hz && cfg_region_==region)return true;
    source_uuid_=uuid;source_name_.clear();cfg_width_=w;cfg_height_=h;
    enabled_=enabled;cfg_hz_=hz;cfg_region_=region;
    invalidate_config();
    return true;
}

void FrameCapture::invalidate_config()
{
    config_epoch_.fetch_add(1);
    identity_epoch_.fetch_add(1);
    clear_ready_flag();
}

void FrameCapture::reset_identity()
{
    identity_epoch_.fetch_add(1);
    if (capture_owner_) obs_weak_source_release(capture_owner_);
    capture_owner_ = nullptr;
    capture_epoch_ = 0;
    last_stage_ns_ = last_mapped_ns_ = 0;
    source_width_ = source_height_ = 0;
    phase_ = CapturePhase::IDLE;
    provider_ = {};
    gpu_provider_ = {};
    staged_revision_ = published_revision_ = {};
    staged_gpu_topology_ = 0;
}

void FrameCapture::clear_ready_flag()
{
    snapshots_.clear();
}

std::string FrameCapture::source_name() const
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    return source_name_;
}

uint32_t FrameCapture::capture_width() const
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    return cfg_width_;
}

uint32_t FrameCapture::capture_height() const
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    return cfg_height_;
}

bool FrameCapture::is_enabled() const
{
    std::lock_guard<std::mutex> lk(cfg_mutex_);
    return enabled_;
}

// ────────────────────────────────────────────────────────────────────────────
// Pixel queries (read side, any thread)
// ────────────────────────────────────────────────────────────────────────────

bool FrameCapture::get_size(uint32_t &out_w, uint32_t &out_h) const
{
    const auto frame=snapshots_.read();
    if (!frame) return false;
    out_w = frame->width;
    out_h = frame->height;
    return true;
}

bool FrameCapture::get_buffer(std::vector<uint8_t> &out_rgba,
                              uint32_t &out_w, uint32_t &out_h) const
{
    const auto frame=snapshots_.read();
    if (!frame) return false;
    out_rgba = frame->pixels;
    out_w    = frame->width;
    out_h    = frame->height;
    return true;
}

bool FrameCapture::get_pixel(int x, int y,
                             uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &a) const
{
    const auto frame=snapshots_.read();
    if (!frame || x < 0 || y < 0
        || (uint32_t)x >= frame->width || (uint32_t)y >= frame->height)
        return false;

    const size_t offset = ((size_t)y * frame->width + x) * 4;
    r = frame->pixels[offset];
    g = frame->pixels[offset + 1];
    b = frame->pixels[offset + 2];
    a = frame->pixels[offset + 3];
    return true;
}

bool FrameCapture::avg_color(int x, int y, int w, int h,
                             uint8_t &r, uint8_t &g, uint8_t &b) const
{
    const auto frame=snapshots_.read();
    if (!frame || w <= 0 || h <= 0
        || x < 0 || y < 0
        || uint64_t(x) + uint64_t(w) > frame->width
        || uint64_t(y) + uint64_t(h) > frame->height
        || uint64_t(y)+uint64_t(h)>INT32_MAX)
        return false;

    uint64_t sr = 0, sg = 0, sb = 0;
    for (int row = y; row < y + h; ++row) {
        const uint8_t *p = frame->pixels.data() + ((size_t)row * frame->width + x) * 4;
        for (int col = 0; col < w; ++col, p += 4) {
            sr += p[0];
            sg += p[1];
            sb += p[2];
        }
    }
    uint64_t n = (uint64_t)w * h;
    r = (uint8_t)(sr / n);
    g = (uint8_t)(sg / n);
    b = (uint8_t)(sb / n);
    return true;
}

bool FrameCapture::region_matches_color(int x, int y, int w, int h,
                                        uint8_t tr, uint8_t tg, uint8_t tb,
                                        int tolerance) const
{
    const auto frame=snapshots_.read();
    if (!frame || w <= 0 || h <= 0
        || x < 0 || y < 0
        || uint64_t(x) + uint64_t(w) > frame->width
        || uint64_t(y) + uint64_t(h) > frame->height
        || uint64_t(y)+uint64_t(h)>INT32_MAX)
        return false;

    for (int row = y; row < y + h; ++row) {
        const uint8_t *p = frame->pixels.data() + ((size_t)row * frame->width + x) * 4;
        for (int col = 0; col < w; ++col, p += 4) {
            if (std::abs((int)p[0] - (int)tr) > tolerance) return false;
            if (std::abs((int)p[1] - (int)tg) > tolerance) return false;
            if (std::abs((int)p[2] - (int)tb) > tolerance) return false;
        }
    }
    return true;
}

float FrameCapture::compare_region_mae(int x, int y, int w, int h,
                                       const uint8_t *ref_rgba,
                                       int ref_w, int ref_h) const
{
    return compare_region_impl(x,y,w,h,ref_rgba,ref_w,ref_h,false);
}
float FrameCapture::compare_region_masked_mae(int x,int y,int w,int h,const uint8_t *ref,int ref_w,int ref_h) const
{
    return compare_region_impl(x,y,w,h,ref,ref_w,ref_h,true);
}
float FrameCapture::compare_region_impl(int x,int y,int w,int h,const uint8_t *ref_rgba,int ref_w,int ref_h,bool masked) const
{
    // ref_rgba is expected to have been scaled to w×h by the caller.
    const auto frame=snapshots_.read();
    if (!frame || w <= 0 || h <= 0
        || x < 0 || y < 0
        || uint64_t(x) + uint64_t(w) > frame->width
        || uint64_t(y) + uint64_t(h) > frame->height
        || uint64_t(y)+uint64_t(h)>INT32_MAX
        || !ref_rgba || ref_w!=w || ref_h!=h)
        return masked?-1.f:0.f;

    uint64_t total_err = 0, count=0;
    for (int row = 0; row < h; ++row) {
        const uint8_t *src = frame->pixels.data()
                             + ((size_t)(y + row) * frame->width + x) * 4;
        const uint8_t *ref = ref_rgba + (size_t)row * w * 4;
        for (int col = 0; col < w; ++col, src += 4, ref += 4) {
            if(masked && ref[3]<128)continue;
            ++count;
            total_err += (uint64_t)std::abs((int)src[0] - (int)ref[0]);
            total_err += (uint64_t)std::abs((int)src[1] - (int)ref[1]);
            total_err += (uint64_t)std::abs((int)src[2] - (int)ref[2]);
            // Alpha is a mask only in opt-in mode, never an RGB channel.
        }
    }

    // MAE per channel, normalise to [0..1], invert so 1=identical
    if(!count)return -1.f;
    double mae  = (double)total_err / (double(count) * 3);
    double sim  = 1.0 - (mae / 255.0);
    return (float)std::max(0.0, std::min(1.0, sim));
}

// ────────────────────────────────────────────────────────────────────────────
// Graphics-thread helpers
// ────────────────────────────────────────────────────────────────────────────

void FrameCapture::ensure_resources(uint32_t w, uint32_t h,Region region)
{
    // Must be called from the graphics thread (inside obs_enter_graphics).
    if (texrender_ && res_width_ == w && res_height_ == h &&
        stage_width_==region.w&&stage_height_==region.h)
        return;  // already have the right size

    release_resources();
    snapshots_.release();
    texrender_    = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    stagesurface_ = gs_stagesurface_create(region.w,region.h,GS_RGBA);
    if(!region.full(w,h))crop_texture_=gs_texture_create(region.w,region.h,GS_RGBA,1,nullptr,0);
    if (!texrender_ || !stagesurface_ || (!region.full(w,h)&&!crop_texture_)) {
        blog(LOG_WARNING,
             "[obs-framebridge] Failed to allocate capture resources for %ux%u",
             w, h);
        release_resources();
        return;
    }
    res_width_    = w;
    res_height_   = h;
    stage_width_=region.w;stage_height_=region.h;
}

void FrameCapture::release_resources()
{
    // Must be called from the graphics thread.
    if(crop_texture_){gs_texture_destroy(crop_texture_);crop_texture_=nullptr;}
    stage_width_=stage_height_=0;
    if (stagesurface_) {
        gs_stagesurface_destroy(stagesurface_);
        stagesurface_ = nullptr;
    }
    if (texrender_) {
        gs_texrender_destroy(texrender_);
        texrender_ = nullptr;
    }
    res_width_  = 0;
    res_height_ = 0;
    phase_      = CapturePhase::IDLE;
    staged_revision_ = published_revision_ = {};
    staged_gpu_topology_ = 0;
}

bool FrameCapture::map_staged_frame(uint32_t canvas_w,uint32_t canvas_h,Region region,uint64_t epoch)
{
    // Reserve a free bounded slot before mapping. A slow reader cannot
    // make capture wait for its scan or copy; drop if all slots are pinned.
    if (!stagesurface_ || config_epoch_.load()!=epoch) return false;
    const auto w=region.w,h=region.h;
    auto frame=snapshots_.acquire(w,h);
    if(!frame){dropped_.fetch_add(1);return false;}

    uint8_t *gpu_data=nullptr;
    uint32_t linesize=0;
    if (!gs_stagesurface_map(stagesurface_, &gpu_data, &linesize))
        return false;
    const bool valid=gpu_data && uint64_t(linesize)>=uint64_t(w)*4;
    if(valid)
        for(uint32_t row=0;row<h;++row)
            memcpy(frame->pixels.data()+size_t(row)*w*4,
                   gpu_data+size_t(row)*linesize,size_t(w)*4);
    gs_stagesurface_unmap(stagesurface_);
    if(valid)transfer_bytes_.fetch_add(uint64_t(w)*h*4);
    frame->canvas_width=canvas_w;frame->canvas_height=canvas_h;
    frame->origin_x=region.x;frame->origin_y=region.y;
    frame->captured_ns=last_stage_ns_;
    frame->identity=identity_epoch_.load();
    frame->sequence=publications_.load()+1;
    const bool published=valid&&snapshots_.publish(frame,config_epoch_,epoch);
    if(published){publications_.fetch_add(1);last_mapped_ns_=frame->captured_ns;}
    return published;
}

// ────────────────────────────────────────────────────────────────────────────
// Main tick — called from the OBS video/render thread each frame
// ────────────────────────────────────────────────────────────────────────────

void FrameCapture::tick()
{
    // Snapshot config quickly so we don't hold cfg_mutex_ across graphics ops
    std::string sname,uuid;
    uint32_t    cap_w, cap_h;
    Region region;
    unsigned hz;
    bool        en;
    uint64_t epoch;
    {
        std::lock_guard<std::mutex> lk(cfg_mutex_);
        sname = source_name_;
        uuid = source_uuid_;
        cap_w = cfg_width_;
        cap_h = cfg_height_;
        region=cfg_region_;
        en    = enabled_;
        hz = cfg_hz_;
        epoch = config_epoch_.load();
    }

    if(region==Region{})region={0,0,cap_w,cap_h};
    obs_source_t *source = !en ? nullptr : !uuid.empty() ?
        obs_get_source_by_uuid(uuid.c_str()) : !sname.empty() ?
        obs_get_source_by_name(sname.c_str()) : nullptr;
    uint32_t src_w = source ? obs_source_get_width(source) : 0;
    uint32_t src_h = source ? obs_source_get_height(source) : 0;
    if (!source || obs_source_removed(source) || !src_w || !src_h ||
        config_epoch_.load() != epoch) {
        if(!capture_owner_ && !texrender_ && !stagesurface_){
            if(source)obs_source_release(source);
            return;
        }
        obs_enter_graphics();
        reset_identity();
        release_resources();
        snapshots_.release();
        obs_leave_graphics();
        if (source) obs_source_release(source);
        return;
    }

    auto *owner = obs_source_get_weak_source(source);
    if (owner != capture_owner_ || epoch != capture_epoch_ ||
        src_w != source_width_ || src_h != source_height_) {
        reset_identity();
        capture_owner_ = owner;
        capture_epoch_ = epoch;
        source_width_ = src_w;
        source_height_ = src_h;
        clear_ready_flag();
        discover_provider(source);
    } else {
        obs_weak_source_release(owner);
    }

    const auto now=os_gettime_ns();
    const bool due=!hz || !last_stage_ns_ || now-last_stage_ns_>=1000000000ULL/hz;
    // Always check identity, and map pending stages on the next video
    // tick even when the next render is not due yet.
    if(!due && phase_==CapturePhase::IDLE){
        obs_source_release(source);
        return;
    }

    // Enumeration locks OBS's filter inventory. Never take that lock while
    // holding graphics ownership. The global mutation epoch also rejects
    // add/remove cycles between the two inventories.
    const auto topology = topology_epoch_.load();
    const bool direct = (provider_.read || gpu_provider_.visit) && !has_filters(source);
    const bool eligible = provider_.read && direct;
    obs_enter_graphics();
    ensure_resources(cap_w, cap_h,region);
    if (!texrender_ || !stagesurface_) {
        obs_leave_graphics();
        obs_source_release(source);
        clear_ready_flag();
        return;
    }

    if (phase_ == CapturePhase::STAGED) {
        const bool valid_gpu_stage = !staged_gpu_topology_ ||
            (direct && staged_gpu_topology_ == topology && topology_epoch_.load()==topology &&
             obs_source_enabled(source) && !obs_source_removed(source));
        if(valid_gpu_stage){
            published_revision_ = map_staged_frame(cap_w, cap_h,region,epoch)
                ? staged_revision_ : Revision{};
            if(staged_gpu_topology_ && topology_epoch_.load()!=topology){
                published_revision_={};clear_ready_flag();
            }
        }else{
            published_revision_={};clear_ready_flag();
        }
        phase_ = CapturePhase::IDLE;
        staged_revision_ = {};
        staged_gpu_topology_ = 0;
    }

    if(!due){
        obs_leave_graphics();
        obs_source_release(source);
        return;
    }
    last_stage_ns_=now;
    const auto before = eligible ? read_revision(source, topology) : Revision{};
    if (before.valid() && before == published_revision_ &&
        config_epoch_.load() == epoch &&
        (!watcher_sampling_.load() || (last_mapped_ns_ && now-last_mapped_ns_<500000000ULL))) {
        obs_leave_graphics();
        obs_source_release(source);
        return;
    }
    // Once certification is lost, normal capture resumes. Only the next
    // successfully mapped, independently validated stage can certify reuse.
    published_revision_ = {};

    // Borrow only a completed native-size texture in the same graphics
    // context. Stage into our own surface while the provider owns it.
    // Never keep its texture pointer or use it as a tick-stable revision.
    if (region.full(cap_w,cap_h) && direct && gpu_provider_.visit && cap_w == src_w && cap_h == src_h &&
        topology_epoch_.load() == topology && obs_source_enabled(source) &&
        !obs_source_removed(source) && !gs_get_effect() &&
        gs_get_color_space() == GS_CS_SRGB) {
        struct Stage {gs_stagesurf_t *surface; uint32_t w,h; bool staged;};
        Stage stage{stagesurface_,cap_w,cap_h,false};
        const int ok=gpu_provider_.visit(gpu_provider_.context,
            [](void *opaque,const synapse_gpu_frame_v1 *frame)->int {
                auto &s=*static_cast<Stage*>(opaque);
                if(s.staged || !frame || frame->size!=sizeof(*frame) ||
                   frame->abi!=SYNAPSE_GPU_FRAME_ABI_V1 || !frame->texture ||
                   !frame->sequence || !frame->published_ns ||
                   frame->width!=s.w || frame->height!=s.h ||
                   gs_texture_get_width(frame->texture)!=s.w ||
                   gs_texture_get_height(frame->texture)!=s.h ||
                   gs_texture_get_color_format(frame->texture)!=GS_RGBA) return 0;
                gs_stage_texture(s.surface,frame->texture);s.staged=true;return 1;
            },&stage);
        if(stage.staged){
            obs_leave_graphics();
            if(ok==1 && !has_filters(source) && topology_epoch_.load()==topology &&
               config_epoch_.load()==epoch && obs_source_enabled(source) && !obs_source_removed(source))
                {phase_=CapturePhase::STAGED;staged_gpu_topology_=topology;}
            else {phase_=CapturePhase::IDLE;staged_gpu_topology_=0;clear_ready_flag();}
            obs_source_release(source);return;
        }
    }

    gs_texrender_reset(texrender_);
    bool rendered = false;

    if (gs_texrender_begin(texrender_, cap_w, cap_h)) {
        struct vec4 bg;
        vec4_zero(&bg);
        gs_clear(GS_CLEAR_COLOR, &bg, 0.0f, 0);

        // Orthographic projection that maps source pixels into cap_w × cap_h
        gs_ortho(0.0f, (float)src_w, 0.0f, (float)src_h, -100.0f, 100.0f);
        gs_set_viewport(0, 0, (int)cap_w, (int)cap_h);

        gs_blend_state_push();
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        obs_source_video_render(source);
        gs_blend_state_pop();

        gs_texrender_end(texrender_);
        rendered = true;
    }

    // Stage the rendered texture so it can be mapped to CPU on the next tick
    if (rendered) {
        gs_texture_t *texture = gs_texrender_get_texture(texrender_);
        if (texture) {
            if(crop_texture_){
                // Copy the exact rectangle on the GPU. Only the smaller
                // texture is staged; the logical source render is unchanged.
                gs_copy_texture_region(crop_texture_,0,0,texture,region.x,region.y,region.w,region.h);
                texture=crop_texture_;
            }
            gs_stage_texture(stagesurface_, texture);
            phase_ = CapturePhase::STAGED;
        } else {
            phase_ = CapturePhase::IDLE;
            clear_ready_flag();
        }
    } else {
        phase_ = CapturePhase::IDLE;
    }

    const auto after = before.valid() ? read_revision(source, topology) : Revision{};
    obs_leave_graphics();
    if (phase_ == CapturePhase::STAGED && before.valid() && before == after &&
        !has_filters(source) && topology_epoch_.load() == topology &&
        config_epoch_.load() == epoch)
        staged_revision_ = before;
    obs_source_release(source);
}

// ────────────────────────────────────────────────────────────────────────────
// Cleanup — must be called from the graphics thread before destruction
// ────────────────────────────────────────────────────────────────────────────

void FrameCapture::destroy_graphics()
{
    obs_enter_graphics();
    reset_identity();
    release_resources();
    snapshots_.release();
    obs_leave_graphics();
    disconnect_topology();
}
