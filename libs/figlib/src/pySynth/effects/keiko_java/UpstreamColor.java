/*
 * Adapted from Console5Channel and ToTape6.
 * Copyright (c) 2016 airwindows. MIT license.
 */
package dev.keiko;

import java.util.Random;

import static dev.keiko.Synth.*;
import static dev.keiko.Effects.*;

final class UpstreamColor {
    private UpstreamColor() {}

    static Processor console(int rate, double[] p) {
        double overall = rate / 44100.0;
        double servoTrim = .0000001 / overall;
        double bassTrim = .005 / overall;
        Processor high = new Biquad(Patch.Fx.LOWPASS, rate, p[3], .71, 0);
        return new Processor() {
            double lastSample, lastSlew, correction;

            public double next(double x, int frame) {
                // Console5Channel slew encoding and DC servo.
                double input = x * p[0];
                double difference = lastSample - input;
                lastSample = input;
                difference = lastSlew + Math.asin(clamp(difference, -1, 1));
                correction += input - difference;
                lastSlew = clamp(difference, -1, 1);
                double nearZero = 1 - Math.abs(lastSlew);
                if (correction > 0) correction -= servoTrim;
                if (correction < 0) correction += servoTrim;
                lastSlew += correction * .0000005;
                lastSlew *= 1 - nearZero * nearZero * bassTrim;
                // Console5's slew representation is inverted. Match positive through polarity here.
                double encoded = -Math.sin(clamp(difference, -Math.PI / 2, Math.PI / 2));
                double iron = Math.tanh(encoded * 1.42 + p[2]) - Math.tanh(p[2]);
                return high.next(mix(encoded, iron, p[1]), frame);
            }
        };
    }

    static Processor tape(int rate, double[] p, boolean right) {
        double overall = rate / 44100.0;
        double wear = p[3], speed = p[1] / 15;
        double depth = wear * wear * overall * 70;
        double flutterTrim = .0024 * wear * wear / overall;
        double bias = Math.tanh(p[2]);
        double headBumpFreq = .12 / overall;
        double roll = (.31 + .23 * speed) / overall;
        Delay line = new Delay(Math.max(5, depth * 2 + 4));
        Processor bump = new Biquad(Patch.Fx.BANDPASS, rate, 38 * speed + 26, 1.28, 0);
        Processor tone = new Biquad(Patch.Fx.LOWPASS, rate, mix(17500, 8200, wear) * Math.sqrt(speed), .73, 0);
        Random noise = new Random(right ? 5079 : 5063);
        return new Processor() {
            double driftRate = .51, driftTarget = .5, sweep = Math.PI, headBump, low;

            public double next(double x, int frame) {
                // ToTape6's interpolated flutter and nonlinear head-bump integrator.
                double signal = x;
                if (depth > 0) {
                    double offset = depth + depth * driftRate * driftRate * Math.sin(sweep);
                    signal = mix(x, line.read(offset), clamp(depth / 3, 0, 1));
                    driftRate = driftRate * (1 - flutterTrim) + driftTarget * flutterTrim;
                    sweep += driftRate * flutterTrim;
                    if (sweep >= TAU) {
                        sweep -= Math.PI;
                        driftTarget = .24 + noise.nextDouble() * .74;
                    }
                }
                line.push(x);
                low = mix(low, signal, clamp(roll, 0, 1));
                headBump += signal * .05;
                headBump -= headBump * headBump * headBump * headBumpFreq;
                headBump = Math.sin(headBump);
                double highs = signal - low;
                double saturated = Math.tanh((signal - highs * wear * .27) * p[0] + p[2]) - bias;
                return tone.next(saturated + bump.next(headBump, frame) * (.16 + .42 * wear), frame);
            }
        };
    }
}
