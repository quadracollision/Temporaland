/* Offline FigLib render accelerators. No fast-math: retain the original DSP. */
#include <math.h>
#include <stddef.h>

void fig_ladder(const float *input, float *output, size_t frames, int channels,
                double cutoff, double resonance, double drive, double rate) {
    double state[4][2] = {{0}};
    double fc = fmin(cutoff / rate, .45), k = 4.0 * resonance;
    for (size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < channels; ++c) {
            double x = input[i * channels + c];
            /* NumPy evaluates float32 drive before promoting to state dtype. */
            if (drive > 0) x = tanhf((float)(x * (float)(1.0 + drive * 5.0)));
            x -= k * state[3][c];
            for (int j = 0; j < 4; ++j) {
                double in = j ? state[j-1][c] : x;
                state[j][c] += 2.0 * fc * (tanh(in / 1.22) - tanh(state[j][c] / 1.22));
            }
            output[i * channels + c] = state[3][c];
        }
    }
}

void fig_303(const float *input, float *output, size_t frames, int channels,
             double cutoff, double resonance, double env_mod, double accent,
             double decay, double rate) {
    double state[4][2] = {{0}};
    size_t env_count = decay > 0 ? (size_t)(decay * rate) : 0;
    if (env_count > frames) env_count = frames;
    double maximum = fmin(rate * .45, cutoff + env_mod * 8000);
    for (size_t i = 0; i < frames; ++i) {
        double env = i < env_count ? (env_count > 1 ? 1.0 - (double)i / (env_count - 1) : 1.0) : 0;
        env = pow(env, 1.0 + accent * 2.0);
        double fc = fmin((cutoff + env * (maximum - cutoff)) / rate, .45);
        for (int c = 0; c < channels; ++c) {
            double x = input[i * channels + c] - 4.0 * resonance * .9 * state[3][c];
            x = tanh(x * 1.2) * .9;
            for (int j = 0; j < 4; ++j) {
                double in = j ? state[j-1][c] : x;
                state[j][c] += 2.0 * fc * (in - state[j][c]);
            }
            float sample = state[3][c];
            output[i * channels + c] = sample * (float)(1.0 + accent * 1.5);
        }
    }
}
