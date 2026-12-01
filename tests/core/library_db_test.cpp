#include "core/cache/library_db.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace sppoti::core {
namespace {
namespace fs = std::filesystem;

class LibraryDbTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        dir_ = fs::temp_directory_path() / ("sppoti_db_" + std::string(info->name()));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    fs::path dir_;
};

TEST_F(LibraryDbTest, AC1_ColdLoadAndFtsPerformance) {
    constexpr size_t kN = 10000;
    std::vector<Track> tracks;
    tracks.reserve(kN);
    for (size_t i = 0; i < kN; ++i) {
        auto s = std::to_string(i);
        tracks.push_back({"trk_" + s, "spotify:track:trk_" + s, "Track " + s,
                          "Artist " + std::to_string(i % 50), "Album " + std::to_string(i % 100),
                          "https://ex.com/" + s + ".jpg", 180000u + static_cast<uint32_t>(i)});
    }
    tracks[4242].title = "Midnight Voyager", tracks[4242].artist = "Synthwave Collective",
    tracks[4242].album = "Neon Horizon";
    std::vector<Playlist> pls;
    for (size_t i = 0; i < 5; ++i) {
        auto s = std::to_string(i);
        pls.push_back({"pl_" + s, "Playlist " + s, "u1", {}, "snap_" + s, 50});
    }
    const auto db_path = dir_ / "library.db";
    {
        auto db = LibraryDb::open(db_path);
        ASSERT_TRUE(db.has_value());
        ASSERT_TRUE(db->set_meta("sync_ts", "1700000000").has_value());
        ASSERT_TRUE(db->upsert_tracks(tracks).has_value());
        ASSERT_TRUE(db->upsert_playlists(pls).has_value());
        ASSERT_TRUE(db->replace_playlist_tracks("pl_0", std::span(tracks).first(50)).has_value());
    }
    using Clock = std::chrono::steady_clock;
    const auto t_cold = Clock::now();
    auto db = LibraryDb::open(db_path);
    ASSERT_TRUE(db.has_value());
    auto loaded_pls = db->load_playlists();
    auto liked = db->load_liked_tracks();
    auto cold_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t_cold);
    ASSERT_TRUE(loaded_pls.has_value() && liked.has_value());
    EXPECT_LT(cold_ms.count(), 300);
    EXPECT_EQ(loaded_pls->size(), 5u);
    EXPECT_EQ(liked->size(), kN);
    auto meta = db->get_meta("sync_ts"), miss = db->get_meta("missing");
    ASSERT_TRUE(meta.has_value() && meta->has_value() && miss.has_value());
    EXPECT_EQ(**meta, "1700000000");
    EXPECT_FALSE(miss->has_value());
    auto pt = db->load_playlist_tracks("pl_0");
    ASSERT_TRUE(pt.has_value() && pt->size() == 50u);
    EXPECT_EQ((*pt)[0], tracks[0]);
    EXPECT_EQ((*pt)[49], tracks[49]);
    for (const char* q : {"Midni", "Voyag", "dnight", "Synth"}) {
        const auto t0 = Clock::now();
        auto hits = db->search_tracks_fts(q, 50);
        auto fts_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0);
        ASSERT_TRUE(hits.has_value() && hits->size() == 1u) << q;
        EXPECT_LT(fts_ms.count(), 50) << q;
        EXPECT_EQ((*hits)[0].id, "trk_4242") << q;
    }
    tracks[4242].title = "Solaris Echoes";
    ASSERT_TRUE(db->upsert_tracks(std::span(&tracks[4242], 1)).has_value());
    auto stale = db->search_tracks_fts("Midnight"), upd = db->search_tracks_fts("Solaris");
    ASSERT_TRUE(stale.has_value() && upd.has_value() && stale->empty() && upd->size() == 1u);
    EXPECT_EQ((*upd)[0].title, "Solaris Echoes");
    ASSERT_TRUE(db->replace_playlist_tracks("pl_0", std::span(tracks).subspan(10, 5)).has_value());
    auto rep = db->load_playlist_tracks("pl_0");
    ASSERT_TRUE(rep.has_value() && rep->size() == 5u);
    EXPECT_EQ((*rep)[0].id, "trk_10");
}

TEST_F(LibraryDbTest, AC1_MovedFromReturnsError) {
    auto db1 = LibraryDb::open(dir_ / "move.db");
    ASSERT_TRUE(db1.has_value());
    LibraryDb db2 = std::move(*db1);

    EXPECT_FALSE(db1->set_meta("k", "v").has_value());
    EXPECT_FALSE(db1->get_meta("k").has_value());
    EXPECT_FALSE(db1->load_playlists().has_value());
    EXPECT_FALSE(db1->load_liked_tracks().has_value());
    EXPECT_FALSE(db1->load_playlist_tracks("pl").has_value());
    EXPECT_FALSE(db1->search_tracks_fts("test").has_value());
    Track trk{"t1", "u1", "T", "A", "Alb", "url", 100};
    EXPECT_FALSE(db1->upsert_tracks(std::span(&trk, 1)).has_value());
    EXPECT_FALSE(db1->replace_playlist_tracks("pl", std::span(&trk, 1)).has_value());

    EXPECT_TRUE(db2.set_meta("k", "v").has_value());
    auto m = db2.get_meta("k");
    ASSERT_TRUE(m.has_value() && m->has_value());
    EXPECT_EQ(**m, "v");
}

