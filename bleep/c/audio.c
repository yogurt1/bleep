// SPDX-License-Identifier: GPL-3.0-or-later
// Audio output. The device calls render() on its own real-time thread, which may
// not allocate, lock or wait, so the callback and its ring buffer live in C.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#include "miniaudio.h"
#include <fcntl.h>
#include <stdatomic.h>
#include <unistd.h>

enum { CHANNELS = 2, FRAME_BYTES = CHANNELS * sizeof(float) };

static ma_device device;
static ma_pcm_rb ring;
static uint64_t pushed;           // frames ever queued, producer only
static _Atomic uint64_t taken;    // frames ever removed from the ring, played or dropped
static _Atomic uint64_t drop_to;  // frames before this one are stale and must not be heard
// Both can be set before the device is open.
static _Atomic int paused;
static _Atomic float gain = 1;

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

// ALSA writes about every device it cannot find straight to stderr, over the picture.
static ma_result init_quietly(const ma_device_config *c) {
    int null = open("/dev/null", O_WRONLY | O_CLOEXEC), old = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
    if (null >= 0 && old >= 0) dup2(null, STDERR_FILENO);
    ma_result r = ma_device_init(NULL, c, &device);
    if (null >= 0 && old >= 0) dup2(old, STDERR_FILENO);
    if (null >= 0) close(null);
    if (old >= 0) close(old);
    return r;
}

// Opens the default device for stereo f32 with room for `ring_frames`. 0 on success.
int32_t bleep_audio_open(uint32_t rate, uint32_t ring_frames) {
    pushed = 0;
    atomic_store(&taken, 0);
    atomic_store(&drop_to, 0);
    if (ma_pcm_rb_init(ma_format_f32, CHANNELS, ring_frames, NULL, NULL, &ring) != MA_SUCCESS) return -1;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = CHANNELS;
    c.sampleRate = rate;
    c.dataCallback = render;
    if (init_quietly(&c) != MA_SUCCESS) {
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

#ifdef __APPLE__
// What the device adds after its buffer. Wireless headphones add a lot.
static uint32_t delay_after_buffer(void) {
    static ma_uint32 known; // another device may take over at any time
    static uint32_t frames;
    ma_uint32 id = device.coreaudio.deviceObjectIDPlayback;
    if (id == known) return frames;
    ma_AudioObjectGetPropertyData_proc get = (ma_AudioObjectGetPropertyData_proc)device.pContext->coreaudio.AudioObjectGetPropertyData;
    AudioObjectPropertyAddress at = {kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, 0};
    UInt32 latency = 0, safety = 0, line = 0, size = sizeof(UInt32);
    AudioStreamID streams[8] = {0};
    get(id, &at, 0, NULL, &size, &latency);
    at.mSelector = kAudioDevicePropertySafetyOffset;
    size = sizeof(UInt32);
    get(id, &at, 0, NULL, &size, &safety);
    at.mSelector = kAudioDevicePropertyStreams;
    size = sizeof streams;
    if (get(id, &at, 0, NULL, &size, streams) == 0 && size >= sizeof streams[0]) {
        at.mSelector = kAudioStreamPropertyLatency;
        at.mScope = kAudioObjectPropertyScopeGlobal;
        size = sizeof(UInt32);
        get(streams[0], &at, 0, NULL, &size, &line);
    }
    known = id;
    frames = latency + safety + line;
    return frames;
}
#endif

// How many frames are between render() and the speaker.
uint32_t bleep_audio_latency(void) {
    if (!device.pContext) return 0;
    uint64_t n = device.playback.internalPeriodSizeInFrames;
#ifdef __APPLE__
    if (device.pContext->backend == ma_backend_coreaudio) n += delay_after_buffer();
#else
    // PulseAudio is asked to keep one period ready, the others fill the whole buffer.
    if (device.pContext->backend != ma_backend_pulseaudio) n *= device.playback.internalPeriods;
#endif
    return device.playback.internalSampleRate ? (uint32_t)(n * device.sampleRate / device.playback.internalSampleRate) : 0;
}

void bleep_audio_pause(int32_t on) { atomic_store(&paused, on); }
void bleep_audio_gain(float g) { atomic_store(&gain, g); }

void bleep_audio_close(void) {
    ma_device_uninit(&device);
    ma_pcm_rb_uninit(&ring);
    atomic_store(&paused, 0);
    atomic_store(&gain, 1);
}
