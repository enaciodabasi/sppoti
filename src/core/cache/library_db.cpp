#include "core/cache/library_db.hpp"

#include <sqlite3.h>

#include <array>
#include <cctype>
#include <memory>
#include <unordered_set>
#include <utility>

#include "core/api/lrclib_client.hpp"

namespace sppoti::core {
namespace {

struct StmtDel {
    void operator()(sqlite3_stmt* s) const noexcept {
        if (s) sqlite3_finalize(s);
    }
};
using Stmt = std::unique_ptr<sqlite3_stmt, StmtDel>;
template <class T>
using Res = std::expected<T, AppError>;

AppError err_of(sqlite3* db) {
    if (!db) return {-1, "Database not open", true};
    return {sqlite3_errcode(db), sqlite3_errmsg(db) ? sqlite3_errmsg(db) : "err", true};
}
Res<void> exec_sql(sqlite3* db, const char* sql) {
    if (!db) return std::unexpected(err_of(db));
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK
               ? Res<void>{}
               : std::unexpected(err_of(db));
}
int bind_v(sqlite3_stmt* s, int i, std::string_view v) {
    return sqlite3_bind_text(s, i, v.empty() ? "" : v.data(), int(v.size()), SQLITE_TRANSIENT);
}
int bind_v(sqlite3_stmt* s, int i, uint32_t v) { return sqlite3_bind_int64(s, i, v); }
int bind_v(sqlite3_stmt* s, int i, size_t v) { return sqlite3_bind_int64(s, i, sqlite3_int64(v)); }
template <typename... A>
Res<Stmt> prep_bind(sqlite3* db, const char* sql, const A&... a) {
    if (!db) return std::unexpected(err_of(db));
    sqlite3_stmt* s = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &s, nullptr) != SQLITE_OK)
        return std::unexpected(err_of(db));
    Stmt st(s);
    int i = 1;
    if (!((bind_v(st.get(), i++, a) == SQLITE_OK) && ...)) return std::unexpected(err_of(db));
    return st;
}
template <typename... A>
Res<void> step(sqlite3* db, sqlite3_stmt* s, const A&... a) {
    if (!db || !s) return std::unexpected(err_of(db));
    sqlite3_reset(s);
    int i = 1;
    if (((bind_v(s, i++, a) == SQLITE_OK) && ...) && sqlite3_step(s) == SQLITE_DONE) return {};
    return std::unexpected(err_of(db));
}
std::string col(sqlite3_stmt* s, int c) {
    const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(s, c));
    return p ? std::string(p, size_t(sqlite3_column_bytes(s, c))) : std::string{};
}
template <typename... A>
Res<std::vector<Track>> read_tracks(sqlite3* db, const char* sql, const A&... a) {
    auto s = prep_bind(db, sql, a...);
    if (!s) return std::unexpected(s.error());
    std::vector<Track> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW) {
        Track t{col(s->get(), 0),
                col(s->get(), 1),
                col(s->get(), 2),
                col(s->get(), 3),
                col(s->get(), 4),
                col(s->get(), 5),
                uint32_t(sqlite3_column_int64(s->get(), 6))};
        if (sqlite3_column_count(s->get()) >= 9) {
            t.album_id = col(s->get(), 7);
            t.artist_id = col(s->get(), 8);
        }
        out.push_back(std::move(t));
    }
    return rc == SQLITE_DONE ? Res<std::vector<Track>>(std::move(out))
                             : std::unexpected(err_of(db));
}
template <typename Fn>
Res<void> in_tx(sqlite3* db, Fn&& fn) {
    if (!db) return std::unexpected(err_of(db));
    if (auto r = exec_sql(db, "BEGIN IMMEDIATE;"); !r) return r;
    if (auto r = fn(); !r) {
        sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return r;
    }
    return exec_sql(db, "COMMIT;");
}
Res<void> upsert_tracks_tx(sqlite3* db, std::span<const Track> tracks, bool liked) {
    auto s = prep_bind(
        db,
        liked
            ? "INSERT INTO "
              "tracks(id,uri,title,artist,album,duration_ms,art_url,album_id,artist_id,added_at)"
              "VALUES(?,?,?,?,?,?,?,?,?,datetime('now'))"
              "ON CONFLICT(id)DO UPDATE SET uri=excluded.uri,title=excluded.title,"
              "artist=excluded.artist,album=excluded.album,duration_ms=excluded.duration_ms,"
              "art_url=excluded.art_url,"
              "album_id=CASE WHEN excluded.album_id!='' THEN excluded.album_id ELSE "
              "tracks.album_id END,"
              "artist_id=CASE WHEN excluded.artist_id!='' THEN excluded.artist_id ELSE "
              "tracks.artist_id END,"
              "added_at=COALESCE(tracks.added_at,excluded.added_at);"
            : "INSERT INTO tracks(id,uri,title,artist,album,duration_ms,art_url,album_id,artist_id)"
              "VALUES(?,?,?,?,?,?,?,?,?)"
              "ON CONFLICT(id)DO UPDATE SET uri=excluded.uri,title=excluded.title,"
              "artist=excluded.artist,album=excluded.album,duration_ms=excluded.duration_ms,"
              "art_url=excluded.art_url,"
              "album_id=CASE WHEN excluded.album_id!='' THEN excluded.album_id ELSE "
              "tracks.album_id END,"
              "artist_id=CASE WHEN excluded.artist_id!='' THEN excluded.artist_id ELSE "
              "tracks.artist_id END;");
    if (!s) return std::unexpected(s.error());
    for (const auto& t : tracks)
        if (auto r = step(db, s->get(), t.id, t.uri, t.title, t.artist, t.album, t.duration_ms,
                          t.art_url, t.album_id, t.artist_id);
            !r)
            return r;
    return {};
}
constexpr const char* kSchemaSql = R"(
PRAGMA journal_mode=WAL;PRAGMA synchronous=NORMAL;PRAGMA foreign_keys=ON;PRAGMA busy_timeout=5000;
CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS tracks(id TEXT PRIMARY KEY,uri TEXT NOT NULL UNIQUE,title TEXT NOT NULL,artist TEXT NOT NULL,album TEXT NOT NULL,duration_ms INTEGER NOT NULL,art_url TEXT,album_id TEXT DEFAULT '',artist_id TEXT DEFAULT '',added_at TEXT,raw_json TEXT);
CREATE TABLE IF NOT EXISTS playlists(id TEXT PRIMARY KEY,name TEXT NOT NULL,owner TEXT NOT NULL,art_url TEXT,snapshot_id TEXT,track_count INTEGER NOT NULL,updated_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS playlist_tracks(playlist_id TEXT NOT NULL,position INTEGER NOT NULL,track_id TEXT NOT NULL,PRIMARY KEY(playlist_id,position),FOREIGN KEY(playlist_id)REFERENCES playlists(id)ON DELETE CASCADE,FOREIGN KEY(track_id)REFERENCES tracks(id));
CREATE TABLE IF NOT EXISTS lyrics_cache(track_id TEXT PRIMARY KEY,synced_lrc TEXT NOT NULL,plain_lyrics TEXT NOT NULL,instrumental INTEGER NOT NULL,not_found INTEGER NOT NULL,fetched_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS recent_plays(track_id TEXT PRIMARY KEY,played_at INTEGER NOT NULL,FOREIGN KEY(track_id)REFERENCES tracks(id)ON DELETE CASCADE);
CREATE TABLE IF NOT EXISTS saved_albums(id TEXT PRIMARY KEY,uri TEXT NOT NULL,name TEXT NOT NULL,artist TEXT NOT NULL,art_url TEXT,release_date TEXT,total_tracks INTEGER NOT NULL,position INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS followed_artists(id TEXT PRIMARY KEY,uri TEXT NOT NULL,name TEXT NOT NULL,image_url TEXT,position INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS artist_cache(artist_id TEXT PRIMARY KEY,uri TEXT NOT NULL DEFAULT '',name TEXT NOT NULL DEFAULT '',image_url TEXT NOT NULL DEFAULT '',top_tracks_fetched_at INTEGER NOT NULL DEFAULT 0,albums_fetched_at INTEGER NOT NULL DEFAULT 0,albums_next_url TEXT NOT NULL DEFAULT '',albums_complete INTEGER NOT NULL DEFAULT 0,last_accessed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS artist_top_tracks(artist_id TEXT NOT NULL,position INTEGER NOT NULL,track_id TEXT NOT NULL,PRIMARY KEY(artist_id,position),FOREIGN KEY(artist_id)REFERENCES artist_cache(artist_id)ON DELETE CASCADE,FOREIGN KEY(track_id)REFERENCES tracks(id));
CREATE TABLE IF NOT EXISTS artist_albums(artist_id TEXT NOT NULL,position INTEGER NOT NULL,album_id TEXT NOT NULL,uri TEXT NOT NULL,name TEXT NOT NULL,artist TEXT NOT NULL,art_url TEXT,release_date TEXT,total_tracks INTEGER NOT NULL,album_type TEXT NOT NULL DEFAULT '',PRIMARY KEY(artist_id,position),FOREIGN KEY(artist_id)REFERENCES artist_cache(artist_id)ON DELETE CASCADE);
CREATE TABLE IF NOT EXISTS album_cache(album_id TEXT PRIMARY KEY,uri TEXT NOT NULL DEFAULT '',name TEXT NOT NULL DEFAULT '',artist TEXT NOT NULL DEFAULT '',art_url TEXT NOT NULL DEFAULT '',release_date TEXT NOT NULL DEFAULT '',total_tracks INTEGER NOT NULL DEFAULT 0,album_type TEXT NOT NULL DEFAULT '',fetched_at INTEGER NOT NULL DEFAULT 0,last_accessed INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS album_tracks(album_id TEXT NOT NULL,position INTEGER NOT NULL,track_id TEXT NOT NULL,PRIMARY KEY(album_id,position),FOREIGN KEY(album_id)REFERENCES album_cache(album_id)ON DELETE CASCADE,FOREIGN KEY(track_id)REFERENCES tracks(id));
CREATE VIRTUAL TABLE IF NOT EXISTS tracks_fts USING fts5(title,artist,album,content='tracks',content_rowid='rowid',tokenize='trigram');
CREATE TRIGGER IF NOT EXISTS tracks_ai AFTER INSERT ON tracks BEGIN INSERT INTO tracks_fts(rowid,title,artist,album)VALUES(new.rowid,new.title,new.artist,new.album);END;
CREATE TRIGGER IF NOT EXISTS tracks_ad AFTER DELETE ON tracks BEGIN INSERT INTO tracks_fts(tracks_fts,rowid,title,artist,album)VALUES('delete',old.rowid,old.title,old.artist,old.album);END;
CREATE TRIGGER IF NOT EXISTS tracks_au AFTER UPDATE ON tracks BEGIN INSERT INTO tracks_fts(tracks_fts,rowid,title,artist,album)VALUES('delete',old.rowid,old.title,old.artist,old.album);INSERT INTO tracks_fts(rowid,title,artist,album)VALUES(new.rowid,new.title,new.artist,new.album);END;)";

}  // namespace

LibraryDb::~LibraryDb() {
    std::lock_guard l(mutex_);
    if (db_) sqlite3_close_v2(db_);
}
LibraryDb::LibraryDb(LibraryDb&& o) noexcept {
    std::lock_guard l(o.mutex_);
    db_ = std::exchange(o.db_, nullptr);
}
LibraryDb& LibraryDb::operator=(LibraryDb&& o) noexcept {
    if (this != &o) {
        std::scoped_lock l(mutex_, o.mutex_);
        if (db_) sqlite3_close_v2(db_);
        db_ = std::exchange(o.db_, nullptr);
    }
    return *this;
}

Res<LibraryDb> LibraryDb::open(const std::filesystem::path& db_path) {
    if (!db_path.parent_path().empty() && db_path != ":memory:") {
        std::error_code ec;
        std::filesystem::create_directories(db_path.parent_path(), ec);
        if (ec) return std::unexpected(AppError{ec.value(), ec.message(), false});
    }
    sqlite3* raw = nullptr;
    if (sqlite3_open_v2(db_path.c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                        nullptr) != SQLITE_OK) {
        LibraryDb g(raw);
        return std::unexpected(err_of(raw));
    }
    LibraryDb out(raw);
    if (auto r = exec_sql(out.db_, kSchemaSql); !r) return std::unexpected(r.error());
    // Non-destructive column migrations for existing databases.
    sqlite3_exec(out.db_, "ALTER TABLE tracks ADD COLUMN album_id TEXT DEFAULT '';", nullptr,
                 nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE tracks ADD COLUMN artist_id TEXT DEFAULT '';", nullptr,
                 nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE artist_cache ADD COLUMN uri TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE artist_cache ADD COLUMN name TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE artist_cache ADD COLUMN image_url TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE album_cache ADD COLUMN uri TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE album_cache ADD COLUMN name TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE album_cache ADD COLUMN artist TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE album_cache ADD COLUMN art_url TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_,
                 "ALTER TABLE album_cache ADD COLUMN release_date TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_,
                 "ALTER TABLE album_cache ADD COLUMN total_tracks INTEGER NOT NULL DEFAULT 0;",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_,
                 "ALTER TABLE artist_albums ADD COLUMN album_type TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(out.db_, "ALTER TABLE album_cache ADD COLUMN album_type TEXT NOT NULL DEFAULT '';",
                 nullptr, nullptr, nullptr);
    return out;
}
Res<void> LibraryDb::set_meta(std::string_view key, std::string_view value) {
    std::lock_guard l(mutex_);
    auto s = prep_bind(
        db_,
        "INSERT INTO meta(key,value)VALUES(?,?)ON CONFLICT(key)DO UPDATE SET value=excluded.value;",
        key, value);
    if (!s) return std::unexpected(s.error());
    return sqlite3_step(s->get()) == SQLITE_DONE ? Res<void>{} : std::unexpected(err_of(db_));
}
Res<std::optional<std::string>> LibraryDb::get_meta(std::string_view key) const {
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_, "SELECT value FROM meta WHERE key=?;", key);
    if (!s) return std::unexpected(s.error());
    int rc = sqlite3_step(s->get());
    if (rc == SQLITE_ROW) return col(s->get(), 0);
    return rc == SQLITE_DONE ? Res<std::optional<std::string>>{std::nullopt}
                             : std::unexpected(err_of(db_));
}
Res<void> LibraryDb::upsert_tracks(std::span<const Track> tracks) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] { return upsert_tracks_tx(db_, tracks, true); });
}
Res<void> LibraryDb::upsert_playlists(std::span<const Playlist> playlists) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&]() -> Res<void> {
        auto s = prep_bind(
            db_,
            "INSERT INTO playlists(id,name,owner,art_url,snapshot_id,track_count,updated_at)"
            "VALUES(?,?,?,?,?,?,0)ON CONFLICT(id)DO UPDATE SET name=excluded.name,"
            "owner=excluded.owner,art_url=excluded.art_url,snapshot_id=excluded.snapshot_id,track_"
            "count=excluded.track_count;");
        if (!s) return std::unexpected(s.error());
        for (const auto& p : playlists)
            if (auto r = step(db_, s->get(), p.id, p.name, p.owner, p.art_url, p.snapshot_id,
                              p.track_count);
                !r)
                return r;
        return {};
    });
}
Res<void> LibraryDb::replace_playlist_tracks(std::string_view pid, std::span<const Track> tracks) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&]() -> Res<void> {
        if (auto r = upsert_tracks_tx(db_, tracks, false); !r) return r;
        if (auto del = prep_bind(db_, "DELETE FROM playlist_tracks WHERE playlist_id=?;", pid);
            !del || sqlite3_step(del->get()) != SQLITE_DONE)
            return std::unexpected(del ? err_of(db_) : del.error());
        auto ins = prep_bind(
            db_, "INSERT INTO playlist_tracks(playlist_id,position,track_id)VALUES(?,?,?);");
        if (!ins) return std::unexpected(ins.error());
        for (size_t i = 0; i < tracks.size(); ++i)
            if (auto r = step(db_, ins->get(), pid, i, tracks[i].id); !r) return r;
        return {};
    });
}
Res<void> LibraryDb::clear_playlists() {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] { return exec_sql(db_, "DELETE FROM playlists;"); });
}
Res<void> LibraryDb::sync_playlists(std::span<const Playlist> playlists) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&]() -> Res<void> {
        std::unordered_set<std::string_view> keep;
        keep.reserve(playlists.size());
        for (const auto& p : playlists) keep.insert(p.id);

        std::vector<std::string> to_delete;
        if (auto q = prep_bind(db_, "SELECT id FROM playlists;"); q) {
            while (sqlite3_step(q->get()) == SQLITE_ROW) {
                std::string existing = col(q->get(), 0);
                if (!keep.contains(existing)) to_delete.push_back(std::move(existing));
            }
        }
        if (!to_delete.empty()) {
            auto del = prep_bind(db_, "DELETE FROM playlists WHERE id=?;");
            if (!del) return std::unexpected(del.error());
            for (const auto& id : to_delete) {
                if (auto r = step(db_, del->get(), id); !r) return r;
            }
        }
        auto s = prep_bind(
            db_,
            "INSERT INTO playlists(id,name,owner,art_url,snapshot_id,track_count,updated_at)"
            "VALUES(?,?,?,?,?,?,0)ON CONFLICT(id)DO UPDATE SET name=excluded.name,"
            "owner=excluded.owner,art_url=excluded.art_url,snapshot_id=excluded.snapshot_id,"
            "track_count=excluded.track_count;");
        if (!s) return std::unexpected(s.error());
        for (const auto& p : playlists) {
            if (auto r = step(db_, s->get(), p.id, p.name, p.owner, p.art_url, p.snapshot_id,
                              p.track_count);
                !r) {
                return r;
            }
        }
        return {};
    });
}
Res<std::vector<Playlist>> LibraryDb::load_playlists() const {
    std::lock_guard l(mutex_);
    auto s = prep_bind(
        db_, "SELECT id,name,owner,art_url,snapshot_id,track_count FROM playlists ORDER BY rowid;");
    if (!s) return std::unexpected(s.error());
    std::vector<Playlist> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW)
        out.push_back({col(s->get(), 0), col(s->get(), 1), col(s->get(), 2), col(s->get(), 3),
                       col(s->get(), 4), uint32_t(sqlite3_column_int64(s->get(), 5))});
    return rc == SQLITE_DONE ? Res<std::vector<Playlist>>(std::move(out))
                             : std::unexpected(err_of(db_));
}
Res<std::vector<Track>> LibraryDb::load_liked_tracks() const {
    std::lock_guard l(mutex_);
    return read_tracks(db_,
                       "SELECT id,uri,title,artist,album,art_url,duration_ms,"
                       "COALESCE(album_id,''),COALESCE(artist_id,'') FROM tracks WHERE "
                       "added_at IS NOT NULL ORDER BY rowid;");
}
Res<std::vector<Track>> LibraryDb::load_playlist_tracks(std::string_view pid) const {
    std::lock_guard l(mutex_);
    return read_tracks(db_,
                       "SELECT t.id,t.uri,t.title,t.artist,t.album,t.art_url,t.duration_ms,"
                       "COALESCE(t.album_id,''),COALESCE(t.artist_id,'') "
                       "FROM playlist_tracks pt JOIN tracks t ON t.id=pt.track_id WHERE "
                       "pt.playlist_id=? ORDER BY pt.position;",
                       pid);
}
Res<std::vector<Track>> LibraryDb::search_tracks_fts(std::string_view query, size_t limit) const {
    std::lock_guard l(mutex_);
    if (!limit) return std::vector<Track>{};
    std::string fts;
    bool short_tok = false;
    for (size_t i = 0; i < query.size();) {
        while (i < query.size() && std::isspace(static_cast<unsigned char>(query[i]))) ++i;
        size_t st = i;
        while (i < query.size() && !std::isspace(static_cast<unsigned char>(query[i]))) ++i;
        if (i == st) break;
        if (i - st < 3) short_tok = true;
        if (!fts.empty()) fts.push_back(' ');
        fts.push_back('"');
        for (char c : query.substr(st, i - st)) {
            if (c == '"') fts.push_back('"');
            fts.push_back(c);
        }
        fts.push_back('"');
    }
    if (fts.empty()) return std::vector<Track>{};
    if (!short_tok)
        return read_tracks(db_,
                           "SELECT t.id,t.uri,t.title,t.artist,t.album,t.art_url,t.duration_ms "
                           "FROM tracks_fts f JOIN tracks t ON t.rowid=f.rowid WHERE tracks_fts "
                           "MATCH ? ORDER BY bm25(tracks_fts) LIMIT ?;",
                           fts, limit);
    std::string pat = "%";
    for (char c : query) {
        if (c == '%' || c == '_' || c == '\\') pat.push_back('\\');
        pat.push_back(c);
    }
    pat.push_back('%');
    return read_tracks(db_,
                       "SELECT id,uri,title,artist,album,art_url,duration_ms FROM tracks WHERE "
                       "title LIKE ? ESCAPE '\\' OR artist LIKE ? ESCAPE '\\' OR album LIKE ? "
                       "ESCAPE '\\' LIMIT ?;",
                       pat, pat, pat, limit);
}

