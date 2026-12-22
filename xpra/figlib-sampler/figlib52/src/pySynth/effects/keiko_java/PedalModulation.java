package dev.keiko;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class PedalModulation {
    private PedalModulation() {}

    static Processor create(Patch.Fx type, int rate, double[] p, boolean right, int frames) {
        switch (type) {
            case HW_PEDAL_CRYBABY: return wah(rate, p, false);
            case HW_PEDAL_QTRON: return wah(rate, p, true);
            case HW_PEDAL_UNIVIBE: return vibe(rate, p, right);
            case HW_PEDAL_SMALLSTONE:
                return new Phaser(rate, new double[]{p[0], p[2], p[1] > 0 ? .77 : .17, 4}, right ? .12 : 0);
            case HW_PEDAL_SMALLCLONE: case HW_PEDAL_MISTRESS: case HW_PEDAL_VB2:
                return modulatedBbd(type, rate, p, right);
            case HW_PEDAL_DM2: case HW_PEDAL_DD3: return echo(type, rate, p);
            case HW_PEDAL_RV2: {
                Patch.Fx mode = p[2] == 0 ? Patch.Fx.ROOM : p[2] == 1 ? Patch.Fx.PLATE : Patch.Fx.HALL;
                Processor tank = new Reverb(mode, new double[]{1.2 + p[2] * .42, p[0], .74 - p[1] * .63}, rate, right);
                Processor color = new Biquad(Patch.Fx.LOWPASS, rate, mix(2050, 12200, p[1]), .71, 0);
                return (x, i) -> color.next(Math.rint(tank.next(x, i) * 2047) / 2047, i);
            }
            case HW_PEDAL_TR2:
                return (x, i) -> {
                    double phase = i * p[0] / rate;
                    double round = .5 + .5 * sin(phase);
                    double square = .5 + .5 * Math.tanh(8 * sin(phase));
                    return x * (1 - p[1] * mix(round, square, p[2]));
                };
            case HW_PEDAL_WHAMMY: return pitch(rate, p, frames);
            default: return PedalDrive.create(type, rate, p);
        }
    }

    private static Processor wah(int rate, double[] p, boolean envelope) {
        Circuit.Filter filter = new Circuit.Filter();
        Circuit.Lowpass follower = new Circuit.Lowpass();
        Circuit.Filter.Mode view = !envelope || p[4] == 1 ? Circuit.Filter.Mode.BAND
                : p[4] == 0 ? Circuit.Filter.Mode.LOW : Circuit.Filter.Mode.HIGH;
        double smoothing = Circuit.pole(32, rate);
        return (x, i) -> {
            double position;
            if (envelope) {
                double detected = follower.next(Math.abs(x), smoothing);
                position = clamp(detected * p[0], 0, 1);
                if (p[3] == 1) position = 1 - position;
                position *= p[1];
            } else {
                position = clamp(p[0] + p[1] * .55 * sin(i * p[2] / rate), 0, 1);
            }
            if ((i & 7) == 0) {
                double hz = (envelope ? 225 : 360) * Math.pow(envelope ? 19 : 6.6, position);
                filter.tune(hz, envelope ? p[2] : p[3], rate);
            }
            double wet = filter.process(x, view);
            return Math.tanh(wet * (view == Circuit.Filter.Mode.BAND ? 2.1 : 1.15));
        };
    }

    private static Processor vibe(int rate, double[] p, boolean right) {
        double[] caps = {1, 2.93, .68, 1.74}, state = new double[4], a = new double[4];
        Circuit.Lowpass lamp = new Circuit.Lowpass();
        double lampPole = Circuit.pole(11, rate);
        return (x, i) -> {
            double phase = i * p[0] / rate + (right ? .14 : 0);
            double lfo = Math.pow(.5 + .5 * sin(phase), 1.76);
            double brightness = lamp.next(lfo, lampPole);
            if ((i & 7) == 0) {
                for (int k = 0; k < caps.length; k++) {
                    double hz = (230 + 2780 * brightness * p[1]) * caps[k];
                    double g = Math.tan(Math.PI * clamp(hz / rate, .002, .42));
                    a[k] = (g - 1) / (g + 1);
                }
            }
            double out = x;
            for (int k = 0; k < state.length; k++) {
                double y = a[k] * out + state[k];
                state[k] = out - a[k] * y;
                out = y;
            }
            return p[2] > 0 ? out : -out;
        };
    }

    private static Processor modulatedBbd(Patch.Fx type, int rate, double[] p, boolean right) {
        double ms = rate / 1000.0;
        double base, depth, frequency, feedback, cutoff;
        switch (type) {
            case HW_PEDAL_MISTRESS:
                base = 6.1; depth = 5.5 * p[1]; frequency = p[3] == 1 ? 0 : p[0]; feedback = p[2]; cutoff = 6150; break;
            case HW_PEDAL_VB2:
                base = 9.2; depth = 3.35 * p[1]; frequency = p[0]; feedback = 0; cutoff = 8800; break;
            default:
                base = 11.9; depth = p[1] == 0 ? 2.1 : 5.1; frequency = p[0]; feedback = .07; cutoff = mix(3450, 12600, p[2]);
                break;
        }
        Delay delay = new Delay((base + depth + 2) * ms);
        Circuit.Lowpass rolloff = new Circuit.Lowpass();
        double coefficient = Circuit.pole(cutoff, rate);
        double shift = right ? .29 : 0;
        return (x, i) -> {
            double t = i / (double) rate;
            double cycle = frequency == 0 ? .43 : t * frequency + shift;
            double envelope = type == Patch.Fx.HW_PEDAL_VB2 ? 1 - Math.exp(-t * 1000 / p[2]) : 1;
            double stage = type == Patch.Fx.HW_PEDAL_MISTRESS ? 1 - 4 * Math.abs(wrap(cycle) - .5) : sin(cycle);
            double tap = delay.read((base + stage * depth * envelope) * ms);
            double wet = rolloff.next(tap, coefficient);
            delay.push(Math.tanh(x * 1.08 + toFeedback(wet, type) * feedback));
            return type == Patch.Fx.HW_PEDAL_MISTRESS ? -wet : wet;
        };
    }

    private static double toFeedback(double wet, Patch.Fx type) {
        return type == Patch.Fx.HW_PEDAL_MISTRESS ? -wet : wet;
    }

    private static Processor echo(Patch.Fx type, int rate, double[] p) {
        boolean bucket = type == Patch.Fx.HW_PEDAL_DM2;
        double time = p[0] * rate / 1000;
        Delay line = new Delay(time);
        Circuit.Lowpass color = new Circuit.Lowpass();
        Circuit.Lowpass detect = new Circuit.Lowpass();
        double pole = Circuit.pole(bucket ? mix(5700, 1880, p[2]) : mix(17200, 6750, p[2]), rate);
        return (x, i) -> {
            double signal = color.next(line.read(time), pole);
            double record = x + signal * p[1];
            if (bucket) {
                record = Math.tanh(record / (.81 + detect.next(Math.abs(record), .018) * .31));
            } else {
                double scale = Math.pow(2, 15 - p[2] * 3);
                record = Math.rint(clamp(record, -1, 1) * scale) / scale;
            }
            line.push(record);
            return signal;
        };
    }

    private static Processor pitch(int rate, double[] p, int frames) {
        double window = p[3] * rate / 1000;
        Delay buffer = new Delay(window + 9);
        return new Processor() {
            double phase = .39;
            public double next(double x, int i) {
                double treadle = clamp(p[1] + p[2] * i / frames, 0, 1);
                double ratio = semis(p[0] * treadle);
                if (ratio == 1) {
                    buffer.push(x);
                    return x;
                }
                phase = wrap(phase + (1 - ratio) / window);
                double second = wrap(phase + .5);
                double a = buffer.read(3 + phase * window), b = buffer.read(3 + second * window);
                double fade = .5 - .5 * cos(phase);
                buffer.push(x);
                return mix(b, a, fade);
            }
        };
    }
}
