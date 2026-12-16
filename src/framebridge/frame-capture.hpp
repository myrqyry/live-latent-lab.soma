#pragma once
/*===========================================================================
  frame-capture.hpp — FrameCapture
  ---------------------------------------------------------------------------
  Manages per-frame GPU→CPU pixel capture of a named OBS source or scene.

  Thread model
  ────────────
  • write side  : OBS video/render thread (tick callback)
  • read side   : any thread (Lua scripting, UI)
  Short ownership handoffs and configuration use separate mutexes;
  pixel scans pin immutable bounded snapshots.
===========================================================================*/

#include <cstdint>
#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include "revision-abi.hpp"
#include "gpu_frame_v1.h"
#include "pixel-snapshot.hpp"

#include <obs-module.h>
#include <graphics/graphics.h>

enum class CapturePhase { IDLE, STAGED };

class FrameCapture {
public:
    FrameCapture();
    ~FrameCapture();

    // ── Configuration (thread-safe) ──────────────────────────────────────
    void set_source_name(const char *name);
    void set_capture_size(uint32_t width, uint32_t height);
    void set_enabled(bool enabled);
    void set_capture_hz(unsigned hz); // 0 retains every-video-tick legacy behavior
    unsigned capture_hz() const;
    struct Configuration {
        std::string name,uuid;
        uint32_t width,height;
        bool enabled;
        unsigned hz;
    };
    Configuration configuration() const;
    bool configure_uuid(const std::string &uuid,uint32_t w,uint32_t h,bool enabled,unsigned hz);
    struct Region {
        uint32_t x=0,y=0,w=0,h=0;
        bool operator==(const Region &r)const{return x==r.x&&y==r.y&&w==r.w&&h==r.h;}
        bool full(uint32_t width,uint32_t height)const{return !x&&!y&&w==width&&h==height;}
    };
    // Only independent watcher lanes use cropped storage.
    bool configure_region_uuid(const std::string &uuid,uint32_t w,uint32_t h,bool enabled,unsigned hz,Region region);
    PixelSnapshots::Readable snapshot() const {return snapshots_.read();}
    uint64_t identity_epoch() const {return identity_epoch_.load();}
    uint64_t publications() const {return publications_.load();}
    void set_watcher_sampling(bool enabled){watcher_sampling_.store(enabled);}
    uint64_t dropped() const {return dropped_.load();}
    uint64_t transfer_bytes() const {return transfer_bytes_.load();}

    std::string source_name() const;
    uint32_t    capture_width()  const;
    uint32_t    capture_height() const;
    bool        is_enabled()     const;

    // ── Pixel queries (thread-safe, operate on last complete frame) ───────
    bool get_size(uint32_t &out_w, uint32_t &out_h) const;

    // Returns false if (x,y) is out of bounds or no frame is available yet.
    bool get_pixel(int x, int y,
                   uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &a) const;

    // Average colour of a rectangular region.
    bool avg_color(int x, int y, int w, int h,
                   uint8_t &r, uint8_t &g, uint8_t &b) const;

    // True if every pixel in region is within `tolerance` of (tr,tg,tb).
    bool region_matches_color(int x, int y, int w, int h,
                              uint8_t tr, uint8_t tg, uint8_t tb,
                              int tolerance) const;

    // Mean-Absolute-Error similarity [0=no match … 1=identical] against
    // a reference RGBA block (already scaled to w×h by the caller).
    float compare_region_mae(int x, int y, int w, int h,
                             const uint8_t *ref_rgba, int ref_w, int ref_h) const;

    // Opt-in alpha mask: ignore reference alpha <128. Empty/invalid mask
    // returns -1, distinct from a valid zero similarity.
    float compare_region_masked_mae(int x,int y,int w,int h,const uint8_t *ref,int ref_w,int ref_h) const;

    // Copy the whole RGBA pixel buffer to out_rgba.
    // Returns false if no frame is available yet.
    bool get_buffer(std::vector<uint8_t> &out_rgba,
                    uint32_t &out_w, uint32_t &out_h) const;

    // ── Called from the video/render tick callback ────────────────────────
    void tick();

    // ── Called from obs_module_unload (graphics thread) ──────────────────
    void destroy_graphics();

private:
    // Configuration — protected by cfg_mutex_
    mutable std::mutex cfg_mutex_;
    std::string  source_name_,source_uuid_;
    uint32_t     cfg_width_  = 1920;
    uint32_t     cfg_height_ = 1080;
    bool         enabled_    = true;
    unsigned cfg_hz_ = 0;
    Region cfg_region_{};
    std::atomic<uint64_t> config_epoch_{1};
    void invalidate_config();

    // Bounded immutable snapshots; readers pin a frame without holding
    // a mutex while scanning/copying pixels.
    PixelSnapshots snapshots_;
    std::atomic<uint64_t> identity_epoch_{1};
    std::atomic<uint64_t> publications_{0},dropped_{0},transfer_bytes_{0};

    // Graphics resources — only accessed from the graphics thread
    gs_texrender_t  *texrender_    = nullptr;
    gs_stagesurf_t  *stagesurface_ = nullptr;
    gs_texture_t *crop_texture_ = nullptr;
    uint32_t stage_width_=0,stage_height_=0;
    uint32_t          res_width_     = 0;
    uint32_t          res_height_    = 0;
    CapturePhase      phase_         = CapturePhase::IDLE;
    obs_weak_source_t *capture_owner_ = nullptr;
    uint64_t capture_epoch_ = 0;
    uint64_t last_stage_ns_ = 0,last_mapped_ns_=0;
    std::atomic<bool> watcher_sampling_{false};
    uint32_t source_width_ = 0, source_height_ = 0;
    void reset_identity();

    struct Revision {
        uint64_t generation = 0, revision = 0, topology = 0;
        bool valid() const { return generation && revision && topology; }
        bool operator==(const Revision &other) const {
            return generation == other.generation && revision == other.revision &&
                   topology == other.topology;
        }
    };
    renderloom_revision_provider_v1 provider_{};
    synapse_gpu_frame_provider_v1 gpu_provider_{};
    Revision staged_revision_{}, published_revision_{};
    uint64_t staged_gpu_topology_ = 0;
    signal_handler_t *topology_signals_ = nullptr;
    std::atomic<uint64_t> topology_epoch_{1};
    static void topology_changed(void *context, calldata_t *);
    void disconnect_topology();
    void discover_provider(obs_source_t *source);
    Revision read_revision(obs_source_t *source, uint64_t topology) const;
    static bool has_filters(obs_source_t *source);

    void ensure_resources(uint32_t w, uint32_t h,Region region);
    void release_resources();
    bool map_staged_frame(uint32_t w, uint32_t h, Region region,uint64_t epoch);
    void clear_ready_flag();
    float compare_region_impl(int x,int y,int w,int h,const uint8_t *ref,int ref_w,int ref_h,bool masked) const;
};
