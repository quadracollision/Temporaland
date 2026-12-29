package dev.keiko;

import static dev.keiko.Synth.*;

final class Effects {
    private Effects() {}

    interface Processor {
        double next(double input, int frame);
    }

    static void process(float[] left, float[] right, int rate, Patch.Effect effect) {
        if (effect.type == Patch.Fx.VST_MDA_BANDISTO) {
            PluginEffects.bandisto(left, right, rate, effect);
            return;
        }
        if (HardwareDynamics.supports(effect.type)) {
            HardwareDynamics.process(left, right, rate, effect);
            return;
        }
        switch (effect.type) {
            case SMEAR: case FREEZE: case HW_PEDAL_FREEZE: case REVERSE_REVERB:
                SpectralEffects.process(left, rate, false, effect);
                SpectralEffects.process(right, rate, true, effect);
                return;
            case ROTATE: case SIDE_EQ:
                stereoColor(left, right, rate, effect);
                return;
            case REVERSE:
            case STUTTER:
            case GRANULAR:
                offline(left, rate, effect);
                offline(right, rate, effect);
                return;
            case PING_PONG:
            case WIDTH:
            case COMPRESS:
            case LIMIT:
            case GATE:
            case EXPAND:
                stereo(left, right, rate, effect);
                return;
            default:
                Processor l = processor(effect, rate, false, left.length);
                Processor r = processor(effect, rate, true, right.length);
                for (int i = 0; i < left.length; i++) {
                    if ((i & 4095) == 0) checkCancelled();
                    left[i] = safe(mix(left[i], l.next(left[i], i), effect.mix));
                    right[i] = safe(mix(right[i], r.next(right[i], i), effect.mix));
                }
        }
    }

    static float safe(double value) { return (float) clamp(value, -256, 256); }

