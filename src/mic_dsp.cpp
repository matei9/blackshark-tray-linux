#include <lv2/core/lv2.h>
#include <rnnoise.h>
#include <speex/speex_resampler.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>

namespace {
enum Port { Input, Output, Denoise, Clarity, Normalize, Gate, Low, LowMid, Mid, Presence, Air, PortCount };
constexpr size_t frameSize = 480;
constexpr unsigned modelRate = 48000;
constexpr std::array bandHz{175., 350., 1000., 2800., 6500.};

struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void coeffs(double n0, double n1, double n2, double d0, double d1, double d2)
    {
        b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
    }
    void tune(double rate, double hz, double q, double gain, bool highPass = false)
    {
        const double w = 2 * std::numbers::pi * std::min(hz / rate, 0.45);
        const double c = std::cos(w), alpha = std::sin(w) / (2 * q);
        if (highPass) {
            coeffs((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
        } else {
            const double a = std::pow(10, gain / 40);
            coeffs(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
        }
    }
    float apply(float sample)
    {
        const float out = b0 * sample + z1;
        z1 = b1 * sample - a1 * out + z2;
        z2 = b2 * sample - a2 * out;
        return out;
    }
};

struct Denoiser {
    explicit Denoiser(unsigned sampleRate) : rate(sampleRate), model(rnnoise_create(nullptr))
    {
        if (rate != modelRate) {
            up = speex_resampler_init(1, rate, modelRate, 4, nullptr);
            down = speex_resampler_init(1, modelRate, rate, 4, nullptr);
        }
    }
    ~Denoiser()
    {
        if (up) speex_resampler_destroy(up);
        if (down) speex_resampler_destroy(down);
        if (model) rnnoise_destroy(model);
    }
    bool valid() const { return model && (rate == modelRate || (up && down)); }
    void reset()
    {
        inFill = 0;
        previous.fill(0);
        tail = 0;
        count = rate / 50; // Prefill two 10 ms frames so arbitrary PipeWire block sizes cannot underrun.
        queue.fill(0);
        if (up) speex_resampler_reset_mem(up);
        if (down) speex_resampler_reset_mem(down);
    }
    void push(const float *data, size_t n)
    {
        for (size_t i = 0; i < n && count < queue.size(); ++i, ++count)
            queue[(tail + count) % queue.size()] = data[i];
    }
    float pop()
    {
        if (count == 0) return 0;
        const float sample = queue[tail];
        tail = (tail + 1) % queue.size();
        --count;
        return sample;
    }
    void input(const float *data, uint32_t size, float amount)
    {
        if (!up) {
            frames(data, size, amount);
            return;
        }
        while (size > 0) {
            uint32_t inCount = std::min(size, 128u), outCount = upBuffer.size();
            speex_resampler_process_float(up, 0, data, &inCount, upBuffer.data(), &outCount);
            if (!inCount && !outCount) break;
            frames(upBuffer.data(), outCount, amount);
            data += inCount;
            size -= inCount;
        }
    }

private:
    void frames(const float *data, size_t size, float amount)
    {
        for (size_t i = 0; i < size; ++i) {
            pending[inFill++] = std::clamp(data[i], -1.f, 1.f) * 32768;
            if (inFill != frameSize) continue;
            inFill = 0;
            rnnoise_process_frame(model, cleaned.data(), pending.data());
            for (size_t j = 0; j < frameSize; ++j) {
                // RNNoise's overlap/add output corresponds to the preceding frame.
                cleaned[j] = (amount * cleaned[j] + (1 - amount) * previous[j]) / 32768;
                previous[j] = pending[j];
            }
            if (down) {
                uint32_t inCount = frameSize, outCount = downBuffer.size();
                speex_resampler_process_float(down, 0, cleaned.data(), &inCount,
                    downBuffer.data(), &outCount);
                push(downBuffer.data(), outCount);
            } else {
                push(cleaned.data(), frameSize);
            }
        }
    }

    const unsigned rate;
    DenoiseState *model;
    SpeexResamplerState *up = nullptr, *down = nullptr;
    size_t inFill = 0, tail = 0, count = 0;
    std::array<float, frameSize> pending{}, previous{}, cleaned{};
    std::array<float, 1024> upBuffer{};
    std::array<float, 2048> downBuffer{};
    std::array<float, 8192> queue{};
};

struct Processor {
    explicit Processor(double sampleRate) : rate(sampleRate), denoise(unsigned(sampleRate)),
        envRise(smoothing(.035)), envFall(smoothing(.22)), openRate(smoothing(.006)),
        closeRate(smoothing(.085)), gainDown(smoothing(.025)), gainUp(smoothing(.32))
    {}
    float smoothing(double seconds) const { return 1 - std::exp(-1 / (seconds * rate)); }
    float control(Port port, float fallback = 0) const
    {
        return ports[port] && std::isfinite(*ports[port]) ? *ports[port] : fallback;
    }
    void activate()
    {
        denoise.reset();
        usingDenoise = false;
        level = 0; gain = 1; gateGain = 1; hold = 0;
        rumble = {};
        for (auto &filter : eq) filter = {};
        lastClarity = -1;
        gains.fill(100);
    }
    void run(uint32_t length)
    {
        if (!ports[Input] || !ports[Output]) return;
        const float strength = std::clamp(control(Denoise), 0.f, 1.f);
        const float clarity = std::clamp(control(Clarity), 0.f, 1.f);
        const float normalize = std::clamp(control(Normalize), 0.f, 1.f);
        const float gate = control(Gate, -90);
        const bool useGate = gate > -90;
        const float gatePower = useGate ? std::pow(10.f, std::min(gate, -30.f) / 10.f) : 0;
        if (strength > 0 && !usingDenoise) denoise.reset();
        usingDenoise = strength > 0;

        if (lastClarity != clarity) {
            rumble.tune(rate, 70 + 65 * clarity, 0.707, 0, true);
            lastClarity = clarity;
        }
        bool useEq = false;
        for (size_t i = 0; i < eq.size(); ++i) {
            const float value = std::clamp(control(Port(Low + i)), -9.f, 9.f)
                + clarity * std::array{-2.f, -2.f, 0.f, 3.f, 1.f}[i];
            useEq |= value != 0;
            if (value != gains[i]) {
                eq[i].tune(rate, bandHz[i], 0.9, value);
                gains[i] = value;
            }
        }

        for (uint32_t offset = 0; offset < length;) {
            const uint32_t block = std::min(128u, length - offset);
            if (usingDenoise) denoise.input(ports[Input] + offset, block, strength);
            for (uint32_t i = offset; i < offset + block; ++i) {
                float x = usingDenoise ? denoise.pop() : ports[Input][i];
                if (clarity > 0) x += clarity * (rumble.apply(x) - x);
                if (useEq)
                    for (auto &filter : eq) x = filter.apply(x);
                if (normalize > 0 || useGate) {
                    const float power = x * x;
                    level += (power > level ? envRise : envFall) * (power - level);
                }
                if (normalize > 0) {
                    // Target about -19 dBFS RMS, but do not amplify near-silence.
                    const float target = level > .000025f ? std::clamp(.115f / std::sqrt(level), .35f, 2.8f) : 1.f;
                    gain += (target < gain ? gainDown : gainUp) * (target - gain);
                    x *= 1 + normalize * (gain - 1);
                }
                if (useGate) {
                    if (level > gatePower) hold = unsigned(rate * .12);
                    const bool open = hold > 0;
                    if (open) --hold;
                    gateGain += (open ? openRate : closeRate) * ((open ? 1.f : .015f) - gateGain);
                    x *= gateGain;
                }
                ports[Output][i] = std::clamp(x, -1.f, 1.f);
            }
            offset += block;
        }
    }

    const double rate;
    Denoiser denoise;
    const float envRise, envFall, openRate, closeRate, gainDown, gainUp;
    std::array<float *, PortCount> ports{};
    Biquad rumble;
    std::array<Biquad, bandHz.size()> eq{};
    std::array<float, bandHz.size()> gains{};
    bool usingDenoise = false;
    float lastClarity = -1, level = 0, gain = 1, gateGain = 1;
    unsigned hold = 0;
};

LV2_Handle instantiate(const LV2_Descriptor *, double rate, const char *, const LV2_Feature *const *)
{
    if (rate < 8000 || rate > 192000 || rnnoise_get_frame_size() != frameSize) return nullptr;
    auto instance = std::make_unique<Processor>(rate);
    return instance->denoise.valid() ? instance.release() : nullptr;
}
void connectPort(LV2_Handle handle, uint32_t port, void *data)
{
    if (port < PortCount) static_cast<Processor *>(handle)->ports[port] = static_cast<float *>(data);
}
void activate(LV2_Handle handle) { static_cast<Processor *>(handle)->activate(); }
void run(LV2_Handle handle, uint32_t length) { static_cast<Processor *>(handle)->run(length); }
void cleanup(LV2_Handle handle) { delete static_cast<Processor *>(handle); }
const LV2_Descriptor plugin{"urn:blackshark-tray:mic", instantiate, connectPort, activate,
    run, nullptr, cleanup, nullptr};
}

LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index)
{
    return index == 0 ? &plugin : nullptr;
}
