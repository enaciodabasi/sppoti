#include "app/models/art_image_provider.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QImageReader>
#include <QThreadPool>

namespace sppoti::app {

ArtImageResponse::ArtImageResponse(const QString& id, const QSize& requestedSize,
                                   std::shared_ptr<sppoti::core::ImageCache> cache)
    : id_(id), requested_size_(requestedSize), cache_(std::move(cache)) {
    QThreadPool::globalInstance()->start([this]() { execute(); });
}

void ArtImageResponse::execute() {
    if (cancelled_.load() || !cache_) {
        emit finished();
        return;
    }

    auto fut = cache_->get_async(id_.toStdString());
    auto result = fut.get();
    if (cancelled_.load()) {
        emit finished();
        return;
    }

    if (result.has_value()) {
        QByteArray raw =
            QByteArray::fromRawData(reinterpret_cast<const char*>(result->bytes.data()),
                                    static_cast<qsizetype>(result->bytes.size()));
        QBuffer buf(&raw);
        buf.open(QIODevice::ReadOnly);

        QImageReader reader(&buf);
        const QSize target = (requested_size_.isValid() && requested_size_.width() > 0 &&
                              requested_size_.height() > 0)
                                 ? requested_size_
                                 : QSize(256, 256);
        const QSize orig = reader.size();
        if (orig.isValid() && (orig.width() > target.width() || orig.height() > target.height())) {
            reader.setScaledSize(orig.scaled(target, Qt::KeepAspectRatio));
        }

        QImage img = reader.read();
        if (!img.isNull()) {
            image_ = std::move(img);
        } else {
            error_string_ = QStringLiteral("Failed to decode image data");
        }
    } else {
        error_string_ = QString::fromStdString(result.error().message);
    }
    emit finished();
}

}  // namespace sppoti::app
