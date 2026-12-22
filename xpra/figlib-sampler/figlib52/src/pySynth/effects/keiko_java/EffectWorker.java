package dev.keiko;

import java.io.*;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** A stateless buffer processor. One headless process serves successive FigLib calls. */
public final class EffectWorker {
    private static final int MAX_FRAMES = 6_000_000;

    public static void main(String[] args) throws IOException {
        if (args.length == 1 && args[0].equals("--catalog")) {
            printCatalog();
            return;
        }
        DataInputStream in = new DataInputStream(new BufferedInputStream(System.in));
        DataOutputStream out = new DataOutputStream(new BufferedOutputStream(System.out));
        while (true) {
            String key;
            try {
                key = in.readUTF();
            } catch (EOFException finished) {
                return;
            }
            int rate = in.readInt(), frames = in.readInt(), channels = in.readInt();
            int count = in.readInt();
            double blend = in.readDouble();
            if (rate < 8000 || rate > 192000 || frames < 1 || frames > MAX_FRAMES ||
                    channels < 1 || channels > 2 || count < 0 || count > 32) {
                error(out, "Invalid effect buffer");
                return;
            }
            double[] params = new double[count];
            for (int i = 0; i < count; i++) params[i] = in.readDouble();
            int bytes = frames * channels * Float.BYTES;
            byte[] payload = in.readNBytes(bytes);
            if (payload.length != bytes) return;
            try {
                Patch.Fx type = Patch.Fx.valueOf(key);
                if (type == Patch.Fx.PURE_DATA || count != type.params.length)
                    throw new IllegalArgumentException("Unsupported effect or parameter count");
                Patch.Effect effect = new Patch.Effect(type);
                effect.params = params;
                effect.mix = blend;
                ByteBuffer pcm = ByteBuffer.wrap(payload).order(ByteOrder.LITTLE_ENDIAN);
                float[] left = new float[frames], right = new float[frames];
                for (int i = 0; i < frames; i++) {
                    left[i] = pcm.getFloat();
                    right[i] = channels == 2 ? pcm.getFloat() : left[i];
                }
                Effects.process(left, right, rate, effect);
                pcm.rewind();
                for (int i = 0; i < frames; i++) {
                    pcm.putFloat(left[i]);
                    if (channels == 2) pcm.putFloat(right[i]);
                }
                out.writeByte(0);
                out.writeInt(bytes);
                out.write(payload);
                out.flush();
            } catch (RuntimeException | AssertionError failure) {
                error(out, failure.toString());
            }
        }
    }

    private static void error(DataOutputStream out, String message) throws IOException {
        byte[] data = message.getBytes(StandardCharsets.UTF_8);
        out.writeByte(1);
        out.writeInt(data.length);
        out.write(data);
        out.flush();
    }

    private static void printCatalog() {
        PrintWriter out = new PrintWriter(new OutputStreamWriter(System.out, StandardCharsets.UTF_8));
        for (Patch.Fx fx : Patch.Fx.values()) {
            Patch.Effect effect = new Patch.Effect(fx);
            out.printf("%s\t%s\t%s%n", fx.name(), fx.label, effect.mix);
            for (Patch.Param p : fx.params) {
                out.printf("\t%s\t%s\t%s\t%s\t%s\t%s\t%s%n", p.label, p.unit, p.min, p.max,
                        p.initial, p.whole, p.log);
            }
        }
        out.flush();
    }
}
