#pragma once
/*===========================================================================
  reference-image.hpp — ReferenceStore
  ---------------------------------------------------------------------------
  Loads PNG/JPEG reference images (via stb_image) and stores them keyed by
  a user-chosen string ID.  Used by the Lua API for compare_region calls.
===========================================================================*/

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <memory>
#include <list>

struct RefImage {
    int                  width  = 0;
    int                  height = 0;
    std::vector<uint8_t> rgba;      // width * height * 4 bytes

    bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

class ReferenceStore {
public:
    // Load an image from disk, convert to RGBA, store under `id`.
    // Returns true on success.
    bool load(const std::string &id, const std::string &path);

    // Remove a previously loaded image.
    void unload(const std::string &id);

    // Pin an immutable image (empty if not found). The snapshot remains valid
    // across replacement or removal, without holding the store lock.
    std::shared_ptr<const RefImage> get(const std::string &id) const;

    std::shared_ptr<const RefImage> get_scaled(const std::string &id, int w, int h) const;

    // Scale src_image into a new RefImage of (dst_w × dst_h).
    static RefImage scale(const RefImage &src, int dst_w, int dst_h);

private:
    struct ScaledEntry {
        std::string id;
        int w,h;
        std::shared_ptr<const RefImage> image;
    };
    static constexpr size_t max_pixels = 16 * 1024 * 1024;
    static constexpr size_t cache_budget = 32 * 1024 * 1024;
    mutable std::list<ScaledEntry> scaled_;
    mutable size_t scaled_bytes_=0;
    void invalidate_scaled(const std::string &id);
    static bool valid_dimensions(int w,int h);
    mutable std::mutex store_mutex_;
    std::unordered_map<std::string, std::shared_ptr<const RefImage>> images_;
};
