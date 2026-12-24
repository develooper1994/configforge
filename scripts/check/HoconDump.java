// What lightbend/config, HOCON's own reader, makes of documents that need no other one:
// the reference of tests/conformance/hocon_values.json (D-145).
//
// Not built or run by any check; the file it wrote is what conformance.py reads. To
// write it anew, with the classes of com.typesafe:config on the class path:
//
//   java -cp config.jar scripts/check/HoconDump.java < texts > hocon_values.json
//
// `texts` has a document a line, each a JSON string. With the argument "lines" the
// answer is one line a document: its values, "refused" or "unresolved".

import com.typesafe.config.ConfigException;
import com.typesafe.config.ConfigFactory;
import com.typesafe.config.ConfigList;
import com.typesafe.config.ConfigObject;
import com.typesafe.config.ConfigValue;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.util.Map;
import java.util.TreeMap;

public class HoconDump {
    static void text(StringBuilder out, String s) {
        out.append('"');
        for (int i = 0; i < s.length(); ++i) {
            char c = s.charAt(i);
            if (c == '"' || c == '\\') {
                out.append('\\').append(c);
            } else if (c < 0x20 || c > 0x7e) {
                out.append(String.format("\\u%04x", (int) c));
            } else {
                out.append(c);
            }
        }
        out.append('"');
    }

    static void value(StringBuilder out, ConfigValue v) {
        String between = "";
        switch (v.valueType()) {
            case OBJECT:
                out.append('{');
                for (Map.Entry<String, ConfigValue> e :
                        new TreeMap<>((ConfigObject) v).entrySet()) {
                    out.append(between);
                    text(out, e.getKey());
                    out.append(": ");
                    value(out, e.getValue());
                    between = ", ";
                }
                out.append('}');
                break;
            case LIST:
                out.append('[');
                for (ConfigValue e : (ConfigList) v) {
                    out.append(between);
                    value(out, e);
                    between = ", ";
                }
                out.append(']');
                break;
            case STRING:
                text(out, (String) v.unwrapped());
                break;
            case NULL:
                out.append("null");
                break;
            case NUMBER:
                // As it is written: a number with a point or an exponent is a real,
                // though the reader makes an integer of a whole one.
                String s = v.atKey("a").getString("a");
                if (s.matches(".*[.eE].*")) {
                    out.append(Double.parseDouble(s));
                } else {
                    out.append(v.unwrapped());
                }
                break;
            default:
                out.append(v.unwrapped());
                break;
        }
    }

    public static void main(String[] args) throws Exception {
        boolean lines = args.length > 0 && args[0].equals("lines");
        PrintStream out = new PrintStream(System.out, false, "UTF-8");
        BufferedReader in = new BufferedReader(
                new InputStreamReader(System.in, StandardCharsets.UTF_8));
        String between = "\n";
        if (!lines) {
            out.print("{\"reader\": \"com.typesafe:config, by scripts/check/HoconDump.java\","
                    + "\n \"documents\": [");
        }
        for (String line = in.readLine(); line != null; line = in.readLine()) {
            String doc = ConfigFactory.parseString("a = " + line).getString("a");
            StringBuilder b = new StringBuilder();
            try {
                value(b, ConfigFactory.parseString(doc).root());
            } catch (ConfigException.NotResolved e) {
                b = new StringBuilder("unresolved");
            } catch (ConfigException e) {
                b = new StringBuilder("refused " + e.getMessage().replace('\n', ' '));
            }
            if (lines) {
                out.println(b);
            } else if (b.charAt(0) != '{') {
                System.err.println(b + ": " + line);
                System.exit(1);
            } else {
                out.print(between + "  {\"text\": " + line + ",\n   \"values\": " + b + "}");
                between = ",\n";
            }
        }
        if (!lines) {
            out.println("\n]}");
        }
        out.flush();
    }
}
