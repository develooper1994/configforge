# Q-9: the files that a pattern matches as one table, with a column `file`.
#
# Run with -DQUERY=<configforge-query> -DWORK=<a directory of its own> and
# -DYAML, -DTOML, -DJSON as built.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/h/d.yaml")

# run(<exit> <stdout> <stderr regex> <arg>...); a line ends in "\n" anywhere.
function(run expected want_out want_err)
  execute_process(
    COMMAND "${QUERY}" ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(REPLACE "\r\n" "\n" out "${out}")
  if(NOT "${rc}" STREQUAL "${expected}"
     OR NOT "${out}" STREQUAL "${want_out}"
     OR NOT "${err}" MATCHES "${want_err}")
    message(FATAL_ERROR "${ARGN}\nexpected exit ${expected}, '${want_err}' and\n"
                        "${want_out}\ngot ${rc}\n${out}${err}")
  endif()
endfunction()

if(NOT YAML)
  return()
endif()
file(WRITE "${WORK}/h/b.yaml" "s:\n  - {n: web, port: 80}\n  - {n: db, port: 5432}\n")
file(WRITE "${WORK}/h/a.yaml" "s:\n  - {n: web, port: 81, tls: true}\n")
file(WRITE "${WORK}/h/C.yaml" "s:\n  - {n: web, port: null}\n")
file(WRITE "${WORK}/h/empty.yaml" "s: []\n")
file(WRITE "${WORK}/h/.hidden.yaml" "s:\n  - {n: no}\n")
file(WRITE "${WORK}/h/note.txt" "no document\n")
file(WRITE "${WORK}/h/é1.yml" "s:\n  - {n: e}\n")

# By the bytes of the names; the union of the columns; a file without a row; a
# directory, a hidden file and another ending are not there.
run(0
    "file,n,port,tls\nh/C.yaml,web,,\nh/a.yaml,web,81,1\nh/b.yaml,web,80,\nh/b.yaml,db,5432,\n"
    "^$" "SELECT * FROM t" --source "t=h/*.yaml#s" --format csv)
run(0 "file\nh/b.yaml\n" "^$" "SELECT file FROM t WHERE n = 'db'" --source
    "t=h/*.yaml#s" --format csv)
# The question it is for: where the files differ.
run(0 "n,least,most\nweb,80,81\n" "^$"
    "SELECT n, min(port) AS least, max(port) AS most FROM t GROUP BY n HAVING min(port) <> max(port)"
    --source "t=h/*.yaml#s" --format csv)
# '?' is one character, however many bytes.
run(0 "file,n\nh/é1.yml,e\n" "^$" "SELECT * FROM t" --source "t=h/??.yml#s"
    --format csv)
run(0 "file,path\nh/a.yaml,\nh/a.yaml,s\n" "^$"
    "SELECT file, path FROM t WHERE type IN ('table', 'array') AND path NOT LIKE 's_%'"
    --source "t=h/a*.yaml" --format csv)
# The manifest names the files.
execute_process(
  COMMAND "${QUERY}" "SELECT n FROM t" --source "t=h/?.yaml#s" --emit-sql standard
  WORKING_DIRECTORY "${WORK}" OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT out MATCHES
   "\"locator\": \"h/\\?.yaml\".*\"files\": .\"h/C.yaml\", \"h/a.yaml\", \"h/b.yaml\".}")
  message(FATAL_ERROR "manifest: ${out}${err}")
endif()

# Refused.
run(2 "" "no file matches 'h/\\*.json'" "SELECT * FROM t" --source "t=h/*.json")
run(2 "" "not a directory's" "SELECT * FROM t" --source "t=*/a.yaml")
run(2 "" "begins with a dot" "SELECT * FROM t" --source "t=h/.h*.yaml")
run(2 "" "needs a name" "SELECT 1 FROM t" --source "h/*.yaml")
run(2 "" "nodir" "SELECT * FROM t" --source "t=nodir/*.yaml")
run(2 "" "no reader in this build reads 'h/note.txt'" "SELECT * FROM t" --source
    "t=h/n*")
run(2 "" "in one file" "UPDATE t SET port = 1" --source "t=h/*.yaml#s")
file(WRITE "${WORK}/h/x1.yaml" "s:\n  - {File: 1}\n")
run(2 "" "h/x1.yaml: 's\\[0\\].File' has the name of the column" "SELECT * FROM t"
    --source "t=h/x*.yaml#s")
file(WRITE "${WORK}/h/x1.yaml" "s:\n  - {n: 1}\n")
file(WRITE "${WORK}/h/x2.yaml" "s:\n  - {n: x}\n")
run(2 "" "h/x2.yaml: 's\\[0\\].n' is string where 'n' is int" "SELECT * FROM t"
    --source "t=h/x*.yaml#s")
file(WRITE "${WORK}/h/x2.yaml" "r: 1\n")
run(2 "" "h/x2.yaml: '#s' names no table" "SELECT * FROM t" --source
    "t=h/x*.yaml#s")
file(WRITE "${WORK}/h/x2.yaml" "s: [\n")
run(2 "" "h/x2.yaml" "SELECT * FROM t" --source "t=h/x*.yaml#s")
# The bytes are the source's, all files together: 11 and 11 (no line end,
# which Windows would write as two).
file(WRITE "${WORK}/h/x1.yaml" "s: [{n: 1}]")
file(WRITE "${WORK}/h/x2.yaml" "s: [{n: 2}]")
run(0 "n\n1\n2\n" "^$" "SELECT n FROM t" --source "t=h/x*.yaml#s" --format csv
    --max-input-bytes 22)
run(2 "" "h/x2.yaml: 11 bytes, over the limit" "SELECT n FROM t" --source
    "t=h/x*.yaml#s" --max-input-bytes 21)
# A file of that very name is the file, where a name may have the character.
if(NOT WIN32)
  file(WRITE "${WORK}/h/x*.yaml" "s:\n  - {n: 7}\n")
  run(0 "n\n7\n" "^$" "SELECT * FROM t" --source "t=h/x*.yaml#s" --format csv)
endif()
if(TOML AND JSON)
  file(WRITE "${WORK}/m1.json" "{\"s\": {\"a\": {\"v\": 1}}}\n")
  file(WRITE "${WORK}/m2.toml" "[s.a]\nv = 2\n")
  run(0 "file,v\nm1.json,1\nm2.toml,2\n" "^$" "SELECT * FROM t" --source "t=m?.*#s"
      --format csv)
endif()
