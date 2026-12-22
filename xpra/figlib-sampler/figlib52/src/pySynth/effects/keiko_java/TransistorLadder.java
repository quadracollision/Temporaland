/* Ported from Audio Library for Teensy, Ladder Filter
 * Copyright (c) 2021, Richard van Hoesel
 * Copyright (c) 2024, Infrasonic Audio LLC
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice, development funding notice, and this permission
 * notice shall be included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

//-----------------------------------------------------------
// Huovilainen New Moog (HNM) model as per CMJ jun 2006
// Richard van Hoesel, v. 1.03, Feb. 14 2021
// v1.7 (Infrasonic/Daisy) add configurable filter mode
// v1.6 (Infrasonic/Daisy) removes polyphase FIR, uses 4x linear
//      oversampling for performance reasons
// v1.5 adds polyphase FIR or Linear interpolation
// v1.4 FC extended to 18.7kHz, max res to 1.8, 4x oversampling,
//      and a minor Q-tuning adjustment
// v.1.03 adds oversampling, extended resonance,
// and exposes parameters input_drive and passband_gain
// v.1.02 now includes both cutoff and resonance "CV" modulation inputs
// please retain this header if you use this code.
//-----------------------------------------------------------

package dev.keiko;

import static dev.keiko.Synth.*;

// Java port of the 24 dB low-pass path. The Keiko rack owns drive and resonance parameters.
final class TransistorLadder {
    private static final int OVERSAMPLING = 4;
    private static final double PASSBAND_GAIN = .26;
    private final double[] stageIn = new double[4], stageOut = new double[4];
    private final int rate;
    private double alpha, qAdjust, drive, resonance, oldInput;

    TransistorLadder(int rate) { this.rate = rate; }

    void tune(double hz, double resonance, double drive) {
        double wc = clamp(hz, 5, rate * .425) * TAU / (rate * OVERSAMPLING);
        double w2 = wc * wc;
        alpha = .9892 * wc - .4324 * w2 + .1381 * wc * w2 - .0202 * w2 * w2;
        qAdjust = 1.006 + .0536 * wc - .095 * w2 - .05 * w2 * w2;
        this.resonance = 4 * resonance;
        this.drive = drive <= 1 ? drive : 1 + (Math.min(4, drive) - 1) * (1 - PASSBAND_GAIN);
    }

    double next(double sample) {
        double input = sample * drive, sum = 0;
        for (int i = 0; i < OVERSAMPLING; i++) {
            double interpolated = mix(oldInput, input, (i + 1) / (double) OVERSAMPLING);
            double value = fastTanh(interpolated - (stageOut[3] - PASSBAND_GAIN * interpolated) * resonance * qAdjust);
            for (int j = 0; j < stageOut.length; j++) {
                double filtered = value * .76923077 + stageIn[j] * .23076923 - stageOut[j];
                filtered = filtered * alpha + stageOut[j];
                stageOut[j] = filtered;
                stageIn[j] = value;
                value = filtered;
            }
            sum += value / OVERSAMPLING;
        }
        oldInput = input;
        return sum;
    }

    private static double fastTanh(double x) {
        if (x > 3) return 1;
        if (x < -3) return -1;
        double x2 = x * x;
        return x * (27 + x2) / (27 + 9 * x2);
    }
}