    private static Processor processor(Patch.Effect effect, int rate, boolean right, int length) {
        if (effect.type.name().startsWith("VST_")) return PluginEffects.processor(effect, rate);
        if (effect.type.name().startsWith("HW_PEDAL_")) {
            return PedalModulation.create(effect.type, rate, effect.params, right, length);
        }
        if (effect.type.hardware()) return HardwareEffects.processor(effect, rate, right);
        double[] p = effect.params;
        double phase = right ? .25 : 0;
        switch (effect.type) {
            case LOWPASS: case HIGHPASS: case BANDPASS: case NOTCH: case ALLPASS:
                return new Biquad(effect.type, rate, p[0], p[1], 0);
            case PEAK: return new Biquad(effect.type, rate, p[0], p[1], p[2]);
            case LOWSHELF: case HIGHSHELF: return new Biquad(effect.type, rate, p[0], .707, p[1]);
            case LADDER: return new Ladder(rate, p[0], p[1], p[2]);
            case AUTO_WAH: return new Wah(rate, p);
            case FORMANT:
                Processor f1 = new Biquad(Patch.Fx.BANDPASS, rate, mix(790, 330, p[0]), p[1], 0);
                Processor f2 = new Biquad(Patch.Fx.BANDPASS, rate, mix(1350, 860, p[0]), p[1], 0);
                Processor f3 = new Biquad(Patch.Fx.BANDPASS, rate, mix(2790, 2250, p[0]), p[1], 0);
                return (x, i) -> f1.next(x, i) * .85 + f2.next(x, i) * .65 + f3.next(x, i) * .33;
            case COMB:
                return comb(rate / p[0], p[1], p[2]);
            case RESONATOR:
                Processor c1 = comb(rate / p[0], p[3], .38);
                Processor c2 = comb(rate / (p[0] * semis(p[1])), p[3], .48);
                Processor c3 = comb(rate / (p[0] * semis(p[2])), p[3], .55);
                return (x, i) -> (c1.next(x, i) + c2.next(x, i) + c3.next(x, i)) * .36;
            case SOFT_CLIP: return oversample((x, i) -> Math.tanh(x * p[0]));
            case HARD_CLIP: return oversample((x, i) -> clamp(x * p[0], -1, 1));
            case TUBE:
                double bias = Math.tanh(p[1]);
                return oversample((x, i) -> (Math.tanh(x * p[0] + p[1]) - bias) * .78);
            case TAPE:
                Processor tone = new Biquad(Patch.Fx.LOWPASS, rate, p[1], .707, 0);
                Processor tape = oversample((x, i) -> {
                    double signal = x * p[0] + p[2];
                    double saturate = signal / Math.hypot(1, signal);
                    return saturate - p[2] / Math.hypot(1, p[2]);
                });
                return (x, i) -> tone.next(tape.next(x, i), i);
            case RECTIFY:
                return oversample((x, i) -> mix(Math.max(0, x), Math.abs(x), p[1]) * p[0]);
            case FUZZ:
                Processor fuzzTone = new Biquad(Patch.Fx.LOWPASS, rate, p[2], .8, 0);
                Processor fuzz = oversample((x, i) -> Math.tanh(Math.copySign(Math.max(0, Math.abs(x) - p[1]), x) * p[0]));
                return (x, i) -> fuzzTone.next(fuzz.next(x, i), i);
            case WAVEFOLD:
                return oversample((x, i) -> (fold(x * p[0] + p[1]) - fold(p[1])) * .6);
            case BITCRUSH:
                double steps = Math.pow(2, p[0] - 1);
                return (x, i) -> p[0] == 1 ? Math.copySign(.66, x) * Math.min(1, Math.abs(x) * 128) :
                        Math.round(clamp(x, -1, 1) * steps) / steps;
            case DECIMATE:
                return new Processor() {
                    double held;
                    int last = -1;
                    public double next(double x, int i) {
                        int index = (int) (i * Math.min(rate, p[0]) / rate);
                        if (last != index) { held = x; last = index; }
                        return held;
                    }
                };
            case DELAY:
                return comb(rate * p[0] * (right ? 1 + p[2] : 1) / 1000, p[1], p[3]);
            case MULTITAP:
                double spacing = p[0] * rate * (right ? 1.09 : 1) / 1000;
                Delay taps = new Delay(spacing * p[2]);
                double[] gains = new double[(int) p[2]];
                for (int i = 0; i < gains.length; i++) gains[i] = Math.pow(p[1], i);
                return (x, i) -> {
                    double output = 0;
                    for (int n = 0; n < gains.length; n++) output += taps.read(spacing * (n + 1)) * gains[n];
                    taps.push(x);
                    return output * .57;
                };
            case ROOM: case HALL: case PLATE: case SPRING:
                return new Reverb(effect.type, p, rate, right);
            case CHORUS:
                return modDelay(rate, p[2] + p[1] + 1, p[1], p[0], 0, phase, 0, null);
            case FLANGER:
                return modDelay(rate, 1 + p[1], p[1], p[0], p[2], phase, 0, null);
            case VIBRATO:
                return modDelay(rate, 1 + p[1], p[1], p[0], 0, phase, 0, null);
            case LOFI:
                return modDelay(rate, 1 + p[1] + p[2], p[1], p[0], 0, phase, p[2],
                        new Biquad(Patch.Fx.LOWPASS, rate, p[3], .707, 0));
            case PHASER:
                return new Phaser(rate, p, phase);
            case TREMOLO:
                return (x, i) -> {
                    double angle = i * p[0] / rate;
                    double shape = .5 + .5 * mix(cos(angle), Synth.triangle(wrap(angle + .5), p[0] / rate), p[2]);
                    return x * (1 - shape * p[1]);
                };
            case AUTOPAN:
                return (x, i) -> x * (right ? sin(.125 + .125 * p[1] * sin(i * p[0] / rate)) :
                        cos(.125 + .125 * p[1] * sin(i * p[0] / rate))) * Math.sqrt(2);
            case RING:
                return (x, i) -> x * sin(i * p[0] / rate + (right ? p[1] / 360 : 0));
            case FREQ_SHIFT:
                return new FrequencyShift(rate, p[0]);
            case HAAS:
                if (p[0] == 0 || right != (p[0] > 0)) return (x, i) -> x;
                return modDelay(rate, Math.abs(p[0]), 0, 0, 0, 0, 0, null);
            case TRANSIENT:
                return new Transient(rate, p);
            case FADE:
                return (x, i) -> x * Math.min(clamp(i / (Math.max(.00001, p[0]) * length), 0, 1),
                        clamp((length - 1 - i) / (Math.max(.00001, p[1]) * length), 0, 1));
            case GAIN:
                double gain = db(p[0]) * (p[1] == 1 ? -1 : 1);
                return (x, i) -> x * gain;
            case CABINET: return HardwareEffects.cabinet(rate, p[0], p[1], p[2]);
            case DEESS:
                Processor isolate = new Biquad(Patch.Fx.HIGHPASS, rate, p[0], .74, 0);
                return new Processor() {
                    double envelope;
                    final double release = decay(p[3], rate);
                    final double threshold = db(p[1]);
                    public double next(double x, int i) {
                        double band = isolate.next(x, i);
                        envelope = Math.max(Math.abs(band), envelope * release);
                        double reduction = clamp((envelope - threshold) / threshold, 0, 1) * p[2];
                        return x + band * (db(-reduction) - 1);
                    }
                };
            case EXCITER:
                Processor split = new Biquad(Patch.Fx.HIGHPASS, rate, p[0], .71, 0);
                Processor high = new Biquad(Patch.Fx.HIGHPASS, rate, p[0], .71, 0);
                return (x, i) -> x + p[2] * high.next(Math.tanh(split.next(x, i) * p[1] + .27) - .2636248, i);
            case DIFFUSER: return HardwareEffects.diffuser(rate, p[0], p[1], right);
            case DUCK:
                return (x, i) -> {
                    double beat = wrap(i * p[0] / (rate * 60));
                    double recovery = Math.pow(clamp((beat + .02) * 1.15, 0, 1), p[2]);
                    return x * (1 - p[1] * (1 - recovery));
                };
            default: throw new AssertionError(effect.type);
        }
    }

