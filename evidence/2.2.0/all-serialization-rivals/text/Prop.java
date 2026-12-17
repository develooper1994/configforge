import java.io.*; import java.nio.file.*; import java.nio.charset.*; import java.util.*;
class Prop {
 static final long prime=1099511628211L;
 static long bytes(long h,String s,boolean dump) {
   var b=s.getBytes(StandardCharsets.UTF_8);
   if(dump){System.out.print(b.length+":"); System.out.write(b,0,b.length); System.out.println();}
   h=(h^b.length)*prime; for(byte x:b)h=(h^(x&255))*prime; return h;
 }
 public static void main(String[] a) throws Exception {
   String s=Files.readString(Path.of(a[0])); int n=Integer.parseInt(a[1]); boolean dump=a.length>2;
   var clock=(com.sun.management.OperatingSystemMXBean)java.lang.management.ManagementFactory.getOperatingSystemMXBean(); long t=0,w=0,h=0;int len=0;
   for(int i=n>1?-10:0;i<n;i++) {
    if(i==0){t=clock.getProcessCpuTime();w=System.nanoTime();}
    var p=new Properties(); p.load(new StringReader(s));
    var keys=new ArrayList<>(p.stringPropertyNames()); Collections.sort(keys);
    h=0xcbf29ce484222325L;
    for(String k:keys) {h=bytes(h,k,dump);h=bytes(h,p.getProperty(k),dump);}
    len=keys.size();
   }
   t=clock.getProcessCpuTime()-t; w=System.nanoTime()-w;
   long rss=-1;
   for(String l:Files.readAllLines(Path.of("/proc/self/status")))if(l.startsWith("VmHWM:"))rss=Long.parseLong(l.trim().split("\\s+")[1]);
   if(!dump)System.out.printf("%d %016x%n",len,h);
   System.err.printf("%d %d %d%n",t,w,rss);
 }
}
