#include "app/models/art_image_loader.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QPixmapCache>
#include <QPointer>
#include <QThreadPool>

namespace sppoti::app {

ArtImageLoader::ArtImageLoader(std::shared_ptr<sppoti::core::ImageCache> cache, QObject* parent)
    : QObject(parent), cache_(std::move(cache)) {}

QString ArtImageLoader::cacheKey(const QString& url, const QSize& size) {
    const int w = size.width() > 0 ? size.width() : 256;
    const int h = size.height() > 0 ? size.height() : 256;
    return QStringLiteral("art:%1x%2:%3").arg(w).arg(h).arg(url);
}

QPixmap ArtImageLoader::cachedPixmap(const QString& url, const QSize& size) const {
    if (url.isEmpty()) return {};
    QPixmap pm;
    if (QPixmapCache::find(cacheKey(url, size), &pm)) {
        return pm;
    }
    return {};
}

void ArtImageLoader::requestImage(const QString& url, const QSize& size) {
    if (url.isEmpty()) return;

    const QSize target =
        (size.isValid() && size.width() > 0 && size.height() > 0) ? size : QSize(256, 256);
    const QString key = cacheKey(url, target);

    QPixmap existing;
    if (QPixmapCache::find(key, &existing)) {
        emit imageLoaded(url, target, existing);
        return;
    }

    if (in_flight_.contains(key)) return;
    if (!cache_) {
        emit imageFailed(url, target, QStringLiteral("Image cache unavailable"));
        return;
    }

    in_flight_.insert(key);
    QPointer<ArtImageLoader> self(this);
    auto cache = cache_;

    QThreadPool::globalInstance()->start([self, cache, url, target, key]() {
        auto result = cache->get_async(url.toStdString()).get();
        QImage decoded;
        QString error;

        if (result.has_value()) {
            QByteArray raw =
                QByteArray::fromRawData(reinterpret_cast<const char*>(result->bytes.data()),
                                        static_cast<qsizetype>(result->bytes.size()));
            QBuffer buf(&raw);
            buf.open(QIODevice::ReadOnly);

            QImageReader reader(&buf);
            const QSize orig = reader.size();
            if (orig.isValid() &&
                (orig.width() > target.width() || orig.height() > target.height())) {
                reader.setScaledSize(orig.scaled(target, Qt::KeepAspectRatioByExpanding));
            }
            decoded = reader.read();
            if (decoded.isNull()) {
                error = QStringLiteral("Failed to decode image data");
            }
        } else {
            error = QString::fromStdString(result.error().message);
        }

        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [self, url, target, key, decoded = std::move(decoded), error = std::move(error)]() {
                if (!self) return;
                self->in_flight_.remove(key);
                if (!decoded.isNull()) {
                    QPixmap pm = QPixmap::fromImage(decoded);
                    QPixmapCache::insert(key, pm);
                    emit self->imageLoaded(url, target, pm);
                } else {
                    emit self->imageFailed(url, target, error);
                }
            },
            Qt::QueuedConnection);
    });
}

}  // namespace sppoti::app