    private static void stereoColor(float[] left, float[] right, int rate, Patch.Effect effect) {
        boolean rotate = effect.type == Patch.Fx.ROTATE;
        double angle = rotate ? effect.params[0] / 360 : 0;
        double cosine = cos(angle), sine = sin(angle);
        Processor filter = rotate ? null : new Biquad(Patch.Fx.LOWSHELF, rate, effect.params[0], .71, effect.params[1]);
        for (int i = 0; i < left.length; i++) {
            if ((i & 4095) == 0) checkCancelled();
            double m = (left[i] + right[i]) * .5, s = (left[i] - right[i]) * .5;
            double mid = rotate ? m * cosine - s * sine : m;
            double side = rotate ? m * sine + s * cosine : filter.next(s, i);
            left[i] = safe(mix(left[i], mid + side, effect.mix));
            right[i] = safe(mix(right[i], mid - side, effect.mix));
        }
    }

    static Processor oversample(Processor shape) {
        return new Processor() {
            double sample, previousMid, previousShaped;
            public double next(double x, int i) {
                double middle = shape.next((x + sample) * .5, i);
                double full = shape.next(x, i);
                double output = (previousMid + 2 * previousShaped + 2 * middle + full) / 6;
                sample = x;
                previousMid = middle;
                previousShaped = full;
                return output;
            }
        };
    }

    static final class Delay {
        final float[] buffer;
        int write;

        Delay(double frames) { buffer = new float[Math.max(4, (int) Math.ceil(frames) + 3)]; }

        double read(double delay) {
            double index = write - Math.max(1, delay);
            if (index < 0) index += buffer.length;
            int lower = (int) index;
            return mix(buffer[lower], buffer[(lower + 1) % buffer.length], index - lower);
        }

        void push(double sample) {
            buffer[write] = safe(sample);
            if (++write == buffer.length) write = 0;
        }
    }

    private static Processor comb(double samples, double feedback, double damping) {
        Delay line = new Delay(samples);
        return new Processor() {
            double filtered;
            public double next(double x, int i) {
                double wet = line.read(samples);
                filtered = mix(wet, filtered, damping);
                line.push(x + feedback * filtered);
                return wet;
            }
        };
    }

    private static Processor modDelay(int rate, double ms, double depth, double hz, double feedback,
                                      double phase, double flutter, Processor tone) {
        double scale = rate / 1000.0;
        Delay line = new Delay((ms + depth + flutter) * scale);
        return (x, i) -> {
            double offset = depth * sin(i * hz / rate + phase) + flutter * sin(i * 8.9 / rate + phase * 2);
            double wet = line.read((ms + offset) * scale);
            line.push(x + wet * feedback);
            return tone == null ? wet : tone.next(wet, i);
        };
    }

    static final class Biquad implements Processor {
        double b0, b1, b2, a1, a2, z1, z2;

        Biquad(Patch.Fx type, int rate, double hz, double q, double gain) { set(type, rate, hz, q, gain); }

