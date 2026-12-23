from pathlib import Path
import sys
d=Path(sys.argv[1])
a=d.name
ini=d/'lib/serialize/src/ini.c'
s=ini.read_text()
name='static void ini_name_eq('
x=s.index(name)
y=s.index('\nstatic cf_bool ini_enc_scalar(',x)
if a=='noinline':
 s=s.replace(name,'static __attribute__((noinline,noclone)) void ini_name_eq(',1)
elif a=='split':
 helper=s[x:y].replace('static void ini_name_eq(','void probe_ini_name_eq(',1)
 proto='void probe_ini_name_eq(cf_sink*, const char*, size_t, cf_bool);\n'
 s=s[:x]+proto+s[y:]
 s=s.replace('        ini_name_eq(e->out,','        probe_ini_name_eq(e->out,')
 (ini.parent/'probe_ini_name_eq.c').write_text('#include <configforge/cf_serialize.h>\n#include <string.h>\n'+proto+helper)
 cmake=d/'CMakeLists.txt'
 z=cmake.read_text()
 z+='\n# Experimental separate writer helper, not a product dependency.\ntarget_sources(configforge_serialize PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/lib/serialize/src/probe_ini_name_eq.c")\n'
 cmake.write_text(z)
elif a=='layout':
 s=s.replace('static cf_bool ini_decode(', 'static __attribute__((aligned(64))) cf_bool ini_decode(',1)
ini.write_text(s)