Res<void> LibraryDb::save_lyrics(const Lyrics& lyrics) {
    if (lyrics.track_id.empty()) return {};
    std::lock_guard l(mutex_);
    auto s =
        prep_bind(db_,
                  "INSERT INTO lyrics_cache(track_id,synced_lrc,plain_lyrics,instrumental,"
                  "not_found,fetched_at)VALUES(?,?,?,?,?,unixepoch())ON CONFLICT(track_id)DO "
                  "UPDATE SET synced_lrc=excluded.synced_lrc,plain_lyrics=excluded.plain_lyrics,"
                  "instrumental=excluded.instrumental,not_found=excluded.not_found,"
                  "fetched_at=excluded.fetched_at;",
                  lyrics.track_id, lyrics.synced_lrc, lyrics.plain,
                  static_cast<uint32_t>(lyrics.instrumental ? 1 : 0),
                  static_cast<uint32_t>(lyrics.not_found ? 1 : 0));
    if (!s) return std::unexpected(s.error());
    return sqlite3_step(s->get()) == SQLITE_DONE ? Res<void>{} : std::unexpected(err_of(db_));
}

Res<std::optional<Lyrics>> LibraryDb::load_lyrics(std::string_view track_id) const {
    if (track_id.empty()) return std::optional<Lyrics>{};
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_,
                       "SELECT synced_lrc,plain_lyrics,instrumental,not_found FROM lyrics_cache "
                       "WHERE track_id=?;",
                       track_id);
    if (!s) return std::unexpected(s.error());
    int rc = sqlite3_step(s->get());
    if (rc == SQLITE_ROW) {
        Lyrics out;
        out.track_id = std::string(track_id);
        out.synced_lrc = col(s->get(), 0);
        out.plain = col(s->get(), 1);
        out.instrumental = (sqlite3_column_int64(s->get(), 2) != 0);
        out.not_found = (sqlite3_column_int64(s->get(), 3) != 0);
        if (!out.synced_lrc.empty()) {
            out.synced = LrclibClient::parse_lrc(out.synced_lrc);
        }
        return std::optional<Lyrics>{std::move(out)};
    }
    return rc == SQLITE_DONE ? Res<std::optional<Lyrics>>(std::nullopt)
                             : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::record_recent_play(const Track& track) {
    if (track.id.empty() || track.uri.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        std::array<Track, 1> one{track};
        if (auto r = upsert_tracks_tx(db_, one, false); !r) return r;
        auto s = prep_bind(db_,
                           "INSERT INTO recent_plays(track_id,played_at)VALUES(?,unixepoch())"
                           "ON CONFLICT(track_id)DO UPDATE SET played_at=excluded.played_at;",
                           track.id);
        if (!s) return std::unexpected(s.error());
        return sqlite3_step(s->get()) == SQLITE_DONE ? Res<void>{} : std::unexpected(err_of(db_));
    });
}

