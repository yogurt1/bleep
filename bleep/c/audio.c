// SPDX-License-Identifier: GPL-3.0-or-later
// Audio output. The device calls render() on its own real-time thread, which may
// not allocate, lock or wait, so the callback and its ring buffer live in C.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#include "miniaudio.h"
#include <stdatomic.h>

enum { CHANNELS = 2, FRAME_BYTES = CHANNELS * sizeof(float) };

static ma_device device;
static ma_pcm_rb ring;
static uint64_t pushed;           // frames ever queued, producer only
static _Atomic uint64_t taken;    // frames ever removed from the ring, played or dropped
static _Atomic uint64_t drop_to;  // frames before this one are stale and must not be heard
static _Atomic int paused;
static _Atomic float gain;

static void render(ma_device *d, void *out, const void *in, ma_uint32 frames) {
    (void)d;
    (void)in;
    static float level = 0; // what the last block ended at, so changes ramp instead of clicking
    uint64_t at = atomic_load(&taken), stale = atomic_load(&drop_to);
    void *src;
    while (at < stale) {
        ma_uint32 n = stale - at > frames ? frames : (ma_uint32)(stale - at);
        if (ma_pcm_rb_acquire_read(&ring, &n, &src) != MA_SUCCESS || n == 0) break;
        ma_pcm_rb_commit_read(&ring, n);
        at += n;
    }
    // miniaudio hands over `out` already silent, so running dry needs no handling.
    ma_uint32 done = 0;
    float goal = atomic_load(&gain), step = (goal - level) / (float)frames;
    while (at >= stale && !atomic_load(&paused) && done < frames) {
        ma_uint32 n = frames - done;
        if (ma_pcm_rb_acquire_read(&ring, &n, &src) != MA_SUCCESS || n == 0) break;
        float *to = (float *)out + done * CHANNELS;
        for (ma_uint32 i = 0; i < n; i++, level += step)
            for (int c = 0; c < CHANNELS; c++) to[i * CHANNELS + c] = ((float *)src)[i * CHANNELS + c] * level;
        ma_pcm_rb_commit_read(&ring, n);
        done += n;
        at += n;
    }
    level = goal;
    atomic_store(&taken, at);
}

// Opens the default device for stereo f32 with room for `ring_frames`. 0 on success.
int32_t bleep_audio_open(uint32_t rate, uint32_t ring_frames) {
    pushed = 0;
    atomic_store(&taken, 0);
    atomic_store(&drop_to, 0);
    atomic_store(&paused, 0);
    atomic_store(&gain, 1);
    if (ma_pcm_rb_init(ma_format_f32, CHANNELS, ring_frames, NULL, NULL, &ring) != MA_SUCCESS) return -1;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = CHANNELS;
    c.sampleRate = rate;
    c.dataCallback = render;
    if (ma_device_init(NULL, &c, &device) != MA_SUCCESS) {
        ma_pcm_rb_uninit(&ring);
        return -2;
    }
    if (ma_device_start(&device) != MA_SUCCESS) {
        ma_device_uninit(&device);
        ma_pcm_rb_uninit(&ring);
        return -3;
    }
    return 0;
}

// Queues interleaved samples and returns how many frames fitted. One producer thread only.
uint64_t bleep_audio_push(const float *samples, size_t len) {
    uint64_t done = 0, want = len / CHANNELS;
    while (done < want) {
        ma_uint32 n = (ma_uint32)(want - done);
        void *dst;
        if (ma_pcm_rb_acquire_write(&ring, &n, &dst) != MA_SUCCESS || n == 0) break;
        memcpy(dst, samples + done * CHANNELS, n * FRAME_BYTES);
        ma_pcm_rb_commit_write(&ring, n);
        done += n;
    }
    pushed += done;
    return done;
}

// Drops everything queued so far, even while paused. Returns the index the next pushed
// frame will have on the played() scale. Same thread as push.
uint64_t bleep_audio_flush(void) {
    atomic_store(&drop_to, pushed);
    return pushed;
}

// Frames ever queued: the played() index just past the last one. Same thread as push.
uint64_t bleep_audio_pushed(void) { return pushed; }

// Index of the next frame the device will take. The master clock.
uint64_t bleep_audio_played(void) { return atomic_load(&taken); }

// How many frames sit in the device between render() and the speaker.
uint32_t bleep_audio_latency(void) {
    uint64_t n = (uint64_t)device.playback.internalPeriodSizeInFrames * device.playback.internalPeriods;
    return device.playback.internalSampleRate ? (uint32_t)(n * device.sampleRate / device.playback.internalSampleRate) : 0;
}

void bleep_audio_pause(int32_t on) { atomic_store(&paused, on); }
void bleep_audio_gain(float g) { atomic_store(&gain, g); }

void bleep_audio_close(void) {
    ma_device_uninit(&device);
    ma_pcm_rb_uninit(&ring);
}
