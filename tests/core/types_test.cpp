#include "core/types.hpp"

#include <gtest/gtest.h>

#include <concepts>
#include <type_traits>
#include <utility>

#if defined(QT_VERSION) || defined(QT_CORE_LIB) || defined(Q_OBJECT)
#error "sppoti_core headers must remain strictly free of Qt dependencies"
#endif

namespace sppoti::core {
namespace {

static_assert(std::is_scoped_enum_v<RepeatMode>);
static_assert(std::is_scoped_enum_v<PlaybackStatus>);
static_assert(std::equality_comparable<RepeatMode>);
static_assert(std::equality_comparable<PlaybackStatus>);

template <typename T>
class CoreValueTypeTest : public ::testing::Test {};

using CoreValueTypes = ::testing::Types<Track, Artist, Album, Playlist, QueueState, PlaybackState,
                                        AuthTokens, AppError, SearchResults, StateSnapshot>;

TYPED_TEST_SUITE(CoreValueTypeTest, CoreValueTypes);

// AC1, AC3: All core domain structs satisfy C++23 regular value semantics.
TYPED_TEST(CoreValueTypeTest, AC3_SatisfiesValueSemanticsAndDeterministicDefaults) {
    static_assert(std::regular<TypeParam>);

    const TypeParam a{};
    const TypeParam b{};
    EXPECT_EQ(a, b);

    TypeParam copied = a;
    EXPECT_EQ(copied, a);

    TypeParam moved = std::move(copied);
    EXPECT_EQ(moved, a);
}

TEST(CoreTypesTest, AC3_TrackDefaultsAndEquality) {
    const Track empty{};
    EXPECT_TRUE(empty.id.empty());
    EXPECT_TRUE(empty.uri.empty());
    EXPECT_TRUE(empty.title.empty());
    EXPECT_TRUE(empty.artist.empty());
    EXPECT_TRUE(empty.album.empty());
    EXPECT_TRUE(empty.art_url.empty());
    EXPECT_EQ(empty.duration_ms, 0u);

    Track populated{};
    populated.id = "trk_1";
    populated.uri = "spotify:track:trk_1";
    populated.title = "Song";
    populated.artist = "Artist";
    populated.album = "Album";
    populated.duration_ms = 215000;
    populated.art_url = "https://example.com/art.jpg";

    EXPECT_NE(populated, empty);

    Track modified = populated;
    EXPECT_EQ(modified, populated);
    modified.duration_ms += 1;
    EXPECT_NE(modified, populated);
}

TEST(CoreTypesTest, AC3_PlaylistAndAuthTokensDefaults) {
    const Playlist playlist{};
    EXPECT_TRUE(playlist.id.empty());
    EXPECT_TRUE(playlist.name.empty());
    EXPECT_TRUE(playlist.owner.empty());
    EXPECT_TRUE(playlist.art_url.empty());
    EXPECT_TRUE(playlist.snapshot_id.empty());
    EXPECT_EQ(playlist.track_count, 0u);

    AuthTokens tokens{};
    EXPECT_TRUE(tokens.access_token.empty());
    EXPECT_TRUE(tokens.refresh_token.empty());
    EXPECT_TRUE(tokens.scope.empty());
    EXPECT_EQ(tokens.expires_at_epoch, 0);

    AuthTokens updated = tokens;
    updated.access_token = "tok_abc";
    EXPECT_NE(updated, tokens);
}

TEST(CoreTypesTest, AC3_PlaybackStateDefaultsAndStatusTransitions) {
    const PlaybackState initial{};
    EXPECT_EQ(initial.status, PlaybackStatus::Stopped);
    EXPECT_EQ(initial.position_ms, 0u);
    EXPECT_FALSE(initial.muted);
    EXPECT_GE(initial.volume, 0.0f);
    EXPECT_LE(initial.volume, 1.0f);

    EXPECT_NE(PlaybackStatus::Stopped, PlaybackStatus::Buffering);
    EXPECT_NE(PlaybackStatus::Buffering, PlaybackStatus::Playing);
    EXPECT_NE(PlaybackStatus::Playing, PlaybackStatus::Paused);
    EXPECT_NE(PlaybackStatus::Paused, PlaybackStatus::Error);
    EXPECT_NE(RepeatMode::Off, RepeatMode::Track);

    PlaybackState playing = initial;
    playing.status = PlaybackStatus::Playing;
    playing.position_ms = 12000;
    playing.volume = 0.75f;
    playing.muted = true;
    EXPECT_NE(playing, initial);

    PlaybackState errored = playing;
    errored.status = PlaybackStatus::Error;
    EXPECT_NE(errored, playing);
}

TEST(CoreTypesTest, AC3_AppErrorDefaultsAndEquality) {
    const AppError none{};
    EXPECT_TRUE(none.message.empty());

    AppError auth_err{};
    auth_err.message = "Spotify Premium is required for local playback";
    EXPECT_NE(auth_err, none);

    const AppError copy = auth_err;
    EXPECT_EQ(copy, auth_err);
}

TEST(CoreTypesTest, AC3_StateSnapshotDefaultsAndValueIsolation) {
    const StateSnapshot initial{};
    EXPECT_FALSE(initial.authenticated);
    EXPECT_FALSE(initial.syncing);
    EXPECT_TRUE(initial.playlists.empty());
    EXPECT_TRUE(initial.active_tracks.empty());
    EXPECT_EQ(initial.playback, PlaybackState{});

    StateSnapshot updated = initial;
    updated.authenticated = true;
    updated.syncing = true;
    updated.playback.status = PlaybackStatus::Buffering;

    Playlist pl{};
    pl.id = "pl_1";
    pl.name = "Favorites";
    updated.playlists.push_back(std::move(pl));

    EXPECT_FALSE(initial.authenticated);
    EXPECT_TRUE(initial.playlists.empty());
    EXPECT_EQ(initial.playback.status, PlaybackStatus::Stopped);
    EXPECT_NE(updated, initial);
}

}  // namespace
}  // namespace sppoti::core