TEST_F(LibraryDbTest, AC1_PlaylistTracksDoNotLeakIntoLikedTracks) {
    auto db = LibraryDb::open(dir_ / "playlist_leak.db");
    ASSERT_TRUE(db.has_value());

    Playlist pl{"pl_leak", "Leak Test", "user", {}, "snap", 1};
    ASSERT_TRUE(db->upsert_playlists(std::span(&pl, 1)).has_value());

    Track pl_track{"trk_pl_only", "spotify:track:pl1", "Playlist Only", "Artist", "Album", "",
                   200000};
    ASSERT_TRUE(db->replace_playlist_tracks("pl_leak", std::span(&pl_track, 1)).has_value());

    auto pl_tracks = db->load_playlist_tracks("pl_leak");
    ASSERT_TRUE(pl_tracks.has_value());
    ASSERT_EQ(pl_tracks->size(), 1u);
    EXPECT_EQ((*pl_tracks)[0].id, "trk_pl_only");

    auto liked = db->load_liked_tracks();
    ASSERT_TRUE(liked.has_value());
    EXPECT_TRUE(liked->empty());

    auto fts = db->search_tracks_fts("Playlist Only");
    ASSERT_TRUE(fts.has_value());
    EXPECT_EQ(fts->size(), 1u);

    ASSERT_TRUE(db->upsert_tracks(std::span(&pl_track, 1)).has_value());
    auto liked_after = db->load_liked_tracks();
    ASSERT_TRUE(liked_after.has_value());
    EXPECT_EQ(liked_after->size(), 1u);
    EXPECT_EQ((*liked_after)[0].id, "trk_pl_only");
}

TEST_F(LibraryDbTest, ArtistAndAlbumCacheRoundTripAndLruEviction) {
    auto db = LibraryDb::open(":memory:");
    ASSERT_TRUE(db.has_value());

    Track t1{"t1", "spotify:track:t1", "Song 1", "Art 1", "Alb 1", "", 180000};
    Album a1{"alb1", "spotify:album:alb1", "Alb 1", "Art 1", "", "2024", 10};
    Album a2{"alb2", "spotify:album:alb2", "Alb 2", "Art 1", "", "2025", 12};

    ASSERT_TRUE(db->save_artist_top_tracks("art1", std::span(&t1, 1), 2).has_value());
    std::vector<Album> albums{a1, a2};
    ASSERT_TRUE(db->save_artist_albums("art1", albums, "https://api.spotify.com/v1/next", false, 2)
                    .has_value());

    auto loaded = db->load_artist_cache("art1");
    ASSERT_TRUE(loaded.has_value());
    ASSERT_TRUE(loaded->has_value());
    EXPECT_EQ((*loaded)->top_tracks.size(), 1u);
    EXPECT_EQ((*loaded)->albums.size(), 2u);
    EXPECT_EQ((*loaded)->albums_next_url, "https://api.spotify.com/v1/next");
    EXPECT_FALSE((*loaded)->albums_complete);
    EXPECT_GT((*loaded)->top_tracks_fetched_at, 0);
    EXPECT_GT((*loaded)->albums_fetched_at, 0);

    // LRU eviction with max_cached_artists = 2: insert art2, art3 -> art1 evicted
    ASSERT_TRUE(db->save_artist_albums("art2", albums, "", true, 2).has_value());
    ASSERT_TRUE(db->save_artist_albums("art3", albums, "", true, 2).has_value());
    auto evicted = db->load_artist_cache("art1");
    ASSERT_TRUE(evicted.has_value());
    EXPECT_FALSE(evicted->has_value());
    auto kept = db->load_artist_cache("art3");
    ASSERT_TRUE(kept.has_value());
    ASSERT_TRUE(kept->has_value());
    EXPECT_TRUE((*kept)->albums_complete);

    // Album tracks cache + invalidation
    ASSERT_TRUE(db->save_album_tracks("alb1", std::span(&t1, 1), 2).has_value());
    auto alb_loaded = db->load_album_tracks("alb1");
    ASSERT_TRUE(alb_loaded.has_value());
    ASSERT_TRUE(alb_loaded->has_value());
    ASSERT_EQ((*alb_loaded)->tracks.size(), 1u);
    EXPECT_EQ((*alb_loaded)->tracks[0].id, "t1");
    EXPECT_GT((*alb_loaded)->fetched_at, 0);

    ASSERT_TRUE(db->invalidate_album_cache("alb1").has_value());
    auto alb_after = db->load_album_tracks("alb1");
    ASSERT_TRUE(alb_after.has_value());
    EXPECT_FALSE(alb_after->has_value());

    // Touch metadata and load recent cached artists / albums
    Artist ra{"art3", "spotify:artist:art3", "Recent Artist 3", "https://img/a3"};
    ASSERT_TRUE(db->touch_artist_cache(ra, 10).has_value());
    auto recent_art = db->load_recent_cached_artists(10);
    ASSERT_TRUE(recent_art.has_value());
    ASSERT_EQ(recent_art->size(), 1u);
    EXPECT_EQ((*recent_art)[0].id, "art3");
    EXPECT_EQ((*recent_art)[0].name, "Recent Artist 3");

    ASSERT_TRUE(db->touch_album_cache(a2, 10).has_value());
    auto recent_alb = db->load_recent_cached_albums(10);
    ASSERT_TRUE(recent_alb.has_value());
    ASSERT_EQ(recent_alb->size(), 1u);
    EXPECT_EQ((*recent_alb)[0].id, "alb2");
    EXPECT_EQ((*recent_alb)[0].name, "Alb 2");
}

}  // namespace
}  // namespace sppoti::core
