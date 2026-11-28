#include "app/platform/mpris_adapter.hpp"

#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QEventLoop>
#include <QGuiApplication>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVariant>
#include <QVariantMap>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/app_service.hpp"
#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"
#include "core/auth/secret_store.hpp"
#include "core/types.hpp"

namespace sppoti::app::test {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr const char* kMprisService = "org.mpris.MediaPlayer2.sppoti";
constexpr const char* kMprisObjectPath = "/org/mpris/MediaPlayer2";
constexpr const char* kRootInterface = "org.mpris.MediaPlayer2";
constexpr const char* kPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr const char* kPropertiesInterface = "org.freedesktop.DBus.Properties";

class FakeSecretStore : public sppoti::core::ISecretStore {
public:
    std::expected<void, sppoti::core::AppError> store_tokens(
        const sppoti::core::AuthTokens& tokens) override {
        tokens_ = tokens;
        return {};
    }

    std::expected<sppoti::core::AuthTokens, sppoti::core::AppError> load_tokens() override {
        if (!tokens_) {
            return std::unexpected(sppoti::core::AppError{-1, "No tokens stored", false});
        }
        return *tokens_;
    }

    std::expected<void, sppoti::core::AppError> clear_tokens() override {
        tokens_.reset();
        return {};
    }

private:
    std::optional<sppoti::core::AuthTokens> tokens_;
};

class FakeHttpClient : public sppoti::core::IHttpClient {
public:
    std::expected<sppoti::core::HttpResponse, sppoti::core::AppError> send(
        const sppoti::core::HttpRequest&) override {
        return sppoti::core::HttpResponse{200, {}, "{}"};
    }
};

std::shared_ptr<sppoti::core::AppService> make_test_app_service(const fs::path& base_dir) {
    sppoti::core::AppServiceDeps deps{
        .db_path = base_dir / "library.db",
        .cache_dir = base_dir / "cache",
        .http_client = std::make_shared<FakeHttpClient>(),
        .secret_store = std::make_shared<FakeSecretStore>(),
        .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
        .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
    };
    return std::make_shared<sppoti::core::AppService>(std::move(deps));
}

std::vector<sppoti::core::Track> make_test_tracks(size_t count) {
    std::vector<sppoti::core::Track> tracks(count);
    for (size_t i = 0; i < count; ++i) {
        const std::string id = "track_" + std::to_string(i + 1);
        tracks[i].id = id;
        tracks[i].uri = "spotify:track:" + id;
        tracks[i].title = "Track Title " + std::to_string(i + 1);
        tracks[i].artist = "Artist " + std::to_string(i + 1);
        tracks[i].album = "Album " + std::to_string(i + 1);
        tracks[i].art_url = "https://example.com/art/" + id + ".png";
        tracks[i].duration_ms = 180000 + static_cast<uint32_t>(i * 5000);
    }
    return tracks;
}

bool wait_for_condition(std::function<bool()> condition, int timeout_ms = 3000) {
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                 start)
               .count() < timeout_ms) {
        if (condition()) return true;
        QTest::qWait(20);
    }
    return condition();
}

class PropertiesChangedSpy : public QObject {
    Q_OBJECT
public:
    struct Record {
        QString interface_name;
        QVariantMap changed_properties;
        QStringList invalidated_properties;
    };
    QList<Record> records;

public Q_SLOTS:
    void onPropertiesChanged(const QString& iface, const QVariantMap& changed,
                             const QStringList& invalidated) {
        records.append({iface, changed, invalidated});
    }
};

class SeekedSpy : public QObject {
    Q_OBJECT
public:
    QList<qlonglong> positions;

public Q_SLOTS:
    void onSeeked(qlonglong position) { positions.append(position); }
};

}  // namespace

// =============================================================================
// AC1 (R12): D-Bus registration, Root & Player properties, PropertiesChanged
// =============================================================================

TEST(MprisAdapterTest, AC1_RegistersMprisServiceAndExposesRootProperties) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac1_root";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    EXPECT_TRUE(wait_for_condition(
        [&]() { return bus.interface()->isServiceRegistered(kMprisService).value(); }));

    QDBusInterface root_iface(kMprisService, kMprisObjectPath, kRootInterface, bus);
    ASSERT_TRUE(root_iface.isValid()) << root_iface.lastError().message().toStdString();

    EXPECT_EQ(root_iface.property("Identity").toString().toStdString(), "Sppoti");
    EXPECT_TRUE(root_iface.property("CanQuit").toBool());
    EXPECT_TRUE(root_iface.property("CanRaise").toBool());
    EXPECT_FALSE(root_iface.property("HasTrackList").toBool());

    fs::remove_all(test_dir, ec);
}

