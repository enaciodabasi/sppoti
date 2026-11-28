#include "app/platform/mpris_adapter.hpp"

#include <QCoreApplication>
#include <QDBusError>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QPointer>
#include <QWindow>
#include <cmath>

namespace sppoti::app {

MediaPlayer2Adaptor::MediaPlayer2Adaptor(MprisAdapter* parent) : QDBusAbstractAdaptor(parent) {
    setAutoRelaySignals(true);
}

void MediaPlayer2Adaptor::Raise() {
    for (auto* window : QGuiApplication::topLevelWindows()) {
        if (window) {
            window->show();
            window->raise();
            window->requestActivate();
        }
    }
}

void MediaPlayer2Adaptor::Quit() { QCoreApplication::quit(); }

MediaPlayer2PlayerAdaptor::MediaPlayer2PlayerAdaptor(MprisAdapter* parent)
    : QDBusAbstractAdaptor(parent), adapter_(parent) {
    setAutoRelaySignals(true);
}

QString MediaPlayer2PlayerAdaptor::playbackStatus() const {
    return adapter_ ? adapter_->playbackStatus() : QStringLiteral("Stopped");
}
QVariantMap MediaPlayer2PlayerAdaptor::metadata() const {
    return adapter_ ? adapter_->metadata() : QVariantMap{};
}
double MediaPlayer2PlayerAdaptor::volume() const { return adapter_ ? adapter_->volume() : 1.0; }
void MediaPlayer2PlayerAdaptor::setVolume(double vol) {
    if (adapter_) adapter_->setVolume(vol);
}
qlonglong MediaPlayer2PlayerAdaptor::position() const {
    return adapter_ ? adapter_->position() : 0;
}
QString MediaPlayer2PlayerAdaptor::loopStatus() const {
    return adapter_ ? adapter_->loopStatus() : QStringLiteral("None");
}
void MediaPlayer2PlayerAdaptor::setLoopStatus(const QString& s) {
    if (adapter_) adapter_->setLoopStatus(s);
}
bool MediaPlayer2PlayerAdaptor::shuffle() const { return adapter_ ? adapter_->shuffle() : false; }
void MediaPlayer2PlayerAdaptor::setShuffle(bool s) {
    if (adapter_) adapter_->setShuffle(s);
}

void MediaPlayer2PlayerAdaptor::Next() {
    if (adapter_) adapter_->next();
}
void MediaPlayer2PlayerAdaptor::Previous() {
    if (adapter_) adapter_->previous();
}
void MediaPlayer2PlayerAdaptor::Pause() {
    if (adapter_) adapter_->pause();
}
void MediaPlayer2PlayerAdaptor::PlayPause() {
    if (adapter_) adapter_->playPause();
}
void MediaPlayer2PlayerAdaptor::Stop() {
    if (adapter_) adapter_->stop();
}
void MediaPlayer2PlayerAdaptor::Play() {
    if (adapter_) adapter_->play();
}
void MediaPlayer2PlayerAdaptor::Seek(qlonglong Offset) {
    if (adapter_) adapter_->seek(Offset);
}
void MediaPlayer2PlayerAdaptor::SetPosition(const QDBusObjectPath& TrackId, qlonglong Position) {
    if (adapter_) adapter_->setPosition(TrackId, Position);
}
void MediaPlayer2PlayerAdaptor::OpenUri(const QString& Uri) {
    if (adapter_) adapter_->openUri(Uri);
}

MprisAdapter::MprisAdapter(std::shared_ptr<sppoti::core::AppService> app_service,
                           const QDBusConnection& connection, QObject* parent)
    : QObject(parent), app_service_(std::move(app_service)), connection_(connection) {
    root_adaptor_ = new MediaPlayer2Adaptor(this);
    player_adaptor_ = new MediaPlayer2PlayerAdaptor(this);

    if (app_service_) {
        applySnapshot(*app_service_->snapshot_shared(), /*initial=*/true);
        QPointer<MprisAdapter> self(this);
        sub_id_ = app_service_->subscribe_shared(
            [self](std::shared_ptr<const sppoti::core::StateSnapshot> snap) {
                QMetaObject::invokeMethod(
                    QCoreApplication::instance(),
                    [self, snap = std::move(snap)]() {
                        if (self && snap) self->applySnapshot(*snap, /*initial=*/false);
                    },
                    Qt::QueuedConnection);
            });
    }

    if (!connection_.isConnected()) {
        qWarning("MprisAdapter: Session D-Bus is not connected; MPRIS adapter disabled.");
        return;
    }
    if (!connection_.registerService(QStringLiteral("org.mpris.MediaPlayer2.sppoti"))) {
        qWarning("MprisAdapter: Failed to register D-Bus service org.mpris.MediaPlayer2.sppoti: %s",
                 qPrintable(connection_.lastError().message()));
    } else {
        is_registered_ = true;
    }
    if (!connection_.registerObject(QStringLiteral("/org/mpris/MediaPlayer2"), this,
                                    QDBusConnection::ExportAdaptors)) {
        qWarning("MprisAdapter: Failed to register D-Bus object /org/mpris/MediaPlayer2: %s",
                 qPrintable(connection_.lastError().message()));
    }
}

MprisAdapter::~MprisAdapter() {
    if (app_service_ && sub_id_ != 0) {
        app_service_->unsubscribe(sub_id_);
        sub_id_ = 0;
    }
    if (connection_.isConnected()) {
        connection_.unregisterObject(QStringLiteral("/org/mpris/MediaPlayer2"));
        if (is_registered_) {
            connection_.unregisterService(QStringLiteral("org.mpris.MediaPlayer2.sppoti"));
            is_registered_ = false;
        }
    }
}

QString MprisAdapter::trackObjectPath(const std::string& track_id) {
    if (track_id.empty()) return QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");
    QString sanitized;
    sanitized.reserve(static_cast<qsizetype>(track_id.size()));
    for (char c : track_id) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_') {
            sanitized.append(QChar::fromLatin1(c));
        } else {
            sanitized.append(QLatin1Char('_'));
        }
    }
    return QStringLiteral("/org/mpris/MediaPlayer2/track/") +
           (sanitized.isEmpty() ? QStringLiteral("unknown") : sanitized);
}