Res<std::vector<Track>> LibraryDb::load_recent_tracks(size_t limit) const {
    std::lock_guard l(mutex_);
    return read_tracks(db_,
                       "SELECT t.id,t.uri,t.title,t.artist,t.album,t.art_url,t.duration_ms,"
                       "COALESCE(t.album_id,''),COALESCE(t.artist_id,'') "
                       "FROM recent_plays r JOIN tracks t ON t.id=r.track_id "
                       "ORDER BY r.played_at DESC LIMIT ?;",
                       limit);
}

Res<void> LibraryDb::replace_saved_albums(std::span<const Album> albums) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        if (auto r = exec_sql(db_, "DELETE FROM saved_albums;"); !r) return r;
        auto s = prep_bind(db_,
                           "INSERT INTO saved_albums(id,uri,name,artist,art_url,release_date,"
                           "total_tracks,position)VALUES(?,?,?,?,?,?,?,?);");
        if (!s) return std::unexpected(s.error());
        for (size_t i = 0; i < albums.size(); ++i) {
            const auto& a = albums[i];
            if (auto r = step(db_, s->get(), a.id, a.uri, a.name, a.artist, a.art_url,
                              a.release_date, a.total_tracks, i);
                !r)
                return r;
        }
        return {};
    });
}

Res<std::vector<Album>> LibraryDb::load_saved_albums() const {
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_,
                       "SELECT id,uri,name,artist,art_url,release_date,total_tracks "
                       "FROM saved_albums ORDER BY position ASC;");
    if (!s) return std::unexpected(s.error());
    std::vector<Album> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW) {
        out.push_back({col(s->get(), 0), col(s->get(), 1), col(s->get(), 2), col(s->get(), 3),
                       col(s->get(), 4), col(s->get(), 5),
                       uint32_t(sqlite3_column_int64(s->get(), 6))});
    }
    return rc == SQLITE_DONE ? Res<std::vector<Album>>(std::move(out))
                             : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::replace_followed_artists(std::span<const Artist> artists) {
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        if (auto r = exec_sql(db_, "DELETE FROM followed_artists;"); !r) return r;
        auto s = prep_bind(db_,
                           "INSERT INTO followed_artists(id,uri,name,image_url,position)"
                           "VALUES(?,?,?,?,?);");
        if (!s) return std::unexpected(s.error());
        for (size_t i = 0; i < artists.size(); ++i) {
            const auto& a = artists[i];
            if (auto r = step(db_, s->get(), a.id, a.uri, a.name, a.image_url, i); !r) return r;
        }
        return {};
    });
}

