#include "core/cache/image_cache.hpp"

#include <openssl/evp.h>
#include <sqlite3.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <utility>

namespace sppoti::core {
namespace {

struct StmtDel {
    void operator()(sqlite3_stmt* s) const noexcept {
        if (s) sqlite3_finalize(s);
    }
};
using Stmt = std::unique_ptr<sqlite3_stmt, StmtDel>;

Stmt prep(sqlite3* db, const char* sql) {
    sqlite3_stmt* s = nullptr;
    return sqlite3_prepare_v2(db, sql, -1, &s, nullptr) == SQLITE_OK ? Stmt(s) : Stmt{};
}
int bind_v(sqlite3_stmt* s, int i, std::string_view v) {
    return sqlite3_bind_text(s, i, v.empty() ? "" : v.data(), int(v.size()), SQLITE_TRANSIENT);
}
int bind_v(sqlite3_stmt* s, int i, int64_t v) { return sqlite3_bind_int64(s, i, v); }
template <typename... A>
void run_sql(sqlite3* db, const char* sql, const A&... a) {
    if (auto s = prep(db, sql)) {
        int i = 1;
        if (((bind_v(s.get(), i++, a) == SQLITE_OK) && ...)) sqlite3_step(s.get());
    }
}
int64_t query_i64(sqlite3* db, const char* sql) {
    if (auto s = prep(db, sql))
        if (sqlite3_step(s.get()) == SQLITE_ROW) return sqlite3_column_int64(s.get(), 0);
    return 0;
}
std::string sha256_hex(std::string_view in) {
    unsigned char h[32]{};
    unsigned int len = 0;
    EVP_Digest(in.data(), in.size(), h, &len, EVP_sha256(), nullptr);
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < 32; ++i) out[i * 2] = kHex[h[i] >> 4], out[i * 2 + 1] = kHex[h[i] & 0xf];
    return out;
}

}  // namespace

