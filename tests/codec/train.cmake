# `configforge codec train`: a zstd dictionary from files of one kind (Y-49).
# Twenty small files say that it works, not what a dictionary gains.
#
#   -DCODEC=<the program>  -DZSTD=ON|OFF  -DWORK=<a directory to write in>

cmake_minimum_required(VERSION 3.10)

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# train_case(<exit> <stderr regex> <arg>...): nothing goes to stdout.
function(train_case expect_rc err_re)
  execute_process(
    COMMAND ${CODEC} train ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL expect_rc
     OR NOT out STREQUAL ""
     OR NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "train ${ARGN}\nexit ${rc}, expected ${expect_rc}; no "
                        "'${err_re}' in\n${err}\nstdout:\n${out}")
  endif()
endfunction()

if(NOT ZSTD)
  train_case(2 "^codec: train needs CF_WITH_ZSTD\n$" a.toml --out d)
  return()
endif()

set(files "")
foreach(i RANGE 1 40)
  math(EXPR port "8000 + ${i} * 7")
  math(EXPR pool "${i} * 13 % 29")
  file(WRITE "${WORK}/s${i}.toml"
       "[server]\nhost = \"node${i}.example.org\"\nport = ${port}\n"
       "[database]\nurl = \"postgres://db${pool}.example.org/app\"\n"
       "pool_size = ${pool}\ntimeout_ms = ${port}0\n"
       "[log]\nlevel = \"info\"\nfile = \"/var/log/app/${i}.log\"\n")
  list(APPEND files s${i}.toml)
endforeach()
file(WRITE "${WORK}/empty.toml" "")

train_case(0 "a dictionary of [0-9]+ bytes, id [0-9]+, from 40 files with" ${files}
           empty.toml --out d1 --size 1024)
file(READ "${WORK}/d1" hex HEX)
string(LENGTH "${hex}" digits)
if(digits GREATER 2048 OR digits LESS 512)
  message(FATAL_ERROR "a dictionary of ${digits} hex digits for --size 1024")
endif()
# zstd's own mark for one, and the same bytes from the same files.
file(READ "${WORK}/d1" mark LIMIT 4 HEX)
if(NOT mark STREQUAL "37a430ec")
  message(FATAL_ERROR "no dictionary's mark: ${mark}")
endif()
train_case(0 "with it and" --size 1024 --out d2 ${files})
file(SHA256 "${WORK}/d1" one)
file(SHA256 "${WORK}/d2" two)
if(NOT one STREQUAL two)
  message(FATAL_ERROR "two runs over the same files made two dictionaries")
endif()

# Too little to learn from: said, and nothing written.
train_case(1 "1 files with [0-9]+ bytes are too few.*Nothing is written" s1.toml --out
           none)
train_case(1 "0 files with 0 bytes" empty.toml --out none)
train_case(2 "^codec: train <file>" ${files})
train_case(2 "^codec: train <file>" --out none)
train_case(2 "^codec: train <file>" ${files} --out none --fast)
train_case(2 "--size takes 256 to 1048576 bytes, not '12'" ${files} --out none --size 12)
train_case(2 "not '4k'" ${files} --out none --size 4k)
train_case(2 "not '99999999999999999999999'" ${files} --out none --size
           99999999999999999999999)
train_case(2 "cannot read gone.toml" ${files} gone.toml --out none)
if(EXISTS "${WORK}/none")
  message(FATAL_ERROR "a refused run wrote a file")
endif()
file(SHA256 "${WORK}/s1.toml" before)
train_case(2 "s1.toml is one of the files and --out" ${files} --out s1.toml)
file(SHA256 "${WORK}/s1.toml" after)
if(NOT before STREQUAL after)
  message(FATAL_ERROR "a sample was written over")
endif()
