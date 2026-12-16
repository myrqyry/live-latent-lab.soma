#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>
#include <new>
#include <stdexcept>

struct PixelFrame {
    uint32_t width=0,height=0;
    // Storage dimensions may be a GPU crop within a larger logical canvas.
    uint32_t canvas_width=0,canvas_height=0,origin_x=0,origin_y=0;
    uint32_t logicalWidth()const{return canvas_width?canvas_width:width;}
    uint32_t logicalHeight()const{return canvas_height?canvas_height:height;}
    uint64_t captured_ns=0,identity=0,sequence=0;
    std::vector<uint8_t> pixels;
};

// Single graphics-lane writer; arbitrary reader threads. Only the brief
// ownership handoff is locked. Readers cannot pin more than three frames:
// under pressure the writer drops a capture rather than waiting for a slot.
class PixelSnapshots {
public:
    using Writable=std::shared_ptr<PixelFrame>;
    using Readable=std::shared_ptr<const PixelFrame>;

    Writable acquire(uint32_t w,uint32_t h){
        if(!w||!h||size_t(w)>std::numeric_limits<size_t>::max()/4/h)return {};
        const size_t bytes=size_t(w)*h*4;
        for(auto &slot:slots_){
            if(slot&&slot.use_count()!=1)continue;
            try {
                if(!slot)slot=std::make_shared<PixelFrame>();
                slot->pixels.resize(bytes);
                slot->width=w;slot->height=h;
                slot->canvas_width=slot->canvas_height=slot->origin_x=slot->origin_y=0;
                slot->captured_ns=slot->identity=slot->sequence=0;
                return slot;
            } catch(const std::bad_alloc&){return {};}
              catch(const std::length_error&){return {};}
        }
        return {};
    }

    bool publish(const Writable &frame,const std::atomic<uint64_t> &epoch,uint64_t expected){
        if(!frame)return false;
        std::lock_guard<std::mutex> lock(mutex_);
        if(epoch.load()!=expected)return false;
        current_=frame;return true;
    }

    Readable read() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return current_;
    }

    void clear(){
        std::lock_guard<std::mutex> lock(mutex_);
        current_.reset();
    }

    // Graphics lane only. Old snapshots retained by a query survive until
    // that query exits. Do not call on ordinary config invalidation.
    void release(){
        clear();
        for(auto &slot:slots_)slot.reset();
    }

private:
    std::array<Writable,3> slots_{};
    mutable std::mutex mutex_;
    Readable current_;
};
