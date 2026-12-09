#pragma once

#include <cstddef>
#include <cstdint>

namespace sk2::switch_audio {
bool init();
void shutdown();
void set_frequency(uint32_t freq);
void queue_samples(int16_t* audio_data, size_t sample_count, float volume_scale);
size_t get_frames_remaining();
}
