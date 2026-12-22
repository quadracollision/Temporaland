package dev.keiko;

import static dev.keiko.Synth.*;

final class Circuit {
    private Circuit() {}

    static double pole(double hz, int rate) {
        return 1 - Math.exp(-TAU * clamp(hz, 2, rate * .46) / rate);
    }

    static double diode(double x) {
        if (x >= 0) return x;
        x *= 2;
        return .7 * x / (1 + Math.abs(x));
    }

    static final class Lowpass {
        private double state;
        double next(double input, double coefficient) {
            state += coefficient * (input - state);
            return state;
        }
    }

    static final class Filter {
        private double i1, i2;
        private double g, inverse, damping;

        void tune(double hz, double q, int rate) {
            g = Math.tan(Math.PI * clamp(hz / rate, .00002, .44));
            damping = 1 / Math.max(.2, q);
            inverse = 1 / (1 + g * (g + damping));
        }

        double process(double input, Mode mode) {
            double delta = input - i2;
            double band = (i1 + g * delta) * inverse;
            double low = i2 + g * band;
            i1 = 2 * band - i1;
            i2 = 2 * low - i2;
            if (mode == Mode.HIGH) return input - damping * band - low;
            if (mode == Mode.BAND) return band * damping;
            return low;
        }

        enum Mode { LOW, HIGH, BAND }
    }

    static final class DiodeLadder {
        private final int rate;
        private final double[] poles = new double[4];
        private double alpha, resonance, drive;

        DiodeLadder(int rate) { this.rate = rate; }

        void tune(double hz, double resonance, double drive) {
            alpha = pole(hz * 1.37, rate * 2);
            this.resonance = resonance;
            this.drive = drive;
        }

        double next(double input) {
            for (int pass = 0; pass < 2; pass++) {
                double feedback = poles[3] - .12 * poles[1];
                double value = shape(input * drive - resonance * 4.35 * feedback);
                for (int i = 0; i < poles.length; i++) {
                    poles[i] += alpha * (1 + i * .12) * shape(value - poles[i]);
                    value = poles[i];
                }
            }
            return poles[3] * (1.05 + resonance * .62);
        }

        private double shape(double x) { return Math.tanh(x + .13) - .1292725836; }
    }

    // Reflected triangle LFO adapted from DaisySP ChorusEngine and Flanger.
    static final class TriangleLfo {
        private double phase, increment;

        TriangleLfo(double hz, int rate, boolean descending) {
            increment = clamp(4 * hz / rate, 0, .25);
            if (descending) increment *= -1;
        }

        double next() {
            phase += increment;
            if (phase > 1) { phase = 2 - phase; increment = -increment; }
            else if (phase < -1) { phase = -2 - phase; increment = -increment; }
            return phase;
        }
    }

    static final class OscBank {
        private final double[] phases;

        OscBank(int voices, double initial) {
            phases = new double[voices];
            for (int i = 0; i < voices; i++) phases[i] = wrap(initial + i * .1371);
        }

        double tick(int voice, double step) {
            double previous = phases[voice];
            phases[voice] = wrap(previous + clamp(step, 0, .47));
            return previous;
        }
    }
}
