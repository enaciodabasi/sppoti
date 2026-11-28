#pragma once

#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QSize>
#include <QString>
#include <memory>

#include "core/cache/image_cache.hpp"

namespace sppoti::app {

class ArtImageLoader : public QObject {
    Q_OBJECT

public:
    explicit ArtImageLoader(std::shared_ptr<sppoti::core::ImageCache> cache,
                            QObject* parent = nullptr);

    QPixmap cachedPixmap(const QString& url, const QSize& size) const;
    void requestImage(const QString& url, const QSize& size);

signals:
    void imageLoaded(const QString& url, const QSize& size, const QPixmap& pixmap);
    void imageFailed(const QString& url, const QSize& size, const QString& error);

private:
    static QString cacheKey(const QString& url, const QSize& size);

    std::shared_ptr<sppoti::core::ImageCache> cache_;
    QSet<QString> in_flight_;
};

}  // namespace sppoti::app
