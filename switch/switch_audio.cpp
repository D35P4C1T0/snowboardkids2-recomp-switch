#include "switch_audio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <thread>

#include <switch.h>

namespace sk2::switch_audio {
namespace {

constexpr uint32_t kOutputRate = 48000;
constexpr uint32_t kChannels = 2;
constexpr uint32_t kNumBuffers = 3;
constexpr uint32_t kChunkFrames = 512; // ~10.7 ms per hardware wavebuf (32 ms total HW ring)
constexpr uint32_t kChunkSamples = kChunkFrames * kChannels;
constexpr uint32_t kChunkBytes = kChunkSamples * sizeof(int16_t);
constexpr size_t kRingFrames = 16384; // ~341 ms stereo int16 ring buffer

struct State {
    AudioDriver driver{};
    AudioDriverWaveBuf wavebufs[kNumBuffers]{};
    int16_t* pool = nullptr;
    bool audren_ready = false;
    bool driver_ready = false;

    std::atomic<bool> running{false};
    std::thread feeder_thread;

    std::mutex mutex;
    std::array<int16_t, kRingFrames * kChannels> ring{};
    size_t read_pos = 0;
    size_t write_pos = 0;
    size_t queued_frames = 0;

    uint32_t input_rate = kOutputRate;
    std::array<float, kChannels> prev_frame{};
    double phase = 0.0;
    double catchup_rate = 0.0;
    bool has_prev = false;
    bool catching_up = false;
};

State g_audio;

int16_t clamp_s16(float sample) {
    const float clamped = std::clamp(sample, -32768.0f, 32767.0f);
    return static_cast<int16_t>(std::lrintf(clamped));
}

void push_frame_locked(int16_t left, int16_t right) {
    if (g_audio.queued_frames == kRingFrames) {
        g_audio.read_pos = (g_audio.read_pos + 1) % kRingFrames;
        g_audio.queued_frames--;
    }
    const size_t idx = g_audio.write_pos * kChannels;
    g_audio.ring[idx + 0] = left;
    g_audio.ring[idx + 1] = right;
    g_audio.write_pos = (g_audio.write_pos + 1) % kRingFrames;
    g_audio.queued_frames++;
}

void pop_chunk(int16_t* dst) {
    std::lock_guard<std::mutex> lock(g_audio.mutex);
    const size_t available = std::min<size_t>(g_audio.queued_frames, kChunkFrames);
    size_t copied = 0;
    while (copied < available) {
        const size_t contiguous = std::min(available - copied, kRingFrames - g_audio.read_pos);
        std::memcpy(dst + copied * kChannels,
                    g_audio.ring.data() + g_audio.read_pos * kChannels,
                    contiguous * kChannels * sizeof(int16_t));
        g_audio.read_pos = (g_audio.read_pos + contiguous) % kRingFrames;
        copied += contiguous;
    }
    g_audio.queued_frames -= available;
    if (available < kChunkFrames) {
        std::memset(dst + available * kChannels, 0, (kChunkFrames - available) * kChannels * sizeof(int16_t));
    }
}

void feeder_loop() {
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x24); // VeryHigh on Horizon

    while (g_audio.running.load(std::memory_order_acquire)) {
        if (R_FAILED(audrvUpdate(&g_audio.driver))) {
            break;
        }

        bool submitted = false;
        for (uint32_t i = 0; i < kNumBuffers; i++) {
            const AudioDriverWaveBufState st = g_audio.wavebufs[i].state;
            if (st == AudioDriverWaveBufState_Free || st == AudioDriverWaveBufState_Done) {
                int16_t* slot = g_audio.pool + i * kChunkSamples;
                pop_chunk(slot);
                armDCacheFlush(slot, kChunkBytes);
                if (audrvVoiceAddWaveBuf(&g_audio.driver, 0, &g_audio.wavebufs[i])) {
                    submitted = true;
                }
            }
        }

        if (submitted) {
            if (!audrvVoiceIsPlaying(&g_audio.driver, 0)) {
                audrvVoiceStart(&g_audio.driver, 0);
            }
            if (R_FAILED(audrvUpdate(&g_audio.driver))) {
                break;
            }
        }

        audrenWaitFrame();
    }
}

} // namespace

