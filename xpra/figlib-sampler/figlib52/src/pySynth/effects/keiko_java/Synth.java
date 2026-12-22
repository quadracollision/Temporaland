package dev.keiko;

/** Shared Keiko DSP utilities for the headless effect runner. */
final class Synth {
    static final double TAU = 2 * Math.PI;
    private static final float[] SIN = new float[16385];

    static {
        for (int i = 0; i < SIN.length; i++) SIN[i] = (float) Math.sin(TAU * i / (SIN.length - 1));
    }

    static double sin(double cycles) {
        double index = wrap(cycles) * (SIN.length - 1);
        int whole = (int) index;
        return mix(SIN[whole], SIN[whole + 1], index - whole);
    }
    static double cos(double cycles) { return sin(cycles + .25); }
    static double wrap(double x) { return x - Math.floor(x); }
    static double mix(double a, double b, double t) { return a + (b - a) * t; }
    static double clamp(double value, double min, double max) { return Math.max(min, Math.min(max, value)); }
    static double db(double value) { return Math.pow(10, value / 20); }
    static double semis(double value) { return Math.pow(2, value / 12); }
    static double fold(double value) { return 1 - 4 * Math.abs(wrap((value + 1) * .25) - .5); }

    static double triangle(double x, double step) {
        if (step > .1) return -.81 * cos(x);
        double total = 0;
        for (int h = 1; h <= 13; h += 2) total -= cos(x * h) * nyquist(step * h) / (h * h);
        return total * .810569469;
    }

    static double nyquist(double step) { return clamp((.49 - step) * 12, 0, 1); }

    static void checkCancelled() {
        if (Thread.currentThread().isInterrupted()) throw new java.util.concurrent.CancellationException();
    }

}
