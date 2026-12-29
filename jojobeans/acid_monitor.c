#include "acid_app.h"

#include <math.h>

void acid_monitor_spectrum(const float samples[ACID_MONITOR_FRAMES], uint8_t bands[ACID_MONITOR_BANDS])
{
    const float tau = 6.28318530718f;
    const unsigned count = ACID_MONITOR_FRAMES;
    float real[ACID_MONITOR_FRAMES], imaginary[ACID_MONITOR_FRAMES] = {0};
    unsigned reversed = 0;
    for (unsigned i = 0; i < count; i++) {
        float window = .5f - .5f * cosf(tau * i / (count - 1));
        real[reversed] = samples[i] * window;
        unsigned bit = count >> 1;
        while (reversed & bit) {
            reversed ^= bit;
            bit >>= 1;
        }
        reversed ^= bit;
    }
    for (unsigned width = 2; width <= count; width *= 2) {
        unsigned half = width / 2;
        float wave_real = cosf(-tau / width), wave_imaginary = sinf(-tau / width);
        for (unsigned begin = 0; begin < count; begin += width) {
            float phase_real = 1, phase_imaginary = 0;
            for (unsigned i = begin; i < begin + half; i++) {
                unsigned other = i + half;
                float r = phase_real * real[other] - phase_imaginary * imaginary[other];
                float im = phase_real * imaginary[other] + phase_imaginary * real[other];
                real[other] = real[i] - r;
                imaginary[other] = imaginary[i] - im;
                real[i] += r;
                imaginary[i] += im;
                float next = phase_real * wave_real - phase_imaginary * wave_imaginary;
                phase_imaginary = phase_real * wave_imaginary + phase_imaginary * wave_real;
                phase_real = next;
            }
        }
    }
    // Log-spaced frequency bands put more vertical resolution in the bass.
    int low = 1;
    for (int band = 0; band < ACID_MONITOR_BANDS; band++) {
        int high = lroundf(powf(count / 2.f, (band + 1.f) / ACID_MONITOR_BANDS));
        float peak = 0;
        for (int bin = low; bin < SDL_max(low + 1, high); bin++)
            peak = SDL_max(peak, real[bin] * real[bin] + imaginary[bin] * imaginary[bin]);
        float db = 10.f * log10f(peak * (16.f / (count * count)) + 1e-12f);
        bands[band] = (uint8_t)SDL_clamp(lroundf((db + 66.f) * (255.f / 66.f)), 0, 255);
        low = high;
    }
}
