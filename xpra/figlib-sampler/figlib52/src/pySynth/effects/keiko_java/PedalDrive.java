package dev.keiko;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class PedalDrive {
    private PedalDrive() {}

    static Processor create(Patch.Fx type, int rate, double[] p) {
        switch (type) {
            case HW_PEDAL_TS808: {
                Processor mid = feedbackClip(rate, 650, p[0], .6, .6);
                return toned(rate, mid, 1190, 5900, p[1], p[2]);
            }
            case HW_PEDAL_SD1: {
                Processor mid = feedbackClip(rate, 720, p[0], .53, .94);
                return toned(rate, mid, 1150, 7350, p[1], p[2]);
            }
            case HW_PEDAL_DS1: {
                Processor pre = new Biquad(Patch.Fx.HIGHPASS, rate, 101, .68, 0);
                Processor first = new Biquad(Patch.Fx.PEAK, rate, 490, .8, 6.7);
                Processor clip = oversample((x, i) -> clamp(x * p[0] * 1.7, -.61, .62));
                Processor tone = notchTone(rate, 350, 1138, p[1], p[2]);
                return (x, i) -> tone.next(clip.next(first.next(pre.next(x, i), i), i), i);
            }
            case HW_PEDAL_BD2: {
                Processor pre = new Biquad(Patch.Fx.HIGHPASS, rate, 60, .71, 0);
                Processor stage = oversample((x, i) -> {
                    double first = Math.tanh(x * p[0] * .85 + .18) - .17808;
                    return Math.tanh(first * (1.1 + p[0] * .42) + .11) - .109558;
                });
                return toned(rate, (x, i) -> stage.next(pre.next(x, i), i), 1530, 8900, p[1], p[2]);
            }
            case HW_PEDAL_HM2: {
                Processor input = new Biquad(Patch.Fx.HIGHPASS, rate, 120, .74, 0);
                Processor clip = oversample((x, i) -> clamp(Math.tanh(x * p[0] * 2.2) * 1.84, -.78, .78));
                Processor low = new Biquad(Patch.Fx.PEAK, rate, 88, 1.8, mix(-4, 16.3, p[1]));
                Processor high = new Biquad(Patch.Fx.PEAK, rate, 1030, 1.4, mix(-7, 18.7, p[2]));
                Processor last = new Biquad(Patch.Fx.LOWPASS, rate, 6800, .72, 0);
                double gain = db(p[3] - 3.7);
                return (x, i) -> gain * Math.tanh(last.next(high.next(low.next(clip.next(input.next(x, i), i), i), i), i) * .91);
            }
            case HW_PEDAL_MT2: {
                Processor pre = new Biquad(Patch.Fx.PEAK, rate, 937, 1.1, 13);
                Processor clip = oversample((x, i) -> Math.tanh(Math.tanh(x * p[0] * 1.12) * 3.7));
                Processor bass = new Biquad(Patch.Fx.LOWSHELF, rate, 105, .72, p[1]);
                Processor mid = new Biquad(Patch.Fx.PEAK, rate, p[3], 1.7, p[4]);
                Processor top = new Biquad(Patch.Fx.HIGHSHELF, rate, 4100, .7, p[2]);
                double gain = db(p[5]);
                return (x, i) -> gain * top.next(mid.next(bass.next(clip.next(pre.next(x, i), i), i), i), i) * .73;
            }
            case HW_PEDAL_FUZZFACE:
            case HW_PEDAL_BENDER: {
                boolean bender = type == Patch.Fx.HW_PEDAL_BENDER;
                Processor input = new Biquad(Patch.Fx.HIGHPASS, rate, bender ? 128 : 42, .68, 0);
                double bias = Math.tanh(p[1]);
                Processor clip = oversample((x, i) -> {
                    double pre = Math.tanh(x * p[0] * (bender ? 1.27 : .68) + p[1]) - bias;
                    double threshold = bender ? (1 - p[2]) * .072 : 0;
                    pre = Math.copySign(Math.max(0, Math.abs(pre) - threshold), pre);
                    double fuzz = Math.tanh(pre * (bender ? 3.6 + p[2] * 1.8 : 3.2 - p[2] * 1.9));
                    return bender ? Math.tanh(fuzz * 1.62 + .17) - .16838 : mix(fuzz, x, p[2] * .43);
                });
                return toned(rate, (x, i) -> clip.next(input.next(x, i), i), 2600, bender ? 7300 : 5300, .63, p[3]);
            }
            case HW_PEDAL_OCTAVIA: case HW_PEDAL_SUPERFUZZ: case HW_PEDAL_FOXX: {
                boolean fox = type == Patch.Fx.HW_PEDAL_FOXX;
                boolean superFuzz = type == Patch.Fx.HW_PEDAL_SUPERFUZZ;
                Processor input = new Biquad(Patch.Fx.BANDPASS, rate, fox ? 515 : 765, .6, 0);
                double octave = fox ? p[2] : p[1];
                Processor clip = oversample((x, i) -> {
                    double amp = Math.tanh(x * p[0]);
                    double rectified = Math.abs(amp);
                    double blend = mix(amp, rectified, octave);
                    return clamp(blend * (superFuzz ? 2.4 : 1.35), -.77, .87);
                });
                Processor notch = new Biquad(Patch.Fx.PEAK, rate, 970, .84, superFuzz ? -19 * p[2] : -2);
                Processor tone = notchTone(rate, fox ? 570 : 1480, fox ? 1920 : 2770, fox ? p[1] : superFuzz ? .63 : p[2], p[3]);
                return (x, i) -> tone.next(notch.next(clip.next(input.next(x, i), i), i), i);
            }
            case HW_PEDAL_OCD: {
                Processor low = new Biquad(Patch.Fx.LOWSHELF, rate, p[2] > 0 ? 320 : 96, .7, -4.2);
                Processor clip = oversample((x, i) -> {
                    double driven = x * p[0];
                    return mix(clamp(driven, -.74, .79), Math.tanh(driven * 1.65), .38);
                });
                return toned(rate, (x, i) -> clip.next(low.next(x, i), i), 1550, p[2] > 0 ? 11700 : 8000, p[1], p[3]);
            }
            case HW_PEDAL_DOD250: {
                Processor low = new Biquad(Patch.Fx.HIGHPASS, rate, mix(475, 37, p[1]), .72, 0);
                Processor clip = oversample((x, i) -> clamp(x * p[0] * .97, -.65, .65));
                return toned(rate, (x, i) -> clip.next(low.next(x, i), i), 2600, 11800, .77, p[2]);
            }
            default: throw new AssertionError(type);
        }
    }

    private static Processor feedbackClip(int rate, double corner, double drive, double lower, double upper) {
        Processor high = new Biquad(Patch.Fx.HIGHPASS, rate, corner, .65, 0);
        Processor clip = oversample((x, i) -> {
            double v = x * drive;
            double cap = v < 0 ? lower : upper;
            return cap * Math.tanh(v / cap);
        });
        return (x, i) -> x * .24 + clip.next(high.next(x, i), i) * .83;
    }

    private static Processor toned(int rate, Processor core, double low, double high, double tone, double db) {
        Processor filter = new Biquad(Patch.Fx.LOWPASS, rate, mix(low, high, tone * tone), .76, 0);
        double level = Synth.db(db);
        return (x, i) -> filter.next(core.next(x, i), i) * level;
    }

    private static Processor notchTone(int rate, double low, double high, double tone, double db) {
        Processor lowPath = new Biquad(Patch.Fx.LOWPASS, rate, low, .74, 0);
        Processor highPath = new Biquad(Patch.Fx.HIGHPASS, rate, high, .73, 0);
        double level = Synth.db(db) * 1.5;
        return (x, i) -> mix(lowPath.next(x, i), highPath.next(x, i), tone) * level;
    }
}