        // Robert Bristow-Johnson's Audio EQ Cookbook, W3C Working Group Note.
        void set(Patch.Fx type, int rate, double hz, double q, double gain) {
            double relative = Math.min(hz / rate, .46);
            double c = cos(relative), s = sin(relative), alpha = s / (2 * q);
            double a0 = 1 + alpha;
            a1 = -2 * c;
            a2 = 1 - alpha;
            switch (type) {
                case LOWPASS:
                    b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; break;
                case HIGHPASS:
                    b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; break;
                case BANDPASS:
                    b0 = alpha; b1 = 0; b2 = -alpha; break;
                case NOTCH:
                    b0 = 1; b1 = -2 * c; b2 = 1; break;
                case ALLPASS:
                    b0 = a2; b1 = a1; b2 = a0; break;
                case PEAK:
                    double a = db(gain * .5);
                    b0 = 1 + alpha * a; b1 = a1; b2 = 1 - alpha * a;
                    a0 = 1 + alpha / a; a2 = 1 - alpha / a; break;
                case LOWSHELF:
                case HIGHSHELF:
                    double m = db(gain * .5), plus = m + 1, minus = m - 1;
                    double slope = Math.sqrt(2 * m) * s;
                    if (type == Patch.Fx.LOWSHELF) {
                        b0 = m * (plus - minus * c + slope);
                        b1 = 2 * m * (minus - plus * c);
                        b2 = m * (plus - minus * c - slope);
                        a0 = plus + minus * c + slope;
                        a1 = -2 * (minus + plus * c);
                        a2 = plus + minus * c - slope;
                    } else {
                        b0 = m * (plus + minus * c + slope);
                        b1 = -2 * m * (minus + plus * c);
                        b2 = m * (plus + minus * c - slope);
                        a0 = plus - minus * c + slope;
                        a1 = 2 * (minus - plus * c);
                        a2 = plus - minus * c - slope;
                    }
                    break;
                default: throw new AssertionError(type);
            }
            b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
        }

        public double next(double x, int i) {
            double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    }

    private static final class Ladder implements Processor {
        final double coefficient, resonance, drive;
        final double[] state = new double[4];

        Ladder(int rate, double cutoff, double resonance, double drive) {
            coefficient = 1 - Math.exp(-TAU * Math.min(cutoff, rate * .41) / (rate * 2));
            this.resonance = resonance;
            this.drive = drive;
        }

        public double next(double x, int i) {
            for (int pass = 0; pass < 2; pass++) {
                double value = Math.tanh(x * drive - 3.2 * resonance * state[3]);
                for (int pole = 0; pole < state.length; pole++) {
                    state[pole] += coefficient * (value - state[pole]);
                    value = state[pole];
                }
            }
            return state[3] * (1 + resonance);
        }
    }

    private static final class Wah implements Processor {
        final Biquad filter;
        final double[] p;
        final int rate;
        final double smoothing;
        double envelope;

        Wah(int rate, double[] p) {
            this.rate = rate;
            this.p = p;
            filter = new Biquad(Patch.Fx.BANDPASS, rate, p[0], p[2], 0);
            smoothing = decay(p[3], rate);
        }

        public double next(double x, int i) {
            envelope = mix(Math.abs(x), envelope, smoothing);
            if ((i & 7) == 0) {
                filter.set(Patch.Fx.BANDPASS, rate, p[0] * semis(Math.min(1, envelope * 2) * p[1] * 12), p[2], 0);
            }
            return filter.next(x, i);
        }
    }

    static final class Phaser implements Processor {
        final double[] states, p;
        final int rate;
        final double phase;
        double output, coefficient;

        Phaser(int rate, double[] p, double phase) {
            this.rate = rate;
            this.p = p;
            this.phase = phase;
            states = new double[(int) p[3]];
        }

        public double next(double x, int i) {
            if ((i & 7) == 0) {
                double hz = 160 * Math.pow(23, .5 + .5 * p[1] * sin(p[0] * i / rate + phase));
                double t = Math.tan(Math.PI * hz / rate);
                coefficient = (t - 1) / (t + 1);
            }
            double value = x + output * p[2];
            for (int j = 0; j < states.length; j++) {
                double y = coefficient * value + states[j];
                states[j] = value - coefficient * y;
                value = y;
            }
            output = value;
            return value;
        }
    }

