package dev.keiko;

import static dev.keiko.Synth.*;

final class SpectralEffects {
    private SpectralEffects() {}

    static void process(float[] signal, int rate, boolean right, Patch.Effect effect) {
        double[] p = effect.params;
        if (effect.type == Patch.Fx.REVERSE_REVERB) {
            Effects.Processor hall = new Effects.Reverb(Patch.Fx.HALL, p, rate, right);
            for (int i = signal.length - 1; i >= 0; i--) {
                if ((i & 4095) == 0) checkCancelled();
                signal[i] = Effects.safe(mix(signal[i], hall.next(signal[i], signal.length - 1 - i), effect.mix));
            }
            return;
        }
        boolean freeze = effect.type == Patch.Fx.FREEZE || effect.type == Patch.Fx.HW_PEDAL_FREEZE;
        int size = 512 << (int) p[1], hop = size / 4, bins = size / 2 + 1;
        double[] real = new double[size], imag = new double[size], window = new double[size];
        double[] amplitude = new double[bins], phase = new double[bins], velocity = new double[bins], memory = new double[bins];
        float[] output = new float[signal.length];
        int capture = (int) (signal.length * p[0]);
        for (int j = 0; j < size; j++) window[j] = .5 - .5 * cos(j / (double) size);
        boolean captured = false;
        for (int offset = -size + hop; offset < signal.length; offset += hop) {
            checkCancelled();
            for (int j = 0; j < size; j++) {
                int i = offset + j;
                real[j] = i >= 0 && i < signal.length ? signal[i] * window[j] : 0;
                imag[j] = 0;
            }
            transform(real, imag, false);
            for (int bin = 0; bin < bins; bin++) {
                double angle = Math.atan2(imag[bin], real[bin]) / TAU;
                double magnitude = Math.hypot(imag[bin], real[bin]);
                double expected = bin * hop / (double) size;
                if (freeze) {
                    if (captured) {
                        angle = wrap(phase[bin] + velocity[bin]);
                        magnitude = amplitude[bin] * (1 - p[2] * hop * 1.7 / rate);
                    } else {
                        double corrected = wrap(angle - phase[bin] - expected + .5) - .5;
                        velocity[bin] = expected + corrected;
                    }
                } else {
                    double hold = .45 + p[0] * .52;
                    magnitude = mix(magnitude, amplitude[bin], hold);
                    angle += p[2] * .17 * sin(bin * .425 + offset * .00027);
                }
                phase[bin] = angle;
                amplitude[bin] = magnitude;
                memory[bin] = magnitude;
            }
            if (freeze && offset + size / 2 >= capture) captured = true;
            for (int bin = 0; bin < bins; bin++) {
                double magnitude = memory[bin];
                if (!freeze && bin > 0 && bin + 1 < bins) {
                    magnitude = mix(magnitude, (memory[bin - 1] + memory[bin + 1]) * .5, p[0] * .62);
                }
                real[bin] = magnitude * cos(phase[bin]);
                imag[bin] = bin == 0 || bin == bins - 1 ? 0 : magnitude * sin(phase[bin]);
                if (bin > 0 && bin < bins - 1) {
                    real[size - bin] = real[bin];
                    imag[size - bin] = -imag[bin];
                }
            }
            transform(real, imag, true);
            for (int j = 0; j < size; j++) {
                int i = offset + j;
                if (i >= 0 && i < signal.length) output[i] += (float) (real[j] * window[j] / 1.5);
            }
        }
        for (int i = 0; i < signal.length; i++) signal[i] = Effects.safe(mix(signal[i], output[i], effect.mix));
    }

    private static void transform(double[] real, double[] imag, boolean inverse) {
        int size = real.length;
        for (int i = 1, j = 0; i < size; i++) {
            int bit = size >> 1;
            while ((j & bit) != 0) { j ^= bit; bit >>= 1; }
            j ^= bit;
            if (i >= j) continue;
            double a = real[i], b = imag[i];
            real[i] = real[j]; imag[i] = imag[j];
            real[j] = a; imag[j] = b;
        }
        for (int span = 2; span <= size; span <<= 1) {
            int half = span / 2;
            double turns = (inverse ? 1.0 : -1.0) / span;
            // Exact rotations prevent lookup-table amplitude errors from accumulating inside the FFT.
            double a = Math.cos(turns * TAU);
            double b = Math.sin(turns * TAU);
            for (int start = 0; start < size; start += span) {
                double c = 1, d = 0;
                for (int j = start; j < start + half; j++) {
                    int k = j + half;
                    double r = c * real[k] - d * imag[k], m = c * imag[k] + d * real[k];
                    real[k] = real[j] - r;
                    imag[k] = imag[j] - m;
                    real[j] += r;
                    imag[j] += m;
                    double next = c * a - d * b;
                    d = c * b + d * a;
                    c = next;
                }
            }
        }
        if (inverse) for (int i = 0; i < size; i++) {
            real[i] /= size;
            imag[i] /= size;
        }
    }
}