ImageCache::ImageCache(std::filesystem::path cache_dir, FetchFn fetch_fn, size_t max_disk_bytes,
                       size_t max_mem_bytes, size_t worker_count)
    : cache_dir_(std::move(cache_dir)),
      fetch_fn_(std::move(fetch_fn)),
      max_disk_bytes_(max_disk_bytes),
      max_mem_bytes_(max_mem_bytes) {
    std::error_code ec;
    std::filesystem::create_directories(cache_dir_, ec);
    if (sqlite3_open_v2((cache_dir_ / "art_index.db").c_str(), &index_db_,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK) {
        sqlite3_exec(
            index_db_,
            "PRAGMA journal_mode=WAL;PRAGMA synchronous=NORMAL;PRAGMA busy_timeout=5000;"
            "CREATE TABLE IF NOT EXISTS art_index(key TEXT PRIMARY KEY,bytes INTEGER NOT NULL,"
            "last_access INTEGER NOT NULL,accent_rgb INTEGER NOT NULL);",
            nullptr, nullptr, nullptr);
        access_seq_ = query_i64(index_db_, "SELECT COALESCE(MAX(last_access),0) FROM art_index;");
    } else if (index_db_) {
        sqlite3_close_v2(std::exchange(index_db_, nullptr));
    }
    for (size_t i = 0, n = std::max<size_t>(1, worker_count); i < n; ++i)
        workers_.emplace_back(&ImageCache::worker_loop, this);
}

ImageCache::~ImageCache() {
    cancel();
    for (auto& w : workers_)
        if (w.joinable()) w.join();
    std::lock_guard dl(db_mutex_);
    if (index_db_) sqlite3_close_v2(std::exchange(index_db_, nullptr));
}

void ImageCache::cancel() {
    std::unordered_map<std::string, std::vector<Promise>> pending;
    {
        std::lock_guard l(mutex_);
        stopping_ = true;
        std::queue<std::pair<std::string, std::string>> empty;
        queue_.swap(empty);
        pending = std::move(in_flight_);
        in_flight_.clear();
    }
    cv_.notify_all();
    const auto err = std::unexpected(AppError{-1, "Image cache cancelled", false});
    for (auto& [_, waiters] : pending) {
        for (auto& p : waiters) p.set_value(err);
    }
}

std::future<std::expected<CachedImage, AppError>> ImageCache::get_async(std::string url) {
    const std::string key = sha256_hex(url);
    Promise prom;
    auto fut = prom.get_future();
    std::optional<CachedImage> hit;
    {
        std::lock_guard l(mutex_);
        if (stopping_) {
            prom.set_value(std::unexpected(AppError{-1, "Image cache cancelled", false}));
            return fut;
        }
        if (auto it = mem_map_.find(key); it != mem_map_.end()) {
            mem_lru_.splice(mem_lru_.begin(), mem_lru_, it->second);
            hit = it->second->second;
        } else {
            auto& w = in_flight_[key];
            w.push_back(std::move(prom));
            if (w.size() == 1) {
                queue_.emplace(key, std::move(url));
                cv_.notify_one();
            }
            return fut;
        }
    }
    {
        std::lock_guard dl(db_mutex_);
        if (index_db_)
            run_sql(index_db_, "UPDATE art_index SET last_access=? WHERE key=?;", ++access_seq_,
                    key);
    }
    prom.set_value(std::move(*hit));
    return fut;
}

size_t ImageCache::disk_usage_bytes() const {
    std::lock_guard dl(db_mutex_);
    return index_db_ ? size_t(query_i64(index_db_, "SELECT COALESCE(SUM(bytes),0) FROM art_index;"))
                     : 0;
}

void ImageCache::worker_loop() {
    while (true) {
        std::pair<std::string, std::string> task;
        {
            std::unique_lock l(mutex_);
            cv_.wait(l, [&] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            task = std::move(queue_.front());
            queue_.pop();
        }
        std::expected<CachedImage, AppError> res =
            std::unexpected(AppError{-1, "No fetch callback", false});
        if (auto disk = try_load_disk(task.first)) {
            res = std::move(*disk);
        } else if (fetch_fn_) {
            if (auto fetched = fetch_fn_(task.second)) {
                auto accent = extract_accent_color(*fetched).value_or(kDefaultAccentColor);
                CachedImage img{std::move(*fetched), accent};
                save_disk(task.first, img);
                res = std::move(img);
            } else {
                res = std::unexpected(fetched.error());
            }
        }
        std::vector<Promise> waiters;
        {
            std::lock_guard l(mutex_);
            if (res) put_mem(task.first, *res);
            if (auto it = in_flight_.find(task.first); it != in_flight_.end()) {
                waiters = std::move(it->second);
                in_flight_.erase(it);
            }
        }
        for (auto& p : waiters) p.set_value(res);
    }
}

std::optional<CachedImage> ImageCache::try_load_disk(const std::string& key) {
    std::lock_guard dl(db_mutex_);
    if (!index_db_) return std::nullopt;
    auto s = prep(index_db_, "SELECT bytes,accent_rgb FROM art_index WHERE key=?;");
    if (!s || bind_v(s.get(), 1, key) != SQLITE_OK || sqlite3_step(s.get()) != SQLITE_ROW)
        return std::nullopt;
    const size_t exp = size_t(sqlite3_column_int64(s.get(), 0));
    const int64_t rgb = sqlite3_column_int64(s.get(), 1);
    const RgbColor accent{uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb)};
    const auto p = cache_dir_ / (key + ".img");
    std::error_code ec;
    if (exp > 0 && std::filesystem::file_size(p, ec) == exp && !ec) {
        std::ifstream in(p, std::ios::binary);
        std::vector<uint8_t> bytes(exp);
        if (in && in.read(reinterpret_cast<char*>(bytes.data()), exp) &&
            size_t(in.gcount()) == exp) {
            run_sql(index_db_, "UPDATE art_index SET last_access=? WHERE key=?;", ++access_seq_,
                    key);
            return CachedImage{std::move(bytes), accent};
        }
    }
    std::filesystem::remove(p, ec);
    run_sql(index_db_, "DELETE FROM art_index WHERE key=?;", key);
    return std::nullopt;
}

void ImageCache::save_disk(const std::string& key, const CachedImage& img) {
    if (!max_disk_bytes_ || img.bytes.size() > max_disk_bytes_) return;
    const auto tmp = cache_dir_ / (key + ".img.tmp"), dst = cache_dir_ / (key + ".img");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        bool ok = out && out.write(reinterpret_cast<const char*>(img.bytes.data()),
                                   std::streamsize(img.bytes.size()));
        if (ok) {
            out.close();
            ok = !out.fail();
        }
        if (!ok) {
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            return;
        }
    }
    std::error_code ec;
    if (std::filesystem::rename(tmp, dst, ec); ec) {
        std::filesystem::remove(tmp, ec);
        return;
    }

    std::lock_guard dl(db_mutex_);
    if (!index_db_) return;
    const int64_t packed = (int64_t(img.accent_color.r) << 16) |
                           (int64_t(img.accent_color.g) << 8) | img.accent_color.b;
    run_sql(index_db_,
            "INSERT INTO art_index(key,bytes,last_access,accent_rgb)VALUES(?,?,?,?)"
            "ON CONFLICT(key)DO UPDATE SET bytes=excluded.bytes,"
            "last_access=excluded.last_access,accent_rgb=excluded.accent_rgb;",
            key, int64_t(img.bytes.size()), ++access_seq_, packed);
    size_t total = size_t(query_i64(index_db_, "SELECT COALESCE(SUM(bytes),0) FROM art_index;"));
    if (total <= max_disk_bytes_) return;

    if (auto sel = prep(index_db_,
                        "SELECT key,bytes FROM art_index ORDER BY last_access ASC,rowid ASC;")) {
        std::vector<std::string> evict;
        while (total > max_disk_bytes_ && sqlite3_step(sel.get()) == SQLITE_ROW) {
            if (const auto* k = reinterpret_cast<const char*>(sqlite3_column_text(sel.get(), 0))) {
                evict.emplace_back(k, size_t(sqlite3_column_bytes(sel.get(), 0)));
                total -= std::min(total, size_t(sqlite3_column_int64(sel.get(), 1)));
            }
        }
        sel.reset();
        for (const auto& ek : evict) {
            run_sql(index_db_, "DELETE FROM art_index WHERE key=?;", ek);
            std::filesystem::remove(cache_dir_ / (ek + ".img"), ec);
        }
    }
}

void ImageCache::put_mem(const std::string& key, const CachedImage& img) {
    if (!max_mem_bytes_ || img.bytes.size() > max_mem_bytes_) return;
    if (auto it = mem_map_.find(key); it != mem_map_.end()) {
        mem_bytes_ -= it->second->second.bytes.size();
        mem_lru_.erase(it->second);
        mem_map_.erase(it);
    }
    mem_bytes_ += img.bytes.size();
    mem_lru_.emplace_front(key, img);
    mem_map_[key] = mem_lru_.begin();
    while (mem_bytes_ > max_mem_bytes_ && !mem_lru_.empty()) {
        mem_bytes_ -= mem_lru_.back().second.bytes.size();
        mem_map_.erase(mem_lru_.back().first);
        mem_lru_.pop_back();
    }
}

}  // namespace sppoti::core
