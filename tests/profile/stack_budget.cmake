# Exercise the portable .su reader without relying on a particular compiler
# or removing a real library.
cmake_minimum_required(VERSION 3.10)

file(MAKE_DIRECTORY "${WORK}")
set(src "${WORK}/frame.c")
set(usage "${WORK}/frame.su")
file(WRITE "${src}"
     "#if CF_WITH_JSON\nint sample(void) { return 0; }\n#endif\n")
file(WRITE "${usage}" "${src}:2:1:sample\t128\tstatic\n")
set(lib "${WORK}/fixture-library")
file(WRITE "${lib}" "fixture, not a linked artifact\n")

foreach(budget 128 127)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DOBJDIR=${WORK}" "-DBUDGET=${budget}"
            "-DLIB=${lib}" -P "${SRC}/scripts/check/stack.cmake"
    RESULT_VARIABLE rc
    ERROR_VARIABLE log)
  if(budget EQUAL 128)
    if(NOT rc STREQUAL "0" OR NOT EXISTS "${lib}"
       OR NOT log MATCHES "largest frame 128 bytes")
      set(failure "An exactly fitting frame must keep the library")
      break()
    endif()
  elseif(rc STREQUAL "0" OR EXISTS "${lib}"
         OR NOT log MATCHES "128 bytes  sample.*CF_WITH_JSON=OFF")
    set(failure "An oversized frame must name its feature and remove the library")
    break()
  endif()
endforeach()

file(REMOVE "${src}" "${usage}" "${lib}")
if(DEFINED failure)
  message(FATAL_ERROR "${failure}:\n${log}")
endif()
