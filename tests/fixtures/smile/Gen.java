// Gen.java - the documents of test_smile.c, written by Jackson's own SmileFactory
// (jackson-dataformat-smile 2.17.2). Not part of the build: the bytes are committed.
//
//   javac -cp jackson-core.jar:jackson-dataformat-smile.jar Gen.java
//   java -cp .:jackson-core.jar:jackson-dataformat-smile.jar Gen \
//       > ../../../lib/config/tests/smile_docs.h
//
// and many.smile, whose tables fill and are emptied, beside it.

import com.fasterxml.jackson.core.JsonGenerator;
import com.fasterxml.jackson.dataformat.smile.SmileFactory;
import com.fasterxml.jackson.dataformat.smile.SmileGenerator;
import java.io.ByteArrayOutputStream;
import java.math.BigDecimal;
import java.math.BigInteger;
import java.nio.file.Files;
import java.nio.file.Path;

public class Gen {
    interface Body { void to(JsonGenerator g) throws Exception; }

    static void doc(String name, boolean names, boolean values, boolean end, Body b)
            throws Exception {
        SmileFactory f = new SmileFactory();
        f.configure(SmileGenerator.Feature.CHECK_SHARED_NAMES, names);
        f.configure(SmileGenerator.Feature.CHECK_SHARED_STRING_VALUES, values);
        f.configure(SmileGenerator.Feature.WRITE_END_MARKER, end);
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try (JsonGenerator g = f.createGenerator(out)) {
            g.writeStartObject();
            b.to(g);
            g.writeEndObject();
        }
        byte[] d = out.toByteArray();
        if (d.length > 4096) {
            Files.write(Path.of(name + ".smile"), d);
            return;
        }
        StringBuilder t = new StringBuilder("\nstatic const unsigned char " + name + "[] = {");
        for (int i = 0; i < d.length; i++) {
            t.append(i % 14 == 0 ? "\n    " : " ");
            t.append(String.format("0x%02X,", d[i] & 0xFF));
        }
        System.out.print(t + "};\n");
    }

    public static void main(String[] a) throws Exception {
        System.out.print("/*\n * smile_docs.h - documents written by Jackson's SmileFactory: made by\n"
                + " * tests/fixtures/smile/Gen.java, for test_smile.c. C89.\n */\n");
        final String x = "0123456789abcdef";
        doc("sm_scalars", true, false, false, g -> {
            g.writeNullField("null");
            g.writeBooleanField("true", true);
            g.writeBooleanField("false", false);
            g.writeStringField("empty", "");
            g.writeFieldName("ints");
            g.writeStartArray();
            for (long v : new long[] {0, -1, 15, -16, 16, -17, 63, 64, 8191, 8192, -8193,
                    2147483647L, -2147483648L}) g.writeNumber((int) v);
            for (long v : new long[] {2147483648L, -2147483649L, 1L << 40, Long.MAX_VALUE,
                    Long.MIN_VALUE}) g.writeNumber(v);
            g.writeEndArray();
            g.writeNumberField("float", 29.9510f);
            g.writeNumberField("double", -29.9510);
            g.writeNumberField("inf", Double.POSITIVE_INFINITY);
            g.writeNumberField("nan", Float.NaN);
        });
        doc("sm_texts", true, false, true, g -> {
            for (int n : new int[] {1, 32, 33, 64, 65, 200}) {
                g.writeStringField("a" + n, (x.repeat(13)).substring(0, n));
            }
            g.writeStringField("u2", "\u00e9");
            g.writeStringField("u33", "\u00e9" + x.repeat(2).substring(0, 31));
            g.writeStringField("u34", "\u00e9" + x.repeat(2));
            g.writeStringField("u65", "\u00e9" + (x.repeat(4)).substring(0, 63));
            g.writeStringField("u66", "\u00e9" + x.repeat(4));
        });
        doc("sm_keys", true, false, false, g -> {
            int i = 0;
            for (int n : new int[] {1, 55, 56, 57, 64, 65}) {
                g.writeNumberField((x.repeat(5)).substring(0, n), i++);
            }
            g.writeNumberField("last", i++);
        });
        // Names that a configuration refuses, for the reader alone.
        doc("sm_unicode_keys", true, false, false, g -> {
            for (int r = 0; r < 2; r++) {
                g.writeFieldName("r" + r);
                g.writeStartObject();
                g.writeNumberField("", 4);
                g.writeNumberField("\u00e9", 1);
                g.writeNumberField("\u00e9" + x.repeat(4).substring(0, 55), 2);
                g.writeNumberField("\u00e9" + x.repeat(4).substring(0, 56), 3);
                g.writeEndObject();
            }
        });
        doc("sm_shared_names", true, false, false, g -> {
            g.writeFieldName("servers");
            g.writeStartArray();
            for (int i = 0; i < 4; i++) {
                g.writeStartObject();
                g.writeStringField("host", "h" + i);
                g.writeNumberField("port", 80 + i);
                g.writeNumberField(x.repeat(5), i);
                g.writeNumberField("after", i);
                g.writeEndObject();
            }
            g.writeEndArray();
        });
        doc("sm_shared_texts", true, true, false, g -> {
            g.writeFieldName("a");
            g.writeStartArray();
            for (int i = 0; i < 80; i++) g.writeString("t" + (i % 40));
            g.writeString(x.repeat(4));
            g.writeString(x.repeat(4));
            g.writeString(x.repeat(5));
            g.writeString("after");
            g.writeString("after");
            g.writeEndArray();
        });
        doc("many", true, true, false, g -> {
            for (int r = 0; r < 2; r++) {
                g.writeFieldName("r" + r);
                g.writeStartObject();
                for (int i = 0; i < 1030; i++) g.writeStringField("k" + i, "v" + i);
                g.writeEndObject();
            }
            g.writeFieldName("again");
            g.writeStartObject();
            for (int i = 1000; i < 1030; i++) g.writeStringField("k" + i, "v" + i);
            g.writeEndObject();
        });
        doc("sm_none_shared", false, false, false, g -> {
            for (int i = 0; i < 2; i++) {
                g.writeFieldName("t" + i);
                g.writeStartObject();
                g.writeStringField("k", "v");
                g.writeEndObject();
            }
        });
        doc("sm_big_integer", true, false, false,
                g -> g.writeNumberField("n", BigInteger.ONE.shiftLeft(80)));
        doc("sm_big_decimal", true, false, false,
                g -> g.writeNumberField("n", new BigDecimal("1.25")));
        doc("sm_bytes", true, false, false,
                g -> g.writeBinaryField("n", new byte[] {1, 2, 3}));
    }
}
