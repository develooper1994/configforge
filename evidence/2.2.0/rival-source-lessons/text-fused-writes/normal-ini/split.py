from pathlib import Path
import sys
d=Path(sys.argv[1])
ini=d/'lib/serialize/src/ini.c'
s=ini.read_text()
at=s.index('#if CF_WITH_EMIT')
decoder=s[:at].replace('#include "configforge/cf_serialize.h"','#include "ini_internal.h"',1)
decoder=decoder.replace('static cf_bool ini_decode(', 'cf_bool cfi_ini_decode(',1)
ini.write_text(decoder.rstrip()+'\n\n#endif /* CF_WITH_INI */\n')
writer=s[at:].replace('                               ini_decode,','                               cfi_ini_decode,')
head='''/* INI encoder and codec descriptor. Internal to the serialization component. */
#include "ini_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_INI

'''
(ini.parent/'ini_writer.c').write_text(head+writer)
(ini.parent/'ini_internal.h').write_text('''#ifndef CF_INI_INTERNAL_H
#define CF_INI_INTERNAL_H

#include "configforge/cf_serialize.h"

cf_bool cfi_ini_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err);

#endif /* CF_INI_INTERNAL_H */
''')
p=d/'lib/serialize/CMakeLists.txt'
t=p.read_text()
assert '  INI:ini\n' in t
p.write_text(t.replace('  INI:ini\n','  INI:ini\n  INI:ini_writer\n',1))
p=d/'scripts/generate/amalgamate.py'
t=p.read_text()
assert '"serialize/src/ini.c",' in t and '"serialize/src/detect_orders.h"]' in t
t=t.replace('file_prim|detect_orders)', 'file_prim|detect_orders|ini_internal)', 1)
p.write_text(t.replace('"serialize/src/ini.c",','"serialize/src/ini.c",\n    "serialize/src/ini_writer.c",',1).replace('"serialize/src/detect_orders.h"]','"serialize/src/detect_orders.h", "serialize/src/ini_internal.h"]',1))
p=d/'scripts/generate/helpers.txt'
t=p.read_text()
p.write_text(t.replace('lib/serialize/src/ini.c | ini_decode |','lib/serialize/src/ini.c | cfi_ini_decode |'))
