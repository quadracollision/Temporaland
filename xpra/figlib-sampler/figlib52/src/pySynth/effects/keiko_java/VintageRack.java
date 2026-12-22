package dev.keiko;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class VintageRack {
    private VintageRack() {}

    static Processor processor(Patch.Effect effect, int rate, boolean right) {
        double[] p = effect.params;
        switch (effect.type) {
            case HW_EP3: return tapeEcho(rate, p, right);
            case HW_MEMORYMAN: return memoryDelay(rate, p, right);
            case HW_CE1: return ensemblePedal(rate, p, right);
            case HW_H910: case HW_H949: return new Harmonizer(rate, p, right, effect.type == Patch.Fx.HW_H910);
            case HW_EMT140: return plate(rate, p, right);
            case HW_EMT250: return digitalTank(rate, p, right);
            case HW_224: return modulatedHall(rate, p, right);
            case HW_RMX16: return nonlinearRoom(rate, p, right);
            case HW_RAT: case HW_MUFF: case HW_KLON: return pedal(effect.type, rate, p);
            case HW_API550: case HW_1073: return equalizer(effect.type, rate, p);
            default: throw new AssertionError(effect.type);
        }
    }

    private static Processor tapeEcho(int rate, double[] p, boolean right) {
        double ms = rate / 1000.0, base = p[0] * ms;
        Delay line = new Delay(base + 8 * ms);
        Processor front = UpstreamColor.console(rate, new double[]{p[3], .4, .085, 12700});
        Processor record = new Biquad(Patch.Fx.LOWSHELF, rate, 242, .707, -4.6);
        Processor playback = new Biquad(Patch.Fx.LOWPASS, rate, p[4], .71, 0);
        return (x, i) -> {
            double t = i / (double) rate;
            double flutter = (1.8 * sin(t * .71 + (right ? .11 : 0)) + .49 * sin(t * 7.95)) * p[2];
            double wet = playback.next(line.read(base + flutter * ms), i);
            line.push(record.next(Math.tanh(front.next(x, i) + wet * p[1]), i));
            return wet * 1.24;
        };
    }

    private static Processor memoryDelay(int rate, double[] p, boolean right) {
        double ms = rate / 1000.0;
        double base = Math.min(550, p[0]);
        Delay line = new Delay((base + 14) * ms);
        Circuit.Lowpass encode = new Circuit.Lowpass(), decode = new Circuit.Lowpass(), tone = new Circuit.Lowpass();
        double frequency = p[3] > 0 ? 5.22 : .63;
        double bandwidth = Circuit.pole(2500 + 3800 * (1 - base / 550), rate);
        return (x, i) -> {
            double offset = 6.5 * p[2] * sin(i * frequency / rate + (right ? .21 : 0));
            double tap = tone.next(line.read((base + offset) * ms), bandwidth);
            double expansion = .41 + decode.next(Math.abs(tap), .013) * 1.32;
            double wet = tap * expansion;
            double record = (x * p[4] + wet * p[1]);
            double compressed = record / (.54 + encode.next(Math.abs(record), .014));
            line.push(Math.tanh(compressed));
            return wet;
        };
    }

    private static Processor ensemblePedal(int rate, double[] p, boolean right) {
        Delay line = new Delay(rate * .032);
        Circuit.TriangleLfo lfo = new Circuit.TriangleLfo(p[0] > 0 ? p[1] * 3.82 : p[1], rate, right);
        Processor stage = new Biquad(Patch.Fx.LOWPASS, rate, 7500, .83, 0);
        return (x, i) -> {
            double wet = line.read((11.7 + lfo.next() * 7.7 * p[2]) * rate / 1000);
            double clean = Math.tanh(x * p[3] + .18) - .17808;
            line.push(clean);
            return stage.next(p[0] > 0 || right ? wet : mix(clean, wet, .32), i);
        };
    }

    private static Processor plate(int rate, double[] p, boolean right) {
        Processor input = new Biquad(Patch.Fx.HIGHPASS, rate, p[3], .73, 0);
        Processor spread = HardwareEffects.diffuser(rate, p[2] * .81, .71, right);
        Processor tank = new Reverb(Patch.Fx.PLATE, new double[]{p[2], p[0], .16 + p[1] * .62}, rate, right);
        Processor tone = new Biquad(Patch.Fx.PEAK, rate, 339 + 650 / p[2], 1.25, -2.7);
        return (x, i) -> tone.next(tank.next(spread.next(input.next(x, i), i), i), i);
    }

    private static Processor digitalTank(int rate, double[] p, boolean right) {
        double preFrames = p[3] * rate / 1000;
        Delay pre = new Delay(preFrames);
        Processor bass = new Biquad(Patch.Fx.LOWPASS, rate, 630, .71, 0);
        Processor body = new Reverb(Patch.Fx.ROOM, new double[]{1.42, p[0] * mix(.65, 1, p[1]), .59}, rate, right);
        Processor air = new Reverb(Patch.Fx.HALL, new double[]{.94, p[0] * mix(.65, 1, p[2]), .24}, rate, !right);
        return (x, i) -> {
            double value = preFrames <= 1 ? x : pre.read(preFrames);
            pre.push(x);
            double low = bass.next(value, i);
            double out = .74 * body.next(low, i) + .79 * air.next(value - low, i);
            return Math.rint(out * 4095) / 4095;
        };
    }

    private static Processor modulatedHall(int rate, double[] p, boolean right) {
        Processor front = HardwareEffects.diffuser(rate, 1.1, .66, right);
        Processor tank = new Reverb(Patch.Fx.HALL, p, rate, right);
        Delay motion = new Delay(22 * rate / 1000.0);
        return (x, i) -> {
            double wet = tank.next(front.next(x, i), i);
            double head = (14 + 5.6 * p[3] * sin(i * .271 / rate + (right ? .23 : 0))) * rate / 1000.0;
            double shifted = motion.read(head);
            motion.push(wet);
            return mix(wet, shifted, .68 * p[3]);
        };
    }

    private static Processor nonlinearRoom(int rate, double[] p, boolean right) {
        double ms = rate / 1000.0;
        double window = Math.max(1, p[0] * ms);
        final int taps = 13;
        double[] offsets = new double[taps], gains = new double[taps];
        Delay line = new Delay(window + p[3] * ms + 5);
        for (int j = 0; j < taps; j++) {
            double position = (j + .31 + .23 * sin(j * .339)) / taps;
            offsets[j] = p[3] * ms + position * window * (right ? .93 : 1);
            gains[j] = ((j % 3 == 0) ? -.32 : .36) * mix(1, .45 + p[1] * 1.41,
                    Math.pow(position, 1.2)) * Math.min(1, (1 - position) * 10);
        }
        Processor wash = HardwareEffects.diffuser(rate, 1.6, .63, right);
        Processor filter = new Biquad(Patch.Fx.LOWPASS, rate, mix(12000, 1850, p[2]), .77, 0);
        return (x, i) -> {
            double out = 0;
            for (int j = 0; j < taps; j++) out += gains[j] * line.read(offsets[j]);
            line.push(wash.next(x, i));
            return filter.next(Math.rint(out * 2037) / 2037, i);
        };
    }

    private static Processor pedal(Patch.Fx type, int rate, double[] p) {
        Processor pre = new Biquad(Patch.Fx.HIGHPASS, rate, type == Patch.Fx.HW_RAT ? 96 : 152, .76, 0);
        Processor clip = oversample((x, i) -> {
            double input = x * p[0];
            switch (type) {
                case HW_RAT: return clamp(input, -.69, .69);
                case HW_MUFF: return Math.tanh(Math.tanh(input * (1 + p[2])) * (1.9 + p[2] * 2.9));
                default: return .63 * Math.tanh(input * 1.18) + .19 * clamp(input, -.53, .62);
            }
        });
        Processor low = new Biquad(Patch.Fx.LOWPASS, rate, type == Patch.Fx.HW_MUFF ? 840 : type == Patch.Fx.HW_RAT ? p[1] : p[2], .71, 0);
        Processor high = new Biquad(Patch.Fx.HIGHPASS, rate, type == Patch.Fx.HW_MUFF ? 1134 : 1350, .71, 0);
        double gain = db(p[3]);
        return (x, i) -> {
            double wet = clip.next(pre.next(x, i), i);
            double a = low.next(wet, i), b = high.next(wet, i);
            if (type == Patch.Fx.HW_RAT) return gain * mix(a, a + b * .32, p[2]);
            if (type == Patch.Fx.HW_MUFF) return gain * mix(a * 1.13, b * 1.37, p[1]);
            return gain * mix(x * .77, a + b * .4, p[1]);
        };
    }

    private static Processor equalizer(Patch.Fx type, int rate, double[] p) {
        if (type == Patch.Fx.HW_API550) {
            Processor low = new Biquad(Patch.Fx.PEAK, rate, p[0], .59 + .105 * Math.abs(p[1]), p[1]);
            Processor mid = new Biquad(Patch.Fx.PEAK, rate, p[2], .64 + .115 * Math.abs(p[3]), p[3]);
            Processor high = new Biquad(Patch.Fx.PEAK, rate, p[4], .56 + .091 * Math.abs(p[5]), p[5]);
            return (x, i) -> Math.tanh(high.next(mid.next(low.next(x, i), i), i) * .83) * 1.16;
        }
        Processor front = UpstreamColor.console(rate, new double[]{p[0], .54, .11, 15400});
        Processor low = new Biquad(Patch.Fx.LOWSHELF, rate, p[1], .72, p[2]);
        Processor mid = new Biquad(Patch.Fx.PEAK, rate, p[3], 1.32, p[4]);
        Processor high = new Biquad(Patch.Fx.HIGHSHELF, rate, 12000, .72, p[5]);
        return (x, i) -> high.next(mid.next(low.next(front.next(x, i), i), i), i);
    }

    private static final class Harmonizer implements Processor {
        private final Delay line;
        private final Circuit.Lowpass low = new Circuit.Lowpass();
        private final double base, grain, step, feedback, seam, output;
        private double phase;

        Harmonizer(int rate, double[] p, boolean right, boolean h910) {
            base = p[1] * rate / 1000 * (right ? 1.07 : 1);
            grain = rate * (h910 ? .019 : .036);
            phase = right ? .51 : .04;
            step = (1 - semis(p[0])) / grain;
            feedback = p[2];
            seam = p[3];
            output = h910 ? 511 : 2047;
            line = new Delay(base + grain + 6);
        }

        public double next(double x, int i) {
            phase = wrap(phase + step);
            double a = line.read(base + phase * grain);
            double b = line.read(base + wrap(phase + .5) * grain);
            double fade = .5 - .5 * cos(phase);
            double splice = clamp((fade - .5) * (1 + 6 * seam) + .5, 0, 1);
            double wet = step == 0 ? line.read(base) : mix(b, a, splice);
            double voiced = Math.rint(wet * output) / output;
            line.push(Math.tanh(x + feedback * voiced));
            return low.next(voiced, .57);
        }
    }
}
