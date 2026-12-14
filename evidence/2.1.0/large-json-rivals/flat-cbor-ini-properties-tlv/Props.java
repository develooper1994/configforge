import java.lang.management.ManagementFactory;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Properties;
import java.util.TreeMap;
import java.io.StringReader;
public class Props {
    static volatile long witness;
    static TreeMap<String,String> parse(String data) throws Exception {
        var p = new Properties();
        try(var r = new StringReader(data)) { p.load(r); }
        TreeMap<String,String> result = new TreeMap<>();
        for(var key:p.stringPropertyNames())result.put(key,"s"+p.getProperty(key));
        return result;
    }
    public static void main(String[] argv) throws Exception {
        var data = Files.readString(Path.of(argv[0]),StandardCharsets.UTF_8);
        if(argv[1].equals("exact")){
            for(var entry:parse(data).entrySet()){
                byte[] k=entry.getKey().getBytes(StandardCharsets.UTF_8);
                byte[] v=entry.getValue().getBytes(StandardCharsets.UTF_8);
                System.out.print(k.length+":"+entry.getKey()+v.length+":"+entry.getValue()+"\n");
            }
            return;
        }
        int runs=Integer.parseInt(argv[1]);
        for(int i=0;i<55;i++)witness+=parse(data).size();
        long c=ManagementFactory.getThreadMXBean().getCurrentThreadCpuTime(),t=System.nanoTime(),n=0;
        for(int i=0;i<runs;i++)for(var e:parse(data).entrySet())
            n+=e.getKey().length()+e.getValue().length();
        long elapsed=System.nanoTime()-t,mainThread=ManagementFactory.getThreadMXBean().getCurrentThreadCpuTime()-c;
        System.out.printf(java.util.Locale.ROOT,"%.1f %.1f %d\n",(double)mainThread/runs,(double)elapsed/runs,n);
    }
}
