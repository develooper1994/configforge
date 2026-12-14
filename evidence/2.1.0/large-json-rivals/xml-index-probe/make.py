import json,pathlib,shlex,shutil,subprocess
root=pathlib.Path.cwd()
out=root/'report'
build=root/'b'
e=next(x for x in json.loads((build/'compile_commands.json').read_text()) if x['file'].endswith('/xml.c') and '/configforge_serialize.dir/' in x['command'])
p=pathlib.Path(e['file'])
s=p.read_text()
def patch(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
patch('static long xml_find(const xml_scan* s, const char* name, size_t n) {','static long xml_find(const xml_scan* s, const char* name, size_t n, xml_slot** slot) {')
patch('        const xml_slot* x = xml_slot_of(s, name, n, s->level[s->depth].element + 1);','        xml_slot* x = xml_slot_of(s, name, n, s->level[s->depth].element + 1);\n        *slot = x;')
patch('unsigned long element) {\n    xml_name* e;', 'unsigned long element, xml_slot* found_slot) {\n    xml_name* e;')
patch('    if (!s->noindex) {\n        if (xml_index_room(s)) {\n            xml_slot_put(s, s->ntable - 1, s->depth);\n        } else {\n            s->noindex = CF_TRUE;\n        }\n    }','''    if (!s->noindex) {
        if (s->ntable <= s->capindex / 2) {
            if (found_slot != NULL) {
                found_slot->entry = s->ntable - 1;
                found_slot->owner = s->level[s->depth].element + 1;
                found_slot->depth = s->depth;
            } else {
                xml_slot_put(s, s->ntable - 1, s->depth);
            }
        } else if (!xml_index_room(s)) {
            s->noindex = CF_TRUE;
        }
        /* Growth re-inserts this entry along with the older live ones. */
    }''')
patch('        long       found;','        long       found;\n        xml_slot*  found_slot = NULL;')
patch('found = xml_find(s, name, n);','found = xml_find(s, name, n, &found_slot);')
patch('xml_remember(s, name, n, CF_FALSE, me)','xml_remember(s, name, n, CF_FALSE, me, found_slot)')
patch('xml_remember(s, attrs[i], strlen(attrs[i]), CF_TRUE, me)','xml_remember(s, attrs[i], strlen(attrs[i]), CF_TRUE, me, NULL)')
src=out/'xml-probe.c';src.write_text(s)
cmd=shlex.split(e['command'])
obj=out/'xml.c.o'
cmd[cmd.index('-o')+1]=str(obj);cmd[cmd.index('-c')+1]=str(src)
subprocess.run(cmd,cwd=e['directory'],check=True)
archive=build/'libconfigforge_serialize.a'
candidate=out/'libprobe.a';shutil.copyfile(archive,candidate)
subprocess.run(['ar','r',candidate,obj],check=True)
assert subprocess.check_output(['ar','t',candidate])==subprocess.check_output(['ar','t',archive])
opts=[x for x in cmd if x.startswith(('-D','-I'))]
for k,lib in [('base',archive),('probe',candidate)]:
 subprocess.run(['c++','-O3','-DNDEBUG','-std=c++17',*opts,out/'events.cpp',lib,'-lexpat','-lm','-o',out/k],check=True)
