#include "app/models/art_image_loader.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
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

bool ArtImageLoader::hasCachedRoundedPixmap(const QString& url, const QSize& displaySize,
                                            int radius) const {
    if (url.isEmpty() || !displaySize.isValid()) return false;
    const QString roundKey = QStringLiteral("rnd:%1x%2:r%3:%4")
                                 .arg(displaySize.width())
                                 .arg(displaySize.height())
                                 .arg(radius)
                                 .arg(url);
    QPixmap dummy;
    return QPixmapCache::find(roundKey, &dummy);
}

QPixmap ArtImageLoader::cachedRoundedPixmap(const QString& url, const QSize& displaySize,
                                            int radius, const QColor& fallbackBg) const {
    if (!displaySize.isValid() || displaySize.width() <= 0 || displaySize.height() <= 0) {
        return {};
    }

    const QString roundKey = url.isEmpty() ? QStringLiteral("rnd:empty:%1x%2:r%3:%4")
                                                 .arg(displaySize.width())
                                                 .arg(displaySize.height())
                                                 .arg(radius)
                                                 .arg(fallbackBg.rgba())
                                           : QStringLiteral("rnd:%1x%2:r%3:%4")
                                                 .arg(displaySize.width())
                                                 .arg(displaySize.height())
                                                 .arg(radius)
                                                 .arg(url);

    QPixmap cached;
    if (QPixmapCache::find(roundKey, &cached)) {
        return cached;
    }

    QPixmap src;
    if (!url.isEmpty()) {
        src = cachedPixmap(url, displaySize);
        if (src.isNull()) {
            src = cachedPixmap(url, displaySize * 2);
        }
        if (src.isNull()) {
            return cachedRoundedPixmap(QString{}, displaySize, radius, fallbackBg);
        }
    }

    QPixmap out(displaySize);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, displaySize.width(), displaySize.height()), radius, radius);
    p.setClipPath(clip);
    p.fillRect(QRect(QPoint(0, 0), displaySize), fallbackBg);

    if (!src.isNull()) {
        QPixmap scaled =
            src.scaled(displaySize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int x = (displaySize.width() - scaled.width()) / 2;
        const int y = (displaySize.height() - scaled.height()) / 2;
        p.drawPixmap(x, y, scaled);
    }

    QPixmapCache::insert(roundKey, out);
    return out;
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

    if (in_flight_.contains(key) || failed_keys_.contains(key)) return;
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
            if (!decoded.isNull() && decoded.size() != target) {
                decoded = decoded.scaled(target, Qt::KeepAspectRatioByExpanding,
                                         Qt::SmoothTransformation);
            }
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
                    self->failed_keys_.insert(key);
                    emit self->imageFailed(url, target, error);
                }
            },
            Qt::QueuedConnection);
    });
}

}  // namespace sppoti::app
