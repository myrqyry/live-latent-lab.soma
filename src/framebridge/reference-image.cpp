/*===========================================================================
  reference-image.cpp
===========================================================================*/

// Instantiate stb_image here (single-TU include of the implementation)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#include "stb/stb_image.h"

#include "reference-image.hpp"
#include <obs-module.h>  // blog()

#include <cstring>
#include <cmath>
#include <algorithm>

// ────────────────────────────────────────────────────────────────────────────
// Load / unload
// ────────────────────────────────────────────────────────────────────────────

bool ReferenceStore::load(const std::string &id, const std::string &path)
{
    if (id.empty() || path.empty()) return false;

    int w = 0, h = 0, channels = 0;
    if (!stbi_info(path.c_str(), &w, &h, &channels) || !valid_dimensions(w,h))
        return false;
    // Force 4-channel RGBA output
    unsigned char *data = stbi_load(path.c_str(), &w, &h, &channels, 4);
    if (!data) {
        blog(LOG_WARNING,
             "[obs-framebridge] Failed to load reference image '%s': %s",
             path.c_str(), stbi_failure_reason());
        return false;
    }

    if (!valid_dimensions(w,h)) { stbi_image_free(data); return false; }
    RefImage img;
    img.width  = w;
    img.height = h;
    img.rgba.assign(data, data + (size_t)w * h * 4);
    stbi_image_free(data);

    auto snapshot = std::make_shared<const RefImage>(std::move(img));
    {
        std::lock_guard<std::mutex> lk(store_mutex_);
        invalidate_scaled(id);
        images_[id] = std::move(snapshot);
    }

    blog(LOG_INFO,
         "[obs-framebridge] Loaded reference image '%s' from '%s' (%d×%d)",
         id.c_str(), path.c_str(), w, h);
    return true;
}

void ReferenceStore::unload(const std::string &id)
{
    std::lock_guard<std::mutex> lk(store_mutex_);
    invalidate_scaled(id);
    images_.erase(id);
    blog(LOG_INFO, "[obs-framebridge] Unloaded reference image '%s'", id.c_str());
}

std::shared_ptr<const RefImage> ReferenceStore::get(const std::string &id) const
{
    std::lock_guard<std::mutex> lk(store_mutex_);
    auto it = images_.find(id);
    return (it != images_.end()) ? it->second : nullptr;
}

// ────────────────────────────────────────────────────────────────────────────
// Scale helper — bilinear downsample/upsample to dst_w × dst_h
// ────────────────────────────────────────────────────────────────────────────

bool ReferenceStore::valid_dimensions(int w,int h)
{
    return w>0 && h>0 && size_t(w)<=max_pixels/size_t(h);
}

void ReferenceStore::invalidate_scaled(const std::string &id)
{
    for(auto it=scaled_.begin();it!=scaled_.end();){
        if(it->id==id){
            scaled_bytes_-=it->image->rgba.size();
            it=scaled_.erase(it);
        }else ++it;
    }
}

std::shared_ptr<const RefImage> ReferenceStore::get_scaled(const std::string &id,int w,int h) const
{
    if(!valid_dimensions(w,h))return {};
    std::shared_ptr<const RefImage> original;
    auto lookup=[&]() -> std::shared_ptr<const RefImage> {
        for(auto it=scaled_.begin();it!=scaled_.end();++it){
            if(it->id==id && it->w==w && it->h==h){
                auto result=it->image;
                scaled_.splice(scaled_.begin(),scaled_,it);
                return result;
            }
        }
        return {};
    };
    {
        std::lock_guard<std::mutex> lock(store_mutex_);
        const auto it=images_.find(id);
        if(it==images_.end())return {};
        original=it->second;
        if(original->width==w && original->height==h)return original;
        if(auto cached=lookup())return cached;
    }
    // Expensive scaling happens outside the store lock. A concurrent
    // replacement must not insert an old generation into the cache.
    auto result=std::make_shared<const RefImage>(scale(*original,w,h));
    if(!result->valid())return {};
    std::lock_guard<std::mutex> lock(store_mutex_);
    const auto it=images_.find(id);
    if(it==images_.end() || it->second!=original)return result;
    if(auto cached=lookup())return cached;
    const size_t bytes=result->rgba.size();
    if(bytes>cache_budget)return result;
    while(!scaled_.empty() && (scaled_.size()>=32 || scaled_bytes_>cache_budget-bytes)){
        scaled_bytes_-=scaled_.back().image->rgba.size();
        scaled_.pop_back();
    }
    scaled_.push_front({id,w,h,result});
    scaled_bytes_+=bytes;
    return result;
}

RefImage ReferenceStore::scale(const RefImage &src, int dst_w, int dst_h)
{
    RefImage dst;
    if (!src.valid() || !valid_dimensions(src.width,src.height) ||
        src.rgba.size()!=size_t(src.width)*src.height*4 || !valid_dimensions(dst_w,dst_h)) return dst;

    dst.width  = dst_w;
    dst.height = dst_h;
    dst.rgba.resize((size_t)dst_w * dst_h * 4);

    float x_ratio = (float)src.width  / (float)dst_w;
    float y_ratio = (float)src.height / (float)dst_h;

    for (int dy = 0; dy < dst_h; ++dy) {
        float sy_f = (dy + 0.5f) * y_ratio - 0.5f;
        int   sy0  = std::max(0, (int)sy_f);
        int   sy1  = std::min(src.height - 1, sy0 + 1);
        float wy   = sy_f - (float)sy0;
        if (wy < 0.0f) wy = 0.0f;

        for (int dx = 0; dx < dst_w; ++dx) {
            float sx_f = (dx + 0.5f) * x_ratio - 0.5f;
            int   sx0  = std::max(0, (int)sx_f);
            int   sx1  = std::min(src.width - 1, sx0 + 1);
            float wx   = sx_f - (float)sx0;
            if (wx < 0.0f) wx = 0.0f;

            uint8_t *out = dst.rgba.data() + ((size_t)dy * dst_w + dx) * 4;

            const uint8_t *p00 = src.rgba.data() + ((size_t)sy0 * src.width + sx0) * 4;
            const uint8_t *p01 = src.rgba.data() + ((size_t)sy0 * src.width + sx1) * 4;
            const uint8_t *p10 = src.rgba.data() + ((size_t)sy1 * src.width + sx0) * 4;
            const uint8_t *p11 = src.rgba.data() + ((size_t)sy1 * src.width + sx1) * 4;

            for (int c = 0; c < 4; ++c) {
                float v = (float)p00[c] * (1.0f - wx) * (1.0f - wy)
                        + (float)p01[c] *         wx  * (1.0f - wy)
                        + (float)p10[c] * (1.0f - wx) *         wy
                        + (float)p11[c] *         wx  *         wy;
                out[c] = (uint8_t)std::max(0.0f, std::min(255.0f, v));
            }
        }
    }

    return dst;
}
