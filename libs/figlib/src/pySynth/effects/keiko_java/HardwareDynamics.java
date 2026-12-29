package dev.keiko;

import static dev.keiko.Synth.*;

final class HardwareDynamics {
    private HardwareDynamics() {}

    static boolean supports(Patch.Fx type) {
        return type == Patch.Fx.HW_1176 || type == Patch.Fx.HW_LA2A ||
                type == Patch.Fx.HW_VCA_BUS || type == Patch.Fx.HW_VARIMU ||
                type == Patch.Fx.HW_DBX160 || type == Patch.Fx.HW_DYNACOMP;
    }

    static void process(float[] left, float[] right, int rate, Patch.Effect effect) {
        Patch.Fx type = effect.type;
        double[] p = effect.params;
        double attack, release, threshold, ratio, pregain, output;
        switch (type) {
            case HW_1176:
                attack = p[2]; release = p[3]; threshold = .145; ratio = p[1]; pregain = p[0]; output = db(p[4]);
                break;
            case HW_LA2A:
                attack = 10.4; release = 92; threshold = db(-4 - 34 * p[0]); ratio = 3.1;
                pregain = 1; output = db(p[1]);
                break;
            case HW_VCA_BUS:
                attack = p[2]; release = p[3]; threshold = db(p[0]); ratio = p[1]; pregain = 1; output = 1;
                break;
            case HW_VARIMU:
                attack = 7.9; release = p[2]; threshold = db(-7 - p[1] * 23); ratio = 1.52 + p[1] * 4;
                pregain = p[0]; output = .74;
                break;
            case HW_DBX160:
                attack = 1.4; release = 115; threshold = db(p[0]); ratio = p[1]; pregain = 1; output = db(p[2]);
                break;
            case HW_DYNACOMP:
                attack = 4.6; release = 124; threshold = db(-11 - p[0] * 31); ratio = 2.5 + p[0] * 7;
                pregain = 1.18; output = db(p[1]);
                break;
            default: throw new AssertionError(type);
        }
        double attackCoef = Effects.decay(attack, rate), releaseCoef = Effects.decay(release, rate);
        double slowCoef = Effects.decay(930, rate), averageCoef = Effects.decay(11, rate);
        double detectorHp = type == Patch.Fx.HW_VCA_BUS ? Circuit.pole(p[4], rate) : 0;
        Circuit.Lowpass lowLeft = new Circuit.Lowpass(), lowRight = new Circuit.Lowpass();
        double envelope = 0, memory = 0, average = 0, gain = 1;
        for (int i = 0; i < left.length; i++) {
            if ((i & 4095) == 0) checkCancelled();
            double a = left[i] * pregain, b = right[i] * pregain;
            double signal = Math.max(Math.abs(a - lowLeft.next(a, detectorHp)), Math.abs(b - lowRight.next(b, detectorHp)));
            if (type == Patch.Fx.HW_VCA_BUS || type == Patch.Fx.HW_DBX160) {
                average = mix(signal * signal, average, averageCoef);
                signal = Math.sqrt(average);
            }
            if (type == Patch.Fx.HW_1176 || type == Patch.Fx.HW_VARIMU) signal *= gain;
            envelope = mix(signal, envelope, signal > envelope ? attackCoef : releaseCoef);
            if (type == Patch.Fx.HW_LA2A) {
                memory = mix(signal, memory, signal > memory ? averageCoef : slowCoef);
            }
            double detected = type == Patch.Fx.HW_LA2A ? envelope * .64 + memory * .36 : envelope;
            double ratioEffective = type == Patch.Fx.HW_VARIMU ? 1 + (ratio - 1) * Math.tanh(detected * 3) : ratio;
            gain = Math.pow(Math.min(1, threshold / Math.max(threshold, detected)), 1 - 1 / ratioEffective);
            double wetL = color(a * gain, effect), wetR = color(b * gain, effect);
            left[i] = Effects.safe(mix(left[i], wetL * output, effect.mix));
            right[i] = Effects.safe(mix(right[i], wetR * output, effect.mix));
        }
    }

    private static double color(double sample, Patch.Effect effect) {
        switch (effect.type) {
            case HW_1176: return Math.tanh(sample * 1.26) * .92;
            case HW_LA2A:
                double tube = effect.params[2];
                return mix(sample, (Math.tanh(sample + .19) - .187746) * 1.05, tube);
            case HW_DYNACOMP: return mix(sample, Math.tanh(sample * 1.47 + .12) - .1194, effect.params[2]);
            case HW_VARIMU:
                double bias = effect.params[3];
                return (Math.tanh(sample * 1.27 + bias) - Math.tanh(bias)) * .91;
            default: return sample;
        }
    }
}
