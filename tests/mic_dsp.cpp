#include <lv2/core/lv2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <numbers>
#include <vector>

namespace {
void check(bool state, const char *message)
{
    if (state) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

std::vector<float> render(const LV2_Descriptor &plugin, int rate, std::vector<float> &input,
    std::array<float, 9> controls)
{
    auto handle = plugin.instantiate(&plugin, rate, "", nullptr);
    check(handle, "Voice processor failed to instantiate.");
    for (uint32_t i = 0; i < controls.size(); ++i) plugin.connect_port(handle, i + 2, &controls[i]);
    plugin.activate(handle);
    std::vector<float> output(input.size());
    for (size_t offset = 0; offset < input.size();) {
        const unsigned count = std::min<size_t>(137, input.size() - offset);
        plugin.connect_port(handle, 0, input.data() + offset);
        plugin.connect_port(handle, 1, output.data() + offset);
        plugin.run(handle, count);
        offset += count;
    }
    plugin.cleanup(handle);
    check(std::all_of(output.begin(), output.end(), [](float value) {
        return std::isfinite(value) && std::abs(value) <= 1;
    }), "Voice processor generated invalid or out-of-range samples.");
    return output;
}

double rms(const std::vector<float> &samples, size_t start)
{
    double energy = 0;
    for (size_t i = start; i < samples.size(); ++i) energy += samples[i] * samples[i];
    return std::sqrt(energy / (samples.size() - start));
}

void testRates(const LV2_Descriptor &plugin)
{
    for (const int rate : {44100, 48000}) {
        std::vector<float> tone(rate * 2), noise(rate * 2);
        uint32_t random = 4398;
        for (size_t i = 0; i < tone.size(); ++i) {
            tone[i] = .025 * std::sin(2 * std::numbers::pi * 2800 * i / rate);
            random = random * 1664525u + 1013904223u;
            noise[i] = (double(random) / 2147483648.0 - 1) * .04;
        }
        std::array<float, 9> neutral{0, 0, 0, -90, 0, 0, 0, 0, 0};
        check(render(plugin, rate, tone, neutral) == tone, "Disabled effects must pass input unchanged.");
        auto controls = neutral;
        controls[1] = 1; // Vocal clarity at its presence band.
        check(rms(render(plugin, rate, tone, controls), rate) > 1.2 * rms(tone, rate),
            "Vocal clarity did not emphasize the presence band.");
        controls = neutral;
        controls[2] = 1;
        check(rms(render(plugin, rate, tone, controls), rate) > 1.8 * rms(tone, rate),
            "Normalization did not raise quiet speech-band input.");
        controls = neutral;
        controls[3] = -30; // Above the test tone.
        check(rms(render(plugin, rate, tone, controls), rate) < .06 * rms(tone, rate),
            "Voice gate did not reduce sub-threshold input.");
        controls = neutral;
        controls[0] = 1;
        check(rms(render(plugin, rate, noise, controls), rate) < .45 * rms(noise, rate),
            "RNNoise did not reduce stationary background noise.");
    }
}
}

int main(int argc, char **argv)
{
    check(argc == 2, "Expected the path to the bundled microphone plugin.");
    void *library = dlopen(argv[1], RTLD_NOW);
    if (!library) check(false, dlerror());
    auto getDescriptor = reinterpret_cast<LV2_Descriptor_Function>(dlsym(library, "lv2_descriptor"));
    check(getDescriptor && getDescriptor(0), "Cannot load the microphone processing descriptor.");
    testRates(*getDescriptor(0));
    dlclose(library);
}