bool init() {
    if (g_audio.running.load()) {
        return true;
    }

    static const AudioRendererConfig cfg = {
        .output_rate = AudioRendererOutputRate_48kHz,
        .num_voices = 4,
        .num_effects = 0,
        .num_sinks = 1,
        .num_mix_objs = 1,
        .num_mix_buffers = 2,
    };
    static const u8 sink_channels[] = {0, 1};

    if (R_FAILED(audrenInitialize(&cfg))) {
        return false;
    }
    g_audio.audren_ready = true;

    if (R_FAILED(audrvCreate(&g_audio.driver, &cfg, kChannels))) {
        shutdown();
        return false;
    }
    g_audio.driver_ready = true;

    const u32 total_pcm_bytes = kChunkBytes * kNumBuffers;
    const u32 aligned_pool_size = (total_pcm_bytes + 0xFFFu) & ~0xFFFu;
    g_audio.pool = static_cast<int16_t*>(memalign(0x1000, aligned_pool_size));
    if (g_audio.pool == nullptr) {
        shutdown();
        return false;
    }
    std::memset(g_audio.pool, 0, aligned_pool_size);
    armDCacheFlush(g_audio.pool, aligned_pool_size);

    for (uint32_t i = 0; i < kNumBuffers; i++) {
        g_audio.wavebufs[i] = AudioDriverWaveBuf{};
        g_audio.wavebufs[i].data_raw = g_audio.pool;
        g_audio.wavebufs[i].size = total_pcm_bytes;
        g_audio.wavebufs[i].start_sample_offset = i * kChunkFrames;
        g_audio.wavebufs[i].end_sample_offset = (i + 1) * kChunkFrames;
    }

    const int mpid = audrvMemPoolAdd(&g_audio.driver, g_audio.pool, aligned_pool_size);
    if (mpid < 0) {
        shutdown();
        return false;
    }
    audrvMemPoolAttach(&g_audio.driver, mpid);
    audrvDeviceSinkAdd(&g_audio.driver, AUDREN_DEFAULT_DEVICE_NAME, kChannels, sink_channels);

    if (R_FAILED(audrenStartAudioRenderer())) {
        shutdown();
        return false;
    }

    audrvVoiceInit(&g_audio.driver, 0, kChannels, PcmFormat_Int16, kOutputRate);
    audrvVoiceSetDestinationMix(&g_audio.driver, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&g_audio.driver, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&g_audio.driver, 0, 0.0f, 0, 1);
    audrvVoiceSetMixFactor(&g_audio.driver, 0, 0.0f, 1, 0);
    audrvVoiceSetMixFactor(&g_audio.driver, 0, 1.0f, 1, 1);
    audrvVoiceStart(&g_audio.driver, 0);
    audrvUpdate(&g_audio.driver);

    g_audio.running.store(true, std::memory_order_release);
    g_audio.feeder_thread = std::thread(feeder_loop);
    return true;
}

void shutdown() {
    g_audio.running.store(false, std::memory_order_release);
    if (g_audio.feeder_thread.joinable()) {
        g_audio.feeder_thread.join();
    }
    if (g_audio.driver_ready) {
        audrvVoiceStop(&g_audio.driver, 0);
        audrvUpdate(&g_audio.driver);
        audrvClose(&g_audio.driver);
        g_audio.driver_ready = false;
    }
    if (g_audio.audren_ready) {
        audrenExit();
        g_audio.audren_ready = false;
    }
    if (g_audio.pool != nullptr) {
        free(g_audio.pool);
        g_audio.pool = nullptr;
    }
}

void set_frequency(uint32_t freq) {
    if (freq == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_audio.mutex);
    g_audio.input_rate = freq;
    g_audio.phase = 0.0;
    g_audio.catchup_rate = 0.0;
    g_audio.has_prev = false;
    g_audio.catching_up = false;
}

void queue_samples(int16_t* audio_data, size_t sample_count, float volume_scale) {
    const size_t input_frames = sample_count / kChannels;
    if (input_frames == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_audio.mutex);
    const uint64_t queued_us = (uint64_t(g_audio.queued_frames) * 1'000'000ULL) / kOutputRate;
    if (queued_us > 110'000) {
        g_audio.catching_up = true;
    } else if (queued_us < 80'000) {
        g_audio.catching_up = false;
    }
    const double target_catchup = !g_audio.catching_up ? 0.0 :
        (queued_us > 500'000 ? 0.05 : queued_us > 250'000 ? 0.02 : 0.005);

    // Resample directly from input_rate (channel-swapped int16) to 48 kHz int16 in one pass.
    // 0.5f matches desktop headroom before applying user main volume.
    const float gain = 0.5f * volume_scale;
    const double base_step = double(g_audio.input_rate) / double(kOutputRate);
    const size_t prefix = g_audio.has_prev ? 1 : 0;
    const size_t available = input_frames + prefix;

    auto read_channel = [&](size_t idx, size_t ch) -> float {
        if (prefix && idx == 0) {
            return g_audio.prev_frame[ch];
        }
        // Swap L/R to undo N64 16-bit endian address XOR.
        const size_t src = (idx - prefix) * kChannels + (ch ^ 1);
        return float(audio_data[src]) * gain;
    };

    while (g_audio.phase < double(available - 1)) {
        const size_t first = size_t(g_audio.phase);
        const float frac = float(g_audio.phase - double(first));
        const float l0 = read_channel(first, 0);
        const float l1 = read_channel(first + 1, 0);
        const float r0 = read_channel(first, 1);
        const float r1 = read_channel(first + 1, 1);
        push_frame_locked(clamp_s16(l0 + (l1 - l0) * frac), clamp_s16(r0 + (r1 - r0) * frac));
        g_audio.catchup_rate += std::clamp(target_catchup - g_audio.catchup_rate, -0.0000005, 0.0000005);
        g_audio.phase += base_step * (1.0 + g_audio.catchup_rate);
    }

    g_audio.phase -= double(available - 1);
    const size_t last = (input_frames - 1) * kChannels;
    g_audio.prev_frame[0] = float(audio_data[last + 1]) * gain;
    g_audio.prev_frame[1] = float(audio_data[last + 0]) * gain;
    g_audio.has_prev = true;
}

size_t get_frames_remaining() {
    std::lock_guard<std::mutex> lock(g_audio.mutex);
    const uint64_t remaining_in = (uint64_t(g_audio.queued_frames) * g_audio.input_rate) / kOutputRate;
    const uint64_t one_vi_frames = g_audio.input_rate / 60;
    return remaining_in > one_vi_frames ? size_t(remaining_in - one_vi_frames) : 0;
}

} // namespace sk2::switch_audio