Res<std::vector<Artist>> LibraryDb::load_followed_artists() const {
    std::lock_guard l(mutex_);
    auto s =
        prep_bind(db_, "SELECT id,uri,name,image_url FROM followed_artists ORDER BY position ASC;");
    if (!s) return std::unexpected(s.error());
    std::vector<Artist> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW) {
        out.push_back({col(s->get(), 0), col(s->get(), 1), col(s->get(), 2), col(s->get(), 3)});
    }
    return rc == SQLITE_DONE ? Res<std::vector<Artist>>(std::move(out))
                             : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::save_artist_top_tracks(std::string_view artist_id,
                                            std::span<const Track> tracks,
                                            size_t max_cached_artists) {
    if (artist_id.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        if (auto r = upsert_tracks_tx(db_, tracks, false); !r) return r;
        {
            auto s =
                prep_bind(db_,
                          "INSERT INTO artist_cache(artist_id,top_tracks_fetched_at,last_accessed)"
                          "VALUES(?,unixepoch(),unixepoch())"
                          "ON CONFLICT(artist_id)DO UPDATE SET top_tracks_fetched_at=unixepoch(),"
                          "last_accessed=unixepoch();",
                          artist_id);
            if (!s) return std::unexpected(s.error());
            if (sqlite3_step(s->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        {
            auto d = prep_bind(db_, "DELETE FROM artist_top_tracks WHERE artist_id=?;", artist_id);
            if (!d) return std::unexpected(d.error());
            if (sqlite3_step(d->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        auto ins = prep_bind(
            db_, "INSERT INTO artist_top_tracks(artist_id,position,track_id)VALUES(?,?,?);");
        if (!ins) return std::unexpected(ins.error());
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (auto r = step(db_, ins->get(), artist_id, i, tracks[i].id); !r) return r;
        }
        if (max_cached_artists > 0) {
            auto p = prep_bind(
                db_,
                "DELETE FROM artist_cache WHERE artist_id NOT IN ("
                "SELECT artist_id FROM artist_cache ORDER BY last_accessed DESC,rowid DESC LIMIT "
                "?);",
                max_cached_artists);
            if (!p) return std::unexpected(p.error());
            if (sqlite3_step(p->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        return {};
    });
}

Res<void> LibraryDb::save_artist_albums(std::string_view artist_id, std::span<const Album> albums,
                                        std::string_view next_url, bool complete,
                                        size_t max_cached_artists) {
    if (artist_id.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        {
            auto s = prep_bind(
                db_,
                "INSERT INTO artist_cache(artist_id,albums_fetched_at,albums_next_url,"
                "albums_complete,last_accessed)VALUES(?,unixepoch(),?,?,unixepoch())"
                "ON CONFLICT(artist_id)DO UPDATE SET albums_fetched_at=unixepoch(),"
                "albums_next_url=excluded.albums_next_url,albums_complete=excluded.albums_complete,"
                "last_accessed=unixepoch();",
                artist_id, next_url, static_cast<uint32_t>(complete ? 1 : 0));
            if (!s) return std::unexpected(s.error());
            if (sqlite3_step(s->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        {
            auto d = prep_bind(db_, "DELETE FROM artist_albums WHERE artist_id=?;", artist_id);
            if (!d) return std::unexpected(d.error());
            if (sqlite3_step(d->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        auto ins = prep_bind(
            db_,
            "INSERT INTO artist_albums(artist_id,position,album_id,uri,name,artist,art_url,"
            "release_date,total_tracks,album_type)VALUES(?,?,?,?,?,?,?,?,?,?);");
        if (!ins) return std::unexpected(ins.error());
        for (size_t i = 0; i < albums.size(); ++i) {
            const auto& a = albums[i];
            if (auto r = step(db_, ins->get(), artist_id, i, a.id, a.uri, a.name, a.artist,
                              a.art_url, a.release_date, a.total_tracks, a.album_type);
                !r)
                return r;
        }
        if (max_cached_artists > 0) {
            auto p = prep_bind(
                db_,
                "DELETE FROM artist_cache WHERE artist_id NOT IN ("
                "SELECT artist_id FROM artist_cache ORDER BY last_accessed DESC,rowid DESC LIMIT "
                "?);",
                max_cached_artists);
            if (!p) return std::unexpected(p.error());
            if (sqlite3_step(p->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        return {};
    });
}

Res<std::optional<CachedArtistData>> LibraryDb::load_artist_cache(
    std::string_view artist_id) const {
    if (artist_id.empty()) return std::optional<CachedArtistData>{};
    std::lock_guard l(mutex_);
    auto meta =
        prep_bind(db_,
                  "SELECT top_tracks_fetched_at,albums_fetched_at,albums_next_url,albums_complete "
                  "FROM artist_cache WHERE artist_id=?;",
                  artist_id);
    if (!meta) return std::unexpected(meta.error());
    int rc = sqlite3_step(meta->get());
    if (rc == SQLITE_DONE) return std::optional<CachedArtistData>{};
    if (rc != SQLITE_ROW) return std::unexpected(err_of(db_));

    CachedArtistData out;
    out.top_tracks_fetched_at = sqlite3_column_int64(meta->get(), 0);
    out.albums_fetched_at = sqlite3_column_int64(meta->get(), 1);
    out.albums_next_url = col(meta->get(), 2);
    out.albums_complete = (sqlite3_column_int64(meta->get(), 3) != 0);

    auto tracks_res = read_tracks(
        db_,
        "SELECT t.id,t.uri,t.title,t.artist,t.album,t.art_url,t.duration_ms,"
        "COALESCE(t.album_id,''),COALESCE(t.artist_id,'') "
        "FROM artist_top_tracks att JOIN tracks t ON t.id=att.track_id WHERE att.artist_id=? "
        "ORDER BY att.position ASC;",
        artist_id);
    if (!tracks_res) return std::unexpected(tracks_res.error());
    out.top_tracks = std::move(*tracks_res);

    auto alb_s = prep_bind(
        db_,
        "SELECT album_id,uri,name,artist,art_url,release_date,total_tracks,COALESCE(album_type,'') "
        "FROM artist_albums WHERE artist_id=? ORDER BY position ASC;",
        artist_id);
    if (!alb_s) return std::unexpected(alb_s.error());
    while ((rc = sqlite3_step(alb_s->get())) == SQLITE_ROW) {
        out.albums.push_back({col(alb_s->get(), 0), col(alb_s->get(), 1), col(alb_s->get(), 2),
                              col(alb_s->get(), 3), col(alb_s->get(), 4), col(alb_s->get(), 5),
                              uint32_t(sqlite3_column_int64(alb_s->get(), 6)),
                              col(alb_s->get(), 7)});
    }
    if (rc != SQLITE_DONE) return std::unexpected(err_of(db_));

    if (auto touch =
            prep_bind(db_, "UPDATE artist_cache SET last_accessed=unixepoch() WHERE artist_id=?;",
                      artist_id)) {
        sqlite3_step(touch->get());
    }
    return std::optional<CachedArtistData>{std::move(out)};
}

Res<void> LibraryDb::invalidate_artist_cache(std::string_view artist_id) {
    if (artist_id.empty()) return {};
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_, "DELETE FROM artist_cache WHERE artist_id=?;", artist_id);
    if (!s) return std::unexpected(s.error());
    return sqlite3_step(s->get()) == SQLITE_DONE ? Res<void>{} : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::save_album_tracks(std::string_view album_id, std::span<const Track> tracks,
                                       size_t max_cached_albums) {
    if (album_id.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        if (auto r = upsert_tracks_tx(db_, tracks, false); !r) return r;
        {
            auto s = prep_bind(db_,
                               "INSERT INTO album_cache(album_id,fetched_at,last_accessed)"
                               "VALUES(?,unixepoch(),unixepoch())"
                               "ON CONFLICT(album_id)DO UPDATE SET fetched_at=unixepoch(),"
                               "last_accessed=unixepoch();",
                               album_id);
            if (!s) return std::unexpected(s.error());
            if (sqlite3_step(s->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        {
            auto d = prep_bind(db_, "DELETE FROM album_tracks WHERE album_id=?;", album_id);
            if (!d) return std::unexpected(d.error());
            if (sqlite3_step(d->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        auto ins =
            prep_bind(db_, "INSERT INTO album_tracks(album_id,position,track_id)VALUES(?,?,?);");
        if (!ins) return std::unexpected(ins.error());
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (auto r = step(db_, ins->get(), album_id, i, tracks[i].id); !r) return r;
        }
        if (max_cached_albums > 0) {
            auto p = prep_bind(
                db_,
                "DELETE FROM album_cache WHERE album_id NOT IN ("
                "SELECT album_id FROM album_cache ORDER BY last_accessed DESC,rowid DESC LIMIT ?);",
                max_cached_albums);
            if (!p) return std::unexpected(p.error());
            if (sqlite3_step(p->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        return {};
    });
}

Res<std::optional<CachedAlbumTracks>> LibraryDb::load_album_tracks(
    std::string_view album_id) const {
    if (album_id.empty()) return std::optional<CachedAlbumTracks>{};
    std::lock_guard l(mutex_);
    auto meta = prep_bind(db_, "SELECT fetched_at FROM album_cache WHERE album_id=?;", album_id);
    if (!meta) return std::unexpected(meta.error());
    int rc = sqlite3_step(meta->get());
    if (rc == SQLITE_DONE) return std::optional<CachedAlbumTracks>{};
    if (rc != SQLITE_ROW) return std::unexpected(err_of(db_));

    CachedAlbumTracks out;
    out.fetched_at = sqlite3_column_int64(meta->get(), 0);
    auto tracks_res =
        read_tracks(db_,
                    "SELECT t.id,t.uri,t.title,t.artist,t.album,t.art_url,t.duration_ms,"
                    "COALESCE(t.album_id,''),COALESCE(t.artist_id,'') "
                    "FROM album_tracks at JOIN tracks t ON t.id=at.track_id WHERE at.album_id=? "
                    "ORDER BY at.position ASC;",
                    album_id);
    if (!tracks_res) return std::unexpected(tracks_res.error());
    out.tracks = std::move(*tracks_res);

    if (auto touch = prep_bind(
            db_, "UPDATE album_cache SET last_accessed=unixepoch() WHERE album_id=?;", album_id)) {
        sqlite3_step(touch->get());
    }
    return std::optional<CachedAlbumTracks>{std::move(out)};
}

Res<void> LibraryDb::invalidate_album_cache(std::string_view album_id) {
    if (album_id.empty()) return {};
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_, "DELETE FROM album_cache WHERE album_id=?;", album_id);
    if (!s) return std::unexpected(s.error());
    return sqlite3_step(s->get()) == SQLITE_DONE ? Res<void>{} : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::touch_artist_cache(const Artist& artist, size_t max_cached_artists) {
    if (artist.id.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        auto s = prep_bind(
            db_,
            "INSERT INTO artist_cache(artist_id,uri,name,image_url,last_accessed)"
            "VALUES(?,?,?,?,unixepoch())"
            "ON CONFLICT(artist_id)DO UPDATE SET "
            "uri=CASE WHEN excluded.uri!='' THEN excluded.uri ELSE artist_cache.uri END,"
            "name=CASE WHEN excluded.name!='' THEN excluded.name ELSE artist_cache.name END,"
            "image_url=CASE WHEN excluded.image_url!='' THEN excluded.image_url ELSE "
            "artist_cache.image_url END,"
            "last_accessed=unixepoch();",
            artist.id, artist.uri, artist.name, artist.image_url);
        if (!s) return std::unexpected(s.error());
        if (sqlite3_step(s->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        if (max_cached_artists > 0) {
            auto p = prep_bind(
                db_,
                "DELETE FROM artist_cache WHERE artist_id NOT IN ("
                "SELECT artist_id FROM artist_cache ORDER BY last_accessed DESC,rowid DESC LIMIT "
                "?);",
                max_cached_artists);
            if (!p) return std::unexpected(p.error());
            if (sqlite3_step(p->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        return {};
    });
}

Res<std::vector<Artist>> LibraryDb::load_recent_cached_artists(size_t limit) const {
    std::lock_guard l(mutex_);
    auto s = prep_bind(db_,
                       "SELECT artist_id,uri,name,image_url FROM artist_cache "
                       "WHERE name!='' ORDER BY last_accessed DESC,rowid DESC LIMIT ?;",
                       limit);
    if (!s) return std::unexpected(s.error());
    std::vector<Artist> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW) {
        out.push_back({col(s->get(), 0), col(s->get(), 1), col(s->get(), 2), col(s->get(), 3)});
    }
    return rc == SQLITE_DONE ? Res<std::vector<Artist>>(std::move(out))
                             : std::unexpected(err_of(db_));
}

Res<void> LibraryDb::touch_album_cache(const Album& album, size_t max_cached_albums) {
    if (album.id.empty()) return {};
    std::lock_guard l(mutex_);
    return in_tx(db_, [&] -> Res<void> {
        auto s = prep_bind(
            db_,
            "INSERT INTO album_cache(album_id,uri,name,artist,art_url,release_date,total_tracks,"
            "album_type,fetched_at,last_accessed)VALUES(?,?,?,?,?,?,?,?,0,unixepoch())"
            "ON CONFLICT(album_id)DO UPDATE SET "
            "uri=CASE WHEN excluded.uri!='' THEN excluded.uri ELSE album_cache.uri END,"
            "name=CASE WHEN excluded.name!='' THEN excluded.name ELSE album_cache.name END,"
            "artist=CASE WHEN excluded.artist!='' THEN excluded.artist ELSE album_cache.artist END,"
            "art_url=CASE WHEN excluded.art_url!='' THEN excluded.art_url ELSE album_cache.art_url "
            "END,"
            "release_date=CASE WHEN excluded.release_date!='' THEN excluded.release_date ELSE "
            "album_cache.release_date END,"
            "total_tracks=CASE WHEN excluded.total_tracks>0 THEN excluded.total_tracks ELSE "
            "album_cache.total_tracks END,"
            "album_type=CASE WHEN excluded.album_type!='' THEN excluded.album_type ELSE "
            "album_cache.album_type END,"
            "last_accessed=unixepoch();",
            album.id, album.uri, album.name, album.artist, album.art_url, album.release_date,
            album.total_tracks, album.album_type);
        if (!s) return std::unexpected(s.error());
        if (sqlite3_step(s->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        if (max_cached_albums > 0) {
            auto p = prep_bind(
                db_,
                "DELETE FROM album_cache WHERE album_id NOT IN ("
                "SELECT album_id FROM album_cache ORDER BY last_accessed DESC,rowid DESC LIMIT ?);",
                max_cached_albums);
            if (!p) return std::unexpected(p.error());
            if (sqlite3_step(p->get()) != SQLITE_DONE) return std::unexpected(err_of(db_));
        }
        return {};
    });
}

Res<std::vector<Album>> LibraryDb::load_recent_cached_albums(size_t limit) const {
    std::lock_guard l(mutex_);
    auto s = prep_bind(
        db_,
        "SELECT album_id,uri,name,artist,art_url,release_date,total_tracks,COALESCE(album_type,'') "
        "FROM album_cache "
        "WHERE name!='' ORDER BY last_accessed DESC,rowid DESC LIMIT ?;",
        limit);
    if (!s) return std::unexpected(s.error());
    std::vector<Album> out;
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(s->get())) == SQLITE_ROW) {
        out.push_back({col(s->get(), 0), col(s->get(), 1), col(s->get(), 2), col(s->get(), 3),
                       col(s->get(), 4), col(s->get(), 5),
                       uint32_t(sqlite3_column_int64(s->get(), 6)), col(s->get(), 7)});
    }
    return rc == SQLITE_DONE ? Res<std::vector<Album>>(std::move(out))
                             : std::unexpected(err_of(db_));
}

}  // namespace sppoti::core