TEST(MprisAdapterTest, AC1_ServesInitialPlaybackStatusVolumePositionMetadata) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac1_props";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    QDBusInterface player_iface(kMprisService, kMprisObjectPath, kPlayerInterface, bus);
    ASSERT_TRUE(player_iface.isValid()) << player_iface.lastError().message().toStdString();

    EXPECT_EQ(player_iface.property("PlaybackStatus").toString().toStdString(), "Stopped");
    EXPECT_NEAR(player_iface.property("Volume").toDouble(), 1.0, 0.05);
    EXPECT_EQ(player_iface.property("Position").toLongLong(), 0);
    EXPECT_TRUE(player_iface.property("CanControl").toBool());

    fs::remove_all(test_dir, ec);
}

TEST(MprisAdapterTest, AC1_UpdatesPlaybackStatusAndMetadataAndEmitsPropertiesChanged) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac1_signals";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    PropertiesChangedSpy prop_spy;
    const bool connected =
        bus.connect(QString::fromLatin1(kMprisService), QString::fromLatin1(kMprisObjectPath),
                    QString::fromLatin1(kPropertiesInterface), QStringLiteral("PropertiesChanged"),
                    &prop_spy, SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    ASSERT_TRUE(connected);

    const auto tracks = make_test_tracks(3);
    app_service->playTrack(tracks[0].uri, tracks, 0);

    QDBusInterface player_iface(kMprisService, kMprisObjectPath, kPlayerInterface, bus);
    ASSERT_TRUE(player_iface.isValid());

    EXPECT_TRUE(wait_for_condition(
        [&]() { return player_iface.property("PlaybackStatus").toString() == "Playing"; }));

    // Verify metadata over D-Bus
    const QVariantMap metadata = player_iface.property("Metadata").toMap();
    EXPECT_FALSE(metadata.isEmpty());
    EXPECT_EQ(metadata.value("xesam:title").toString().toStdString(), tracks[0].title);
    EXPECT_EQ(metadata.value("xesam:album").toString().toStdString(), tracks[0].album);
    EXPECT_EQ(metadata.value("mpris:artUrl").toString().toStdString(), tracks[0].art_url);
    EXPECT_EQ(metadata.value("mpris:length").toLongLong(),
              static_cast<qlonglong>(tracks[0].duration_ms) * 1000);

    // Verify artist field is either string or string list containing the artist
    if (metadata.value("xesam:artist").canConvert<QStringList>()) {
        const QStringList artists = metadata.value("xesam:artist").toStringList();
        EXPECT_FALSE(artists.isEmpty());
        EXPECT_EQ(artists.first().toStdString(), tracks[0].artist);
    } else {
        EXPECT_EQ(metadata.value("xesam:artist").toString().toStdString(), tracks[0].artist);
    }

    // Verify PropertiesChanged signal was received for org.mpris.MediaPlayer2.Player
    EXPECT_TRUE(wait_for_condition([&]() {
        for (const auto& rec : prop_spy.records) {
            if (rec.interface_name == kPlayerInterface &&
                (rec.changed_properties.contains("PlaybackStatus") ||
                 rec.changed_properties.contains("Metadata"))) {
                return true;
            }
        }
        return false;
    }));

    fs::remove_all(test_dir, ec);
}

// =============================================================================
// AC2 (R12): D-Bus control methods (Play/Pause/PlayPause/Stop/Next/Prev/Seek/SetPos/Vol)
// =============================================================================

TEST(MprisAdapterTest, AC2_DbusControlMethodsInvokeAppService) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac2_ctrl";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    const auto tracks = make_test_tracks(3);
    app_service->playTrack(tracks[0].uri, tracks, 0);

    QDBusInterface player_iface(kMprisService, kMprisObjectPath, kPlayerInterface, bus);
    ASSERT_TRUE(player_iface.isValid());

    ASSERT_TRUE(wait_for_condition(
        [&]() { return player_iface.property("PlaybackStatus").toString() == "Playing"; }));

    // Pause via D-Bus
    QDBusMessage reply = player_iface.call("Pause");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition([&]() {
        return player_iface.property("PlaybackStatus").toString() == "Paused" &&
               app_service->snapshot().playback.status == sppoti::core::PlaybackStatus::Paused;
    }));

    // Play via D-Bus
    reply = player_iface.call("Play");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition([&]() {
        return player_iface.property("PlaybackStatus").toString() == "Playing" &&
               app_service->snapshot().playback.status == sppoti::core::PlaybackStatus::Playing;
    }));

    // PlayPause toggle via D-Bus
    reply = player_iface.call("PlayPause");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition(
        [&]() { return player_iface.property("PlaybackStatus").toString() == "Paused"; }));

    reply = player_iface.call("PlayPause");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition(
        [&]() { return player_iface.property("PlaybackStatus").toString() == "Playing"; }));

    // Next track via D-Bus
    reply = player_iface.call("Next");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition([&]() {
        const auto snap = app_service->snapshot();
        return snap.playback.current_track && snap.playback.current_track->id == tracks[1].id;
    }));

    // Previous track via D-Bus
    reply = player_iface.call("Previous");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition([&]() {
        const auto snap = app_service->snapshot();
        return snap.playback.current_track && snap.playback.current_track->id == tracks[0].id;
    }));

    // Stop via D-Bus
    reply = player_iface.call("Stop");
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);
    EXPECT_TRUE(wait_for_condition([&]() {
        const QString status = player_iface.property("PlaybackStatus").toString();
        return status == "Stopped" || status == "Paused";
    }));

    fs::remove_all(test_dir, ec);
}