QVariantMap MprisAdapter::buildMetadata(const std::optional<sppoti::core::Track>& track) {
    if (!track.has_value()) return {};
    const auto& t = *track;
    QVariantMap meta;
    meta.insert(QStringLiteral("mpris:trackid"),
                QVariant::fromValue(QDBusObjectPath(trackObjectPath(t.id))));
    meta.insert(QStringLiteral("mpris:length"), static_cast<qlonglong>(t.duration_ms) * 1000);
    meta.insert(QStringLiteral("xesam:title"), QString::fromStdString(t.title));
    meta.insert(QStringLiteral("xesam:artist"), QStringList{QString::fromStdString(t.artist)});
    meta.insert(QStringLiteral("xesam:album"), QString::fromStdString(t.album));
    meta.insert(QStringLiteral("mpris:artUrl"), QString::fromStdString(t.art_url));
    if (!t.uri.empty()) meta.insert(QStringLiteral("xesam:url"), QString::fromStdString(t.uri));
    return meta;
}

QString MprisAdapter::playbackStatus() const {
    if (!app_service_) return QStringLiteral("Stopped");
    switch (app_service_->snapshot().playback.status) {
        case sppoti::core::PlaybackStatus::Playing:
        case sppoti::core::PlaybackStatus::Buffering:
            return QStringLiteral("Playing");
        case sppoti::core::PlaybackStatus::Paused:
            return QStringLiteral("Paused");
        case sppoti::core::PlaybackStatus::Stopped:
        case sppoti::core::PlaybackStatus::Error:
        default:
            return QStringLiteral("Stopped");
    }
}

QVariantMap MprisAdapter::metadata() const {
    return app_service_ ? buildMetadata(app_service_->snapshot().playback.current_track)
                        : QVariantMap{};
}

double MprisAdapter::volume() const {
    return app_service_ ? static_cast<double>(app_service_->snapshot().playback.volume) : 1.0;
}

void MprisAdapter::setVolume(double vol) {
    if (app_service_) app_service_->setVolume(static_cast<float>(std::clamp(vol, 0.0, 1.0)));
}

qlonglong MprisAdapter::position() const {
    return app_service_
               ? static_cast<qlonglong>(app_service_->snapshot().playback.position_ms) * 1000
               : 0;
}

QString MprisAdapter::loopStatus() const {
    if (!app_service_) return QStringLiteral("None");
    switch (app_service_->snapshot().queue.repeat) {
        case sppoti::core::RepeatMode::Off:
            return QStringLiteral("None");
        case sppoti::core::RepeatMode::Track:
            return QStringLiteral("Track");
        case sppoti::core::RepeatMode::Context:
            return QStringLiteral("Playlist");
    }
    return QStringLiteral("None");
}

void MprisAdapter::setLoopStatus(const QString& loop_status) {
    if (!app_service_) return;
    for (int i = 0; i < 3 && this->loopStatus() != loop_status; ++i) app_service_->cycleRepeat();
}

bool MprisAdapter::shuffle() const {
    return app_service_ ? app_service_->snapshot().queue.shuffle : false;
}