    static final class Reverb implements Processor {
        final Delay[] lines = new Delay[4], diffusion = new Delay[3];
        final double[] time = new double[4], dtime = new double[3], filtered = new double[4], taps = new double[4];
        final double damping, feedback, phase, rate;
        final Patch.Fx type;

        Reverb(Patch.Fx type, double[] p, int rate, boolean right) {
            this.type = type;
            this.rate = rate;
            phase = right ? .43 : 0;
            double[] spacing;
            switch (type) {
                case HALL: spacing = new double[]{33.7, 42.1, 52.3, 62.9}; break;
                case PLATE: spacing = new double[]{17.1, 24.7, 32.9, 39.7}; break;
                case SPRING: spacing = new double[]{19.3, 31.9, 52.9, 89.9}; break;
                default: spacing = new double[]{13.1, 17.9, 23.3, 31.7};
            }
            feedback = p[1];
            damping = p[2];
            for (int i = 0; i < lines.length; i++) {
                time[i] = spacing[i] * p[0] * (right ? 1.059 + i * .007 : 1) * rate / 1000.0;
                lines[i] = new Delay(time[i] + 5);
            }
            for (int i = 0; i < diffusion.length; i++) {
                dtime[i] = Math.max(2, (1.7 + i * 2.13) * p[0] * rate / 1000);
                if (type == Patch.Fx.SPRING) dtime[i] *= .3 + i * .42;
                diffusion[i] = new Delay(dtime[i]);
            }
        }

        public double next(double x, int frame) {
            double injection = x;
            for (int i = 0; i < diffusion.length; i++) {
                double delayed = diffusion[i].read(dtime[i]);
                double gain = type == Patch.Fx.SPRING ? -.64 : .58;
                double y = delayed - gain * injection;
                diffusion[i].push(injection + gain * y);
                injection = y;
            }
            double sum = 0, output = 0;
            for (int i = 0; i < lines.length; i++) {
                double modulation = 2.6 * sin(frame * (.19 + i * .121) / rate + phase + i * .21);
                taps[i] = lines[i].read(time[i] + modulation);
                filtered[i] = mix(taps[i], filtered[i], damping);
                sum += filtered[i];
                output += ((i & 1) == 0 ? 1 : -1) * taps[i];
            }
            for (int i = 0; i < lines.length; i++) {
                lines[i].push(injection * ((i & 1) == 0 ? .47 : -.47) + feedback * (filtered[i] - sum * .5));
            }
            return output * .45 + injection * .07;
        }
    }

    private static final class FrequencyShift implements Processor {
        static final int MID = 63;
        final float[] buffer = new float[128];
        final double[] corners = new double[MID + 1];
        final double relative;
        int position;

        FrequencyShift(int rate, double hz) {
            relative = hz / rate;
            for (int d = 1; d <= MID; d += 2) {
                corners[d] = 2 / (Math.PI * d) * (.54 + .46 * Math.cos(Math.PI * d / MID));
            }
        }

        public double next(double x, int i) {
            if (relative == 0) return x;
            buffer[position] = safe(x);
            int center = (position - MID) & 127;
            double quadrature = 0;
            for (int d = 1; d <= MID; d += 2) {
                quadrature += corners[d] * (buffer[(center + d) & 127] - buffer[(center - d) & 127]);
            }
            position = (position + 1) & 127;
            return buffer[center] * cos(relative * i) + quadrature * sin(relative * i);
        }
    }

    private static final class Transient implements Processor {
        final double fast, slow, attack, sustain;
        double a, b;

        Transient(int rate, double[] p) {
            fast = decay(p[2] * .21, rate);
            slow = decay(p[2] * 2, rate);
            attack = p[0];
            sustain = p[1];
        }

        public double next(double x, int i) {
            double abs = Math.abs(x);
            a = mix(abs, a, fast);
            b = mix(abs, b, slow);
            double sweep = (a - b) / Math.max(.002, a + b);
            return x * db(18 * (sweep > 0 ? sweep * attack : -sweep * sustain));
        }
    }

