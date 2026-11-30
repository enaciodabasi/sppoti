#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <list>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/cache/accent_color.hpp"
#include "core/types.hpp"

struct sqlite3;

namespace sppoti::core {

struct CachedImage {
    std::vector<uint8_t> bytes{};
    RgbColor accent_color{kDefaultAccentColor};
};

class ImageCache {
public:
    using FetchFn = std::function<std::expected<std::vector<uint8_t>, AppError>(std::string_view)>;

    ImageCache(std::filesystem::path cache_dir, FetchFn fetch_fn,
               size_t max_disk_bytes = 256ull * 1024 * 1024,
               size_t max_mem_bytes = 2ull * 1024 * 1024, size_t worker_count = 2);
    ~ImageCache();
    ImageCache(const ImageCache&) = delete;
    ImageCache& operator=(const ImageCache&) = delete;

    std::future<std::expected<CachedImage, AppError>> get_async(std::string url);
    size_t disk_usage_bytes() const;
    void cancel();

private:
    using Promise = std::promise<std::expected<CachedImage, AppError>>;
    using LruList = std::list<std::pair<std::string, CachedImage>>;
    void worker_loop();
    std::optional<CachedImage> try_load_disk(const std::string& key);
    void save_disk(const std::string& key, const CachedImage& img);
    void put_mem(const std::string& key, const CachedImage& img);

    std::filesystem::path cache_dir_;
    FetchFn fetch_fn_;
    size_t max_disk_bytes_, max_mem_bytes_;
    mutable std::mutex db_mutex_;
    sqlite3* index_db_{nullptr};
    int64_t access_seq_{0};
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stopping_{false};
    LruList mem_lru_;
    std::unordered_map<std::string, LruList::iterator> mem_map_;
    size_t mem_bytes_{0};
    std::unordered_map<std::string, std::vector<Promise>> in_flight_;
    std::queue<std::pair<std::string, std::string>> queue_;
    std::vector<std::thread> workers_;
};

}  // namespace sppoti::core
