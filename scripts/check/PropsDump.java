// Reads each file named on the command line with java.util.Properties
// .load(Reader) and prints what it holds, for scripts/check/conformance.py
// to compare with the library's `.properties` reader (K-1a, D-134).
//
// Run as: java scripts/check/PropsDump.java <file>...   (JEP 330, JDK 11+)
//
// For each file, in order: "== <index>" on a line of its own, then
// "REFUSED" (load threw, or the bytes are not UTF-8), or "OK" and one line
// a key, sorted by key: "<key>\t<text>", both escaped with \\, \t, \n, \r
// and \0, as conformance.py's unescape() reverses.

import java.io.ByteArrayInputStream;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Properties;
import java.util.TreeMap;

public class PropsDump {
    static String esc(String s) {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            switch (c) {
                case '\\':
                    b.append("\\\\");
                    break;
                case '\t':
                    b.append("\\t");
                    break;
                case '\n':
                    b.append("\\n");
                    break;
                case '\r':
                    b.append("\\r");
                    break;
                case 0:
                    b.append("\\0");
                    break;
                default:
                    b.append(c);
            }
        }
        return b.toString();
    }

    public static void main(String[] args) throws Exception {
        PrintStream out = new PrintStream(System.out, false, "UTF-8");
        for (int i = 0; i < args.length; i++) {
            out.print("== " + i + "\n");
            byte[] bytes = Files.readAllBytes(Paths.get(args[i]));
            Properties p = new Properties();
            try {
                // A decoder that reports, so that a bad byte is a refusal.
                StandardCharsets.UTF_8
                        .newDecoder()
                        .onMalformedInput(CodingErrorAction.REPORT)
                        .onUnmappableCharacter(CodingErrorAction.REPORT)
                        .decode(ByteBuffer.wrap(bytes));
                p.load(new InputStreamReader(new ByteArrayInputStream(bytes), StandardCharsets.UTF_8));
            } catch (CharacterCodingException | IllegalArgumentException e) {
                out.print("REFUSED\n");
                continue;
            }
            out.print("OK\n");
            TreeMap<String, String> sorted = new TreeMap<>();
            for (String k : p.stringPropertyNames()) {
                sorted.put(k, p.getProperty(k));
            }
            for (var e : sorted.entrySet()) {
                out.print(esc(e.getKey()) + "\t" + esc(e.getValue()) + "\n");
            }
        }
        out.flush();
    }
}