TEST(MprisAdapterTest, AC2_SeekAndSetPositionEmitSeekedAndAffectPosition) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac2_seek";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    SeekedSpy seek_spy;
    const bool connected =
        bus.connect(QString::fromLatin1(kMprisService), QString::fromLatin1(kMprisObjectPath),
                    QString::fromLatin1(kPlayerInterface), QStringLiteral("Seeked"), &seek_spy,
                    SLOT(onSeeked(qlonglong)));
    ASSERT_TRUE(connected);

    const auto tracks = make_test_tracks(2);
    app_service->playTrack(tracks[0].uri, tracks, 0);

    QDBusInterface player_iface(kMprisService, kMprisObjectPath, kPlayerInterface, bus);
    ASSERT_TRUE(player_iface.isValid());

    ASSERT_TRUE(wait_for_condition(
        [&]() { return player_iface.property("PlaybackStatus").toString() == "Playing"; }));

    // Relative seek forward by 15 seconds (+15,000,000 microseconds)
    constexpr qlonglong kOffsetUs = 15'000'000;
    QDBusMessage reply = player_iface.call("Seek", kOffsetUs);
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);

    EXPECT_TRUE(wait_for_condition(
        [&]() { return app_service->snapshot().playback.position_ms >= 14000; }));

    EXPECT_TRUE(wait_for_condition([&]() { return !seek_spy.positions.isEmpty(); }));

    // Absolute SetPosition: 40 seconds (40,000,000 microseconds)
    constexpr qlonglong kTargetPositionUs = 40'000'000;
    const QVariant track_id_var = player_iface.property("Metadata").toMap().value("mpris:trackid");
    const QString track_id_str = track_id_var.isValid()
                                     ? track_id_var.toString()
                                     : QStringLiteral("/org/mpris/MediaPlayer2/track/track_1");

    reply = player_iface.call("SetPosition", QVariant::fromValue(QDBusObjectPath(track_id_str)),
                              kTargetPositionUs);
    EXPECT_EQ(reply.type(), QDBusMessage::ReplyMessage);

    EXPECT_TRUE(wait_for_condition(
        [&]() { return app_service->snapshot().playback.position_ms == 40000; }));

    fs::remove_all(test_dir, ec);
}

TEST(MprisAdapterTest, AC2_SetVolumeUpdatesAppServiceAndDbus) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        GTEST_SKIP() << "Session D-Bus is not connected. Run under dbus-run-session.";
    }

    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac2_vol";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);
    MprisAdapter adapter(app_service, bus);

    QDBusInterface player_iface(kMprisService, kMprisObjectPath, kPlayerInterface, bus);
    ASSERT_TRUE(player_iface.isValid());

    // Set Volume to 0.65 via D-Bus property set
    player_iface.setProperty("Volume", 0.65);

    EXPECT_TRUE(wait_for_condition(
        [&]() { return std::abs(app_service->snapshot().playback.volume - 0.65f) < 0.02f; }));
    EXPECT_NEAR(player_iface.property("Volume").toDouble(), 0.65, 0.05);

    fs::remove_all(test_dir, ec);
}

// =============================================================================
// AC3 (R12): Clean startup and failure tolerance when session D-Bus is unavailable
// =============================================================================

TEST(MprisAdapterTest, AC3_CleanStartupWhenDbusUnavailable) {
    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_mpris_ac3_offline";
    std::error_code ec;
    fs::remove_all(test_dir, ec);
    fs::create_directories(test_dir, ec);

    auto app_service = make_test_app_service(test_dir);

    // Create a disconnected D-Bus connection to simulate environment without D-Bus daemon
    QDBusConnection disconnected_bus = QDBusConnection::connectToBus(
        QStringLiteral("unix:path=/tmp/sppoti_nonexistent_dbus_socket_test"),
        QStringLiteral("disconnected_test_bus"));
    ASSERT_FALSE(disconnected_bus.isConnected());

    // MprisAdapter must not crash or throw when bus is unavailable
    EXPECT_NO_THROW({
        MprisAdapter adapter(app_service, disconnected_bus);

        // Core AppService state changes must still work cleanly
        const auto tracks = make_test_tracks(2);
        app_service->playTrack(tracks[0].uri, tracks, 0);
        app_service->togglePlayPause();
        app_service->setVolume(0.5f);
        app_service->seekMs(5000);
        QTest::qWait(50);
    });

    QDBusConnection::disconnectFromBus(QStringLiteral("disconnected_test_bus"));
    fs::remove_all(test_dir, ec);
}

}  // namespace sppoti::app::test

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

#include "mpris_adapter_test.moc"
