#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "core/app_service.hpp"
#include "core/types.hpp"

namespace sppoti::app {

class MprisAdapter;

class MediaPlayer2Adaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes)

public:
    explicit MediaPlayer2Adaptor(MprisAdapter* parent);
    bool canQuit() const { return true; }
    bool canRaise() const { return true; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("Sppoti"); }
    QStringList supportedUriSchemes() const { return {QStringLiteral("spotify")}; }
    QStringList supportedMimeTypes() const { return {}; }

public slots:
    void Raise();
    void Quit();
};

class MediaPlayer2PlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(double MinimumRate READ minimumRate)
    Q_PROPERTY(double MaximumRate READ maximumRate)
    Q_PROPERTY(bool CanControl READ canControl)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)

public:
    explicit MediaPlayer2PlayerAdaptor(MprisAdapter* parent);
    QString playbackStatus() const;
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double vol);
    qlonglong position() const;
    double rate() const { return 1.0; }
    void setRate(double) {}
    double minimumRate() const { return 1.0; }
    double maximumRate() const { return 1.0; }
    bool canControl() const { return true; }
    bool canPlay() const { return true; }
    bool canPause() const { return true; }
    bool canSeek() const { return true; }
    bool canGoNext() const { return true; }
    bool canGoPrevious() const { return true; }
    QString loopStatus() const;
    void setLoopStatus(const QString& loop_status);
    bool shuffle() const;
    void setShuffle(bool shuffle);

public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong Offset);
    void SetPosition(const QDBusObjectPath& TrackId, qlonglong Position);
    void OpenUri(const QString& Uri);

signals:
    void Seeked(qlonglong Position);

private:
    MprisAdapter* adapter_;
};

class MprisAdapter : public QObject {
    Q_OBJECT

public:
    explicit MprisAdapter(std::shared_ptr<sppoti::core::AppService> app_service,
                          const QDBusConnection& connection = QDBusConnection::sessionBus(),
                          QObject* parent = nullptr);
    ~MprisAdapter() override;
    MprisAdapter(const MprisAdapter&) = delete;
    MprisAdapter& operator=(const MprisAdapter&) = delete;

    static QString trackObjectPath(const std::string& track_id);

    QString playbackStatus() const;
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double vol);
    qlonglong position() const;
    QString loopStatus() const;
    void setLoopStatus(const QString& loop_status);
    bool shuffle() const;
    void setShuffle(bool shuffle);

    void play();
    void pause();
    void playPause();
    void stop();
    void next();
    void previous();
    void seek(qlonglong offset_us);
    void setPosition(const QDBusObjectPath& track_id, qlonglong position_us);
    void openUri(const QString& uri);

private:
    void applySnapshot(const sppoti::core::StateSnapshot& snapshot, bool initial = false);
    void emitPropertiesChanged(const QString& interface_name, const QVariantMap& changed);
    void emitSeeked(qlonglong position_us);
    static QVariantMap buildMetadata(const std::optional<sppoti::core::Track>& track);

    std::shared_ptr<sppoti::core::AppService> app_service_;
    QDBusConnection connection_;
    uint64_t sub_id_{0};
    MediaPlayer2Adaptor* root_adaptor_{nullptr};
    MediaPlayer2PlayerAdaptor* player_adaptor_{nullptr};

    QString cached_status_{QStringLiteral("Stopped")};
    QVariantMap cached_metadata_{};
    double cached_volume_{1.0};
    bool is_registered_{false};
};

}  // namespace sppoti::app
