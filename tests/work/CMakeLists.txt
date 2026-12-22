find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(Python3_Interpreter_FOUND)
  find_package(Git QUIET)
  if(GIT_FOUND)
    add_test(
      NAME work.evidence
      COMMAND "${Python3_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/scripts/release/test_evidence.py")
  endif()
  # The monthly count against a fake gh (M-31); no network.
  add_test(
    NAME work.counts
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/scripts/release/test_counts.py")
  add_test(
    NAME work.brief
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_brief.py"
      "${CMAKE_SOURCE_DIR}/scripts/work/brief.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/data" "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.index
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_index.py"
      "${CMAKE_SOURCE_DIR}/scripts/work/index.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/data/index" "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.release-ready
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_release_ready.py")
  add_test(
    NAME work.links
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_links.py"
      "${CMAKE_SOURCE_DIR}/scripts/work/links.py" "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.ready
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_ready.py"
      "${CMAKE_SOURCE_DIR}/scripts/check/ready.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/data/ready" "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.guarantees
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_guarantees.py"
      "${CMAKE_SOURCE_DIR}/scripts/check/guarantees.py"
      "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.start
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_start.py"
      "${CMAKE_SOURCE_DIR}/scripts/check/start.py"
      "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.decisions
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_decisions.py"
      "${CMAKE_SOURCE_DIR}/scripts/check/decisions.py"
      "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.split_decisions
    COMMAND
      "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/test_split_decisions.py"
      "${CMAKE_SOURCE_DIR}/scripts/docs/split_decisions.py"
      "${CMAKE_CURRENT_BINARY_DIR}")
  add_test(
    NAME work.move_done
    COMMAND
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_move_done.py"
      "${CMAKE_SOURCE_DIR}/scripts/docs/move_done.py"
      "${CMAKE_CURRENT_BINARY_DIR}")
else()
  message(STATUS "work.brief skipped: Python 3 interpreter unavailable")
endif()