    private static void stereo(float[] left, float[] right, int rate, Patch.Effect effect) {
        double[] p = effect.params;
        double wet = effect.mix;
        if (effect.type == Patch.Fx.WIDTH) {
            for (int i = 0; i < left.length; i++) {
                if ((i & 4095) == 0) checkCancelled();
                double mid = (left[i] + right[i]) * .5;
                double side = (left[i] - right[i]) * .5 * mix(1, p[0], wet);
                left[i] = safe(mid + side);
                right[i] = safe(mid - side);
            }
            return;
        }
        if (effect.type == Patch.Fx.PING_PONG) {
            double spacing = p[0] * rate / 1000;
            Delay l = new Delay(spacing), r = new Delay(spacing);
            double lastL = 0, lastR = 0;
            for (int i = 0; i < left.length; i++) {
                if ((i & 4095) == 0) checkCancelled();
                double outL = l.read(spacing), outR = r.read(spacing);
                lastL = mix(outL, lastL, p[2]); lastR = mix(outR, lastR, p[2]);
                l.push(left[i] + lastR * p[1]);
                r.push(lastL * p[1] + (right[i] - left[i]) * .6);
                left[i] = safe(mix(left[i], outL, wet));
                right[i] = safe(mix(right[i], outR, wet));
            }
            return;
        }

        double threshold = db(p[0]);
        double attack = decay(effect.type == Patch.Fx.COMPRESS ? p[2] : .4, rate);
        double release = decay(effect.type == Patch.Fx.COMPRESS ? p[3] : p[p.length - 1], rate);
        double makeup = effect.type == Patch.Fx.COMPRESS ? db(p[4]) : 1;
        double envelope = 0, gain = 1;
        for (int i = 0; i < left.length; i++) {
            if ((i & 4095) == 0) checkCancelled();
            double signal = Math.max(Math.abs(left[i]), Math.abs(right[i]));
            envelope = mix(signal, envelope, signal > envelope ? attack : release);
            switch (effect.type) {
                case COMPRESS:
                    gain = Math.pow(Math.min(1, threshold / Math.max(threshold, envelope)), 1 - 1 / p[1]) * makeup;
                    break;
                case LIMIT:
                    double target = Math.min(1, threshold / Math.max(threshold, signal));
                    gain = target < gain ? target : mix(target, gain, release);
                    break;
                case GATE:
                    gain = mix(envelope >= threshold ? 1 : 0, gain, envelope >= threshold ? attack : release);
                    break;
                case EXPAND:
                    gain = Math.pow(Math.min(1, envelope / threshold), p[1] - 1);
                    break;
                default: throw new AssertionError(effect.type);
            }
            double mix = mix(1, gain, wet);
            left[i] = safe(left[i] * mix);
            right[i] = safe(right[i] * mix);
        }
    }

    static double decay(double milliseconds, int sampleRate) {
        return Math.exp(-1000 / (milliseconds * sampleRate));
    }

    private static void offline(float[] data, int rate, Patch.Effect effect) {
        float[] source = data.clone();
        int length = data.length;
        double[] p = effect.params;
        int slice = effect.type == Patch.Fx.REVERSE ? 1 : (int) (p[0] * rate / 1000);
        int window = effect.type == Patch.Fx.GRANULAR ? Math.max(24, (int) (p[1] * rate / 1000)) : 32;
        int hop = Math.max(1, window / 4);
        double ratio = effect.type == Patch.Fx.GRANULAR ? semis(p[0]) : 1;
        for (int i = 0; i < length; i++) {
            if ((i & 4095) == 0) checkCancelled();
            double sample;
            switch (effect.type) {
                case REVERSE:
                    sample = source[length - 1 - i];
                    break;
                case STUTTER:
                    int segment = i / slice, position = i % slice;
                    int origin = segment / (int) p[1] * (int) p[1] * slice;
                    int fade = Math.min(slice / 3, rate / 250);
                    double edge = Math.min(1, Math.min(position, slice - 1 - position) / (double) fade);
                    sample = source[origin + position] * (.5 - .5 * cos(.5 * edge));
                    break;
                case GRANULAR:
                    double output = 0, sum = 0;
                    for (int g = 0; g < 4; g++) {
                        int start = (i / hop - g) * hop;
                        double progress = (double) (i - start) / window;
                        double weight = .5 - .5 * cos(progress);
                        double center = start + window * .5;
                        output += sample(source, center + (i - center) * ratio) * weight;
                        sum += weight;
                    }
                    sample = output / Math.max(.001, sum);
                    break;
                default: throw new AssertionError(effect.type);
            }
            data[i] = safe(mix(source[i], sample, effect.mix));
        }
    }

    private static double sample(float[] data, double position) {
        if (position < 0 || position >= data.length - 1) return 0;
        int i = (int) position;
        return mix(data[i], data[i + 1], position - i);
    }
}
