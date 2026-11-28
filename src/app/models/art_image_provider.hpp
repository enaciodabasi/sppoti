#pragma once

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <atomic>
#include <memory>

#include "core/cache/image_cache.hpp"

namespace sppoti::app {

class ArtImageResponse : public QQuickImageResponse {
    Q_OBJECT

public:
    ArtImageResponse(const QString& id, const QSize& requestedSize,
                     std::shared_ptr<sppoti::core::ImageCache> cache);

    QQuickTextureFactory* textureFactory() const override {
        return image_.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(image_);
    }
    QString errorString() const override { return error_string_; }
    void cancel() override { cancelled_.store(true); }

private:
    void execute();

    QString id_;
    QSize requested_size_;
    std::shared_ptr<sppoti::core::ImageCache> cache_;
    QImage image_{};
    QString error_string_{};
    std::atomic<bool> cancelled_{false};
};

class ArtImageProvider : public QQuickAsyncImageProvider {
public:
    explicit ArtImageProvider(std::shared_ptr<sppoti::core::ImageCache> cache)
        : cache_(std::move(cache)) {}

    QQuickImageResponse* requestImageResponse(const QString& id,
                                              const QSize& requestedSize) override {
        return new ArtImageResponse(id, requestedSize, cache_);
    }

private:
    std::shared_ptr<sppoti::core::ImageCache> cache_;
};

}  // namespace sppoti::app
