#include <memory>
#include <span>
#include <vector>

#include "core/audio/audio_engine.hpp"
#include "core/audio/ring_buffer.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

class PushSource final : public core::IPcmSource {
public:
    void set_callbacks(PcmCallback on_pcm, EndCallback, ErrorCallback) override {
        on_pcm_ = std::move(on_pcm);
    }
    bool open(std::string_view, uint32_t) override { return true; }
    void pause() override {}
    void resume() override {}
    void seek_ms(uint32_t) override {}
    void stop() override {}
    void emit(std::span<const float> samples) {
        if (on_pcm_) on_pcm_(samples);
    }

private:
    PcmCallback on_pcm_{};
};

class PullOutput final : public core::IAudioOutput {
public:
    void set_render_callback(RenderCallback cb, void* userdata) override {
        cb_ = cb;
        userdata_ = userdata;
    }
    void set_error_callback(ErrorCallback) override {}
    bool start() override { return true; }
    void stop() override {}
    uint32_t sample_rate() const override { return core::kAudioSampleRate; }
    uint32_t channels() const override { return core::kAudioChannels; }
    void pull(float* dst, size_t frames) { cb_(dst, frames, userdata_); }

private:
    RenderCallback cb_{nullptr};
    void* userdata_{nullptr};
};

void BM_RingPushPop(benchmark::State& state) {
    const size_t frames = static_cast<size_t>(state.range(0));
    const size_t samples = frames * core::kAudioChannels;
    core::RingBuffer<float> ring(samples * 4);
    std::vector<float> src(samples, 0.25f);
    std::vector<float> dst(samples, 0.0f);
    for (auto _ : state) {
        size_t pushed = ring.push(src);
        size_t popped = ring.pop(dst);
        benchmark::DoNotOptimize(pushed);
        benchmark::DoNotOptimize(popped);
        benchmark::DoNotOptimize(dst.front());
    }
    state.SetBytesProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(samples) * static_cast<int64_t>(sizeof(float)) *
                            2);
}
BENCHMARK(BM_RingPushPop)->Name("ring/push_pop")->Arg(64)->Arg(256)->Arg(1024);

// Times render_frames at volume 0.5. The matching push stays in the loop so the pop hits PCM
// instead of the underrun fill. The ring bench above isolates that copy.
void BM_RenderFrames(benchmark::State& state) {
    const size_t frames = static_cast<size_t>(state.range(0));
    const size_t samples = frames * core::kAudioChannels;
    auto source = std::make_unique<PushSource>();
    auto* source_ptr = source.get();
    auto output = std::make_unique<PullOutput>();
    auto* output_ptr = output.get();
    core::AudioEngine engine(std::move(source), std::move(output));
    engine.set_volume(0.5f);
    std::vector<float> pcm(samples, 0.2f);
    std::vector<float> out(samples, 0.0f);
    for (auto _ : state) {
        source_ptr->emit(pcm);
        output_ptr->pull(out.data(), frames);
        benchmark::DoNotOptimize(out.front());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(frames));
}
BENCHMARK(BM_RenderFrames)->Name("audio/render_frames")->Arg(64)->Arg(256)->Arg(1024);

}  // namespace
}  // namespace sppoti::bench
