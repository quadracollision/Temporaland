/*
 * mda algorithms by Paul Kellett and M.I. Hollemans; Airwindows algorithms by
 * Chris Johnson. Both are MIT licensed. See the bundled notices.
 */
package dev.keiko;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class PluginEffects {
    private PluginEffects() {}

    static Processor processor(Patch.Effect effect, int rate) {
        double[] p = effect.params;
        switch (effect.type) {
            case VST_MDA_OVERDRIVE: {
                Circuit.Lowpass filter = new Circuit.Lowpass();
                double coefficient = Math.min(1, Math.pow(Math.pow(10, -1.6 * p[1]), 44100.0 / rate));
                double gain = db(p[2]);
                return (x, i) -> gain * filter.next(mix(x, Math.copySign(Math.sqrt(Math.abs(x)), x), p[0]), coefficient);
            }
            case VST_MDA_RINGMOD:
                return new Processor() {
                    double previous;
                    final double gain = db(p[2]);
                    public double next(double x, int i) {
                        previous = (x + p[1] * previous) * sin(i * p[0] / rate);
                        return previous * gain;
                    }
                };
            case VST_AW_PUREST:
                return new Processor() {
                    double previous;
                    public double next(double x, int i) {
                        double rounded = Math.sin(x);
                        double portion = Math.abs(previous + rounded) * .5 * p[0];
                        previous = rounded;
                        return mix(x, rounded, portion);
                    }
                };
            case VST_AW_FRACTURE: {
                double density = p[0] * p[0] * 16;
                double fracture = (p[1] * 2.999 + 1) * Math.PI;
                double gain = db(p[2]);
                return (x, i) -> Math.sin(Math.min(1, Math.abs(x) * density) * fracture) * Math.signum(x) * gain;
            }
            case VST_AW_MOJO: {
                double gain = db(p[0]);
                return (x, i) -> {
                    double input = x * gain;
                    double scale = Math.sqrt(Math.sqrt(Math.abs(input)));
                    return scale == 0 ? 0 : Math.sin(input * scale * Math.PI * .5) * .987654321 / scale;
                };
            }
            default: throw new AssertionError(effect.type);
        }
    }

    static void bandisto(float[] left, float[] right, int rate, Patch.Effect effect) {
        double[] p = effect.params;
        double[] drives = new double[3], trim = new double[3];
        for (int i = 0; i < 3; i++) {
            drives[i] = Math.pow(10, 6 * p[i] * p[i] - 1);
            trim[i] = .3 * Math.pow(10, 4 * p[i] * p[i] * p[i]);
        }
        Circuit.Lowpass upper = new Circuit.Lowpass(), lowerA = new Circuit.Lowpass(), lowerB = new Circuit.Lowpass();
        double lowPole = Circuit.pole(p[3], rate), highPole = Circuit.pole(Math.max(p[4], p[3]), rate);
        for (int i = 0; i < left.length; i++) {
            if ((i & 4095) == 0) checkCancelled();
            double center = (left[i] + right[i]) * .5, side = (left[i] - right[i]) * .5;
            double a = upper.next(center + .00001, highPole);
            double low = lowerB.next(lowerA.next(a, lowPole), lowPole);
            double mid = a - low, high = center - a;
            double sum = curve(low, drives[0], trim[0], p[5])
                    + curve(mid, drives[1], trim[1], p[5]) + curve(high, drives[2], trim[2], p[5]);
            left[i] = safe(mix(left[i], sum + side, effect.mix));
            right[i] = safe(mix(right[i], sum - side, effect.mix));
        }
    }

    private static double curve(double sample, double drive, double trim, double valve) {
        return sample * trim / (valve > 0 && sample > 0 ? 1 : 1 + drive * Math.abs(sample));
    }
}
