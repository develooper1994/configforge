# CF_SOURCES (D-343): one list decides every source beside files, brings in what
# a source needs, and an option given by hand may not contradict it. Configured
# only: matrix.without_<source> builds.
cmake_minimum_required(VERSION 3.10)

function(listed name says)
  set(dir "${WORK}/${name}")
  file(REMOVE_RECURSE "${dir}")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" -S "${SRC}" -B "${dir}" -DCF_BUILD_TESTING=OFF
      -DCF_BUILD_EXAMPLES=OFF -DCF_BUILD_TOOLS=OFF -DCF_ENABLE_GATES=OFF ${ARGN}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE text
    ERROR_VARIABLE text)
  string(REGEX REPLACE "[ \n]+" " " text "${text}")
  if(says MATCHES "^-- " AND NOT result EQUAL 0)
    message(FATAL_ERROR "sources: ${name} does not configure: ${text}")
  elseif(NOT says MATCHES "^-- " AND result EQUAL 0)
    message(FATAL_ERROR "sources: ${name} is not refused")
  endif()
  string(FIND "${text}" "${says}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "sources: ${name}: without '${says}': ${text}")
  endif()
endfunction()

set(own "env cli dir dotenv secrets registry search image")
listed(default "-- sources: file ${own} --")
listed(all "-- sources: file ${own} --" -DCF_SOURCES=all)
listed(none "-- sources: file --" -DCF_SOURCES=none)
listed(two "-- sources: file env cli --" -DCF_SOURCES=cli,Env)
listed(needs "-- sources: file dir secrets --" -DCF_SOURCES=secrets)
listed(unknown "CF_SOURCES: 'enviroment' is no source. They are: env cli"
       -DCF_SOURCES=enviroment)
listed(alone "'none' stands alone" -DCF_SOURCES=none,env)
listed(against "CF_WITH_CLI=ON contradicts" -DCF_SOURCES=env -DCF_WITH_CLI=ON)