void MprisAdapter::setShuffle(bool shuffle) {
    if (app_service_) app_service_->setShuffle(shuffle);
}

void MprisAdapter::play() {
    if (app_service_ &&
        app_service_->snapshot().playback.status != sppoti::core::PlaybackStatus::Playing) {
        app_service_->togglePlayPause();
    }
}

void MprisAdapter::pause() {
    if (app_service_ &&
        app_service_->snapshot().playback.status == sppoti::core::PlaybackStatus::Playing) {
        app_service_->togglePlayPause();
    }
}

void MprisAdapter::playPause() {
    if (app_service_) app_service_->togglePlayPause();
}

void MprisAdapter::stop() {
    if (!app_service_) return;
    if (app_service_->snapshot().playback.status == sppoti::core::PlaybackStatus::Playing) {
        app_service_->togglePlayPause();
    }
    app_service_->seekMs(0);
}

void MprisAdapter::next() {
    if (app_service_) app_service_->nextTrack();
}
void MprisAdapter::previous() {
    if (app_service_) app_service_->previousTrack();
}

void MprisAdapter::seek(qlonglong offset_us) {
    if (!app_service_) return;
    const auto snap = app_service_->snapshot();
    const qlonglong cur_us = static_cast<qlonglong>(snap.playback.position_ms) * 1000;
    qlonglong new_us = std::max<qlonglong>(0, cur_us + offset_us);
    if (snap.playback.current_track && snap.playback.current_track->duration_ms > 0) {
        new_us = std::min<qlonglong>(
            new_us, static_cast<qlonglong>(snap.playback.current_track->duration_ms) * 1000);
    }
    app_service_->seekMs(static_cast<uint32_t>(new_us / 1000));
    emitSeeked(new_us);
}

void MprisAdapter::setPosition(const QDBusObjectPath& track_id, qlonglong position_us) {
    if (!app_service_ || position_us < 0) return;
    const auto snap = app_service_->snapshot();
    if (!snap.playback.current_track) return;
    const QString expected_path = trackObjectPath(snap.playback.current_track->id);
    if (!track_id.path().isEmpty() && track_id.path() != expected_path &&
        track_id.path() != QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack")) {
        return;
    }
    if (snap.playback.current_track->duration_ms > 0 &&
        position_us > static_cast<qlonglong>(snap.playback.current_track->duration_ms) * 1000) {
        return;
    }
    app_service_->seekMs(static_cast<uint32_t>(position_us / 1000));
    emitSeeked(position_us);
}

void MprisAdapter::openUri(const QString& uri) {
    if (app_service_) app_service_->playTrack(uri.toStdString(), {}, 0);
}

void MprisAdapter::applySnapshot(const sppoti::core::StateSnapshot& snap, bool initial) {
    const QString new_status = [&]() {
        switch (snap.playback.status) {
            case sppoti::core::PlaybackStatus::Playing:
            case sppoti::core::PlaybackStatus::Buffering:
                return QStringLiteral("Playing");
            case sppoti::core::PlaybackStatus::Paused:
                return QStringLiteral("Paused");
            case sppoti::core::PlaybackStatus::Stopped:
            case sppoti::core::PlaybackStatus::Error:
            default:
                return QStringLiteral("Stopped");
        }
    }();
    const QVariantMap new_metadata = buildMetadata(snap.playback.current_track);
    const double new_volume = static_cast<double>(snap.playback.volume);

    if (initial) {
        cached_status_ = new_status;
        cached_metadata_ = new_metadata;
        cached_volume_ = new_volume;
        return;
    }

    QVariantMap changed;
    if (new_status != cached_status_) {
        cached_status_ = new_status;
        changed.insert(QStringLiteral("PlaybackStatus"), cached_status_);
    }
    if (new_metadata != cached_metadata_) {
        cached_metadata_ = new_metadata;
        changed.insert(QStringLiteral("Metadata"), cached_metadata_);
    }
    if (std::abs(new_volume - cached_volume_) > 0.001) {
        cached_volume_ = new_volume;
        changed.insert(QStringLiteral("Volume"), cached_volume_);
    }
    if (!changed.isEmpty()) {
        emitPropertiesChanged(QStringLiteral("org.mpris.MediaPlayer2.Player"), changed);
    }
}

void MprisAdapter::emitPropertiesChanged(const QString& interface_name,
                                         const QVariantMap& changed) {
    if (!connection_.isConnected() || changed.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"),
                                                  QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
    msg << interface_name << changed << QStringList{};
    connection_.send(msg);
}

void MprisAdapter::emitSeeked(qlonglong position_us) {
    if (connection_.isConnected() && player_adaptor_) {
        emit player_adaptor_->Seeked(position_us);
    }
}

}  // namespace sppoti::app
