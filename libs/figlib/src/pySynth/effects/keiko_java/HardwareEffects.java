package dev.keiko;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class HardwareEffects {
    private HardwareEffects() {}

    static Processor processor(Patch.Effect effect, int rate, boolean right) {
        double[] p = effect.params;
        switch (effect.type) {
            case HW_SPACE_ECHO:
                return new MultiHead(p, rate, right, true);
            case HW_BINSON:
                return new MultiHead(p, rate, right, false);
            case HW_BBD:
                return new MultiHead(p, rate, right, false, true);
            case HW_JUNO_CHORUS:
            case HW_DIMENSION:
            case HW_ENSEMBLE:
                return new BbdChorus(effect.type, p, rate, right);
            case HW_PHASE90: {
                Processor phaser = new Phaser(rate, new double[]{p[0], p[1], p[2], 4}, 0);
                return (x, i) -> phaser.next(Math.tanh(x * p[3]), i);
            }
            case HW_ELECTRIC_FLANGE: {
                Delay line = new Delay((p[3] + p[1] + 1) * rate / 1000);
                Circuit.Lowpass tone = new Circuit.Lowpass();
                double coefficient = Circuit.pole(5900, rate);
                Circuit.TriangleLfo sweep = new Circuit.TriangleLfo(p[0], rate, right);
                return (x, i) -> {
                    double ms = p[3] + p[1] * sweep.next();
                    double wet = tone.next(line.read(Math.max(.13, ms) * rate / 1000), coefficient);
                    line.push(Math.tanh(x + wet * p[2]));
                    return -wet;
                };
            }
            case HW_GATE_ROOM:
                return gatedRoom(p, rate, right);
            case HW_RACK_HALL:
                return rackHall(p, rate, right);
            case HW_SP1200:
            case HW_MPC60:
            case HW_AMIGA:
                return new Converter(effect.type, p, rate);
            case HW_PULTEC:
                return passiveEq(p, rate);
            case HW_CONSOLE:
                return UpstreamColor.console(rate, p);
            case HW_TAPE_MACHINE:
                return UpstreamColor.tape(rate, p, right);
            case HW_TUBE_AMP:
                return valveAmp(p, rate);
            case HW_DIODE_FILTER: {
                Circuit.DiodeLadder diode = new Circuit.DiodeLadder(rate);
                diode.tune(p[0], p[1], p[2]);
                return (x, i) -> diode.next(x);
            }
            case HW_TRANSISTOR_FILTER: {
                TransistorLadder ladder = new TransistorLadder(rate);
                ladder.tune(p[0], p[1], p[2]);
                return (x, i) -> ladder.next(x);
            }
            case HW_DUAL_VCF: {
                Circuit.Filter high = new Circuit.Filter(), low = new Circuit.Filter();
                double q = .7 + 6.8 * p[2];
                high.tune(p[0], q, rate);
                low.tune(p[1], q, rate);
                return (x, i) -> Math.tanh(low.process(Math.tanh(high.process(Math.tanh(x * p[3]),
                        Circuit.Filter.Mode.HIGH) * (1 + .58 * p[2])), Circuit.Filter.Mode.LOW));
            }
            default: return VintageRack.processor(effect, rate, right);
        }
    }

    private static final class MultiHead implements Processor {
        private final Delay line;
        private final double spacing, drive, feedback, phase, drift, springAmount;
        private final Reverb spring;
        private final int bits, heads, rate;
        private final boolean tape, bbd;
        private final Circuit.Lowpass tone = new Circuit.Lowpass(), wander = new Circuit.Lowpass();
        private final double coefficient;
        private long noiseState = 0x4d4554414cL;

        MultiHead(double[] p, int rate, boolean right, boolean tape) {
            this(p, rate, right, tape, false);
        }

        MultiHead(double[] p, int rate, boolean right, boolean tape, boolean bbd) {
            this.rate = rate;
            this.tape = tape;
            this.bbd = bbd;
            phase = right ? .16 : 0;
            heads = bbd ? 1 : tape ? 3 : 4;
            bits = bbd ? 1 : (int) p[2];
            feedback = p[1];
            drift = p[3];
            springAmount = tape ? p[4] : 0;
            drive = bbd ? p[4] : tape ? p[5] : p[4];
            spacing = p[0] * rate / 1000;
            line = new Delay(spacing * (heads + .25) + rate * .018);
            coefficient = Circuit.pole(bbd ? p[2] : tape ? 4700 : 6300, rate);
            spring = tape ? new Reverb(Patch.Fx.SPRING, new double[]{.8, .76, .51}, rate, right) : null;
        }

        public double next(double x, int frame) {
            double output = 0;
            int active = 0;
            noiseState ^= noiseState << 13;
            noiseState ^= noiseState >>> 7;
            noiseState ^= noiseState << 17;
            double driftNoise = wander.next((noiseState >>> 48) / 32768.0 - 1, .008);
            for (int head = 1; head <= heads; head++) {
                if ((bits & (1 << (head - 1))) == 0) continue;
                double motion = sin(frame * .62 / rate + phase + head * .13) * .00145
                        + sin(frame * 8.4 / rate + head * .29) * .00052 + driftNoise * .003;
                double time = spacing * head * (tape || bbd ? 1 : 1 + head * .013) + motion * drift * rate;
                output += line.read(time) / (1 + head * .11);
                active++;
            }
            output /= Math.sqrt(Math.max(1, active));
            double band = tone.next(output, coefficient);
            double voiced = tape || bbd ? Math.tanh(x * drive + band * feedback + .13) - .12927258
                    : Math.sin(clamp(x * drive + band * feedback, -1.57, 1.57));
            line.push(voiced);
            return band + (springAmount == 0 ? 0 : springAmount * spring.next(x, frame));
        }
    }

    private static final class BbdChorus implements Processor {
        private final Patch.Fx type;
        private final double[] p;
        private final int rate;
        private final boolean right;
        private final Delay delay;
        private final Circuit.Lowpass tone = new Circuit.Lowpass();
        private final double cutoff;
        private final Circuit.TriangleLfo sweep;
        private long noise = 0x267355af65819fL;

        BbdChorus(Patch.Fx type, double[] p, int rate, boolean right) {
            this.type = type;
            this.p = p;
            this.rate = rate;
            this.right = right;
            double frequency = p[0] == 1 ? .51 : p[0] == 2 ? .83 : 2.31;
            sweep = new Circuit.TriangleLfo(frequency, rate, right);
            delay = new Delay(rate * .065);
            cutoff = Circuit.pole(type == Patch.Fx.HW_ENSEMBLE ? 7100 : 10400, rate);
            if (right) noise ^= 0x5364;
        }

        public double next(double x, int frame) {
            double t = frame / (double) rate;
            double scale = rate / 1000.0;
            double wet;
            if (type == Patch.Fx.HW_JUNO_CHORUS) {
                int mode = (int) p[0];
                wet = delay.read((9.8 + p[1] * (mode == 3 ? 2.3 : 4.2) * sweep.next()) * scale);
                noise ^= noise << 13;
                noise ^= noise >>> 7;
                noise ^= noise << 17;
                wet += p[2] * .018 * ((noise >>> 48) / 32768.0 - 1);
            } else if (type == Patch.Fx.HW_DIMENSION) {
                double phase = right ? .5 : 0;
                double accent = p[0] * p[2];
                double a = delay.read((12 + accent * .68 * sin(t * .34 + phase)) * scale);
                double b = delay.read((17 + accent * 1.11 * sin(t * .52 + phase + .5)) * scale);
                wet = mix((a + b) * .5, right ? b : a, p[1]);
            } else {
                wet = 0;
                for (int line = 0; line < 3; line++) {
                    double phase = line / 3.0 + (right ? .155 : 0);
                    double offset = 20 + line * 1.31 + p[1] * sin(t * p[0] + phase)
                            + 1.8 * p[2] * sin(t * (5.9 + line * .38) + phase);
                    wet += delay.read(offset * scale) / 3;
                }
            }
            delay.push(x);
            return tone.next(wet, cutoff);
        }
    }

    private static Processor gatedRoom(double[] p, int rate, boolean right) {
        Processor room = new Reverb(Patch.Fx.ROOM, new double[]{p[0], .83 + p[3] * .1, p[2]}, rate, right);
        int gateFrames = (int) (p[1] * rate / 1000), fade = Math.max(1, rate / 95);
        return new Processor() {
            double detector, gain;
            int closeAt;
            public double next(double x, int i) {
                detector = Math.max(detector * .997, Math.abs(x));
                if (detector > .095) closeAt = i + gateFrames;
                double target = clamp((closeAt - i) / (double) fade, 0, 1);
                gain = mix(gain, target, .02);
                return room.next(x, i) * gain;
            }
        };
    }

    private static Processor rackHall(double[] p, int rate, boolean right) {
        Processor hall = new Reverb(Patch.Fx.HALL, p, rate, right);
        Circuit.Lowpass bandwidth = new Circuit.Lowpass();
        double pole = Circuit.pole(6460 + 3960 * (1 - p[2]), rate);
        double dac = (1 << ((int) p[3] - 1)) - 1;
        return (x, i) -> bandwidth.next(Math.rint(hall.next(x, i) * dac) / dac, pole);
    }

    private static Processor passiveEq(double[] p, int rate) {
        Processor boost = new Biquad(Patch.Fx.LOWSHELF, rate, p[0], .707, p[1]);
        Processor cut = new Biquad(Patch.Fx.LOWSHELF, rate, p[0] * 2.31, .707, -p[2]);
        Processor air = new Biquad(Patch.Fx.PEAK, rate, p[3], .48, p[4]);
        return (x, i) -> Math.tanh(air.next(cut.next(boost.next(x, i), i), i) * .94) * 1.08;
    }

    private static Processor valveAmp(double[] p, int rate) {
        Processor speaker = cabinet(rate, p[3], p[4], .4);
        Processor input = new Biquad(Patch.Fx.HIGHPASS, rate, 47, .78, 0);
        return new Processor() {
            double sag;
            final double bias = Math.tanh(p[1]);
            public double next(double x, int i) {
                double signal = input.next(x, i) * p[0];
                sag = mix(sag, Math.abs(signal), .012);
                double valve = Math.tanh(signal / (1 + p[2] * sag * 1.3) + p[1]) - bias;
                return mix(valve, speaker.next(valve, i), p[4]);
            }
        };
    }

    static Processor cabinet(int rate, double cutoff, double body, double distance) {
        Processor top = new Biquad(Patch.Fx.LOWPASS, rate, cutoff, .75, 0);
        Processor bottom = new Biquad(Patch.Fx.HIGHPASS, rate, 52 + 83 * distance, .79, 0);
        Processor resonance = new Biquad(Patch.Fx.PEAK, rate, 137 + 89 * distance, .98, 8.5 * body);
        double reflection = rate * (.0007 + .0036 * distance);
        Delay line = new Delay(reflection);
        return (x, i) -> {
            double wet = top.next(resonance.next(bottom.next(x, i), i), i);
            double delayed = line.read(reflection);
            line.push(wet);
            return wet - delayed * distance * .28;
        };
    }

    static Processor diffuser(int rate, double ms, double gain, boolean right) {
        Delay[] delays = new Delay[4];
        double[] lengths = new double[delays.length];
        for (int i = 0; i < delays.length; i++) {
            lengths[i] = rate * .001 * (3.7 + i * 4.17) * ms * (right ? 1.13 : 1);
            delays[i] = new Delay(lengths[i]);
        }
        return (x, i) -> {
            double out = x;
            for (int stage = 0; stage < delays.length; stage++) {
                Delay delay = delays[stage];
                double tap = delay.read(lengths[stage]);
                double rotate = (stage & 1) == 0 ? gain : -gain;
                double y = tap - rotate * out;
                delay.push(out + rotate * y);
                out = y;
            }
            return out;
        };
    }

    private static final class Converter implements Processor {
        private final double step, scale, pole, drive, preEmphasis, smoothing;
        private final boolean amiga;
        private final Circuit.Lowpass smooth = new Circuit.Lowpass(), cut = new Circuit.Lowpass(), convert = new Circuit.Lowpass();
        private double clock = 1, previous, held;

        Converter(Patch.Fx type, double[] p, int rate) {
            boolean sp = type == Patch.Fx.HW_SP1200;
            amiga = type == Patch.Fx.HW_AMIGA;
            double clockHz = amiga ? p[0] : (sp ? 26040 : 40000) * semis(p[0]);
            step = Math.min(1, clockHz / rate);
            scale = amiga ? 127 : 2047;
            pole = Circuit.pole(amiga ? mix(18100, 3500, p[1]) : p[1], rate);
            smoothing = Circuit.pole(Math.min(sp ? .46 : .42, clockHz / rate * .46) * rate, rate);
            drive = amiga ? p[2] : sp ? p[2] : p[3];
            preEmphasis = amiga ? 0 : sp ? p[3] * .14 : p[2] * .74;
        }

        public double next(double x, int i) {
            double band = smooth.next(x, smoothing);
            double up = band + (band - previous) * preEmphasis;
            previous = band;
            clock += step;
            if (clock >= 1) {
                clock = wrap(clock);
                held = Math.rint(Math.tanh(up * drive) * scale) / scale;
            }
            return cut.next(held - (held - convert.next(held, .38)) * preEmphasis * .5, pole);
        }
    }
}
