# The API reference, generated from the public headers.
#
#   cmake -P scripts/generate/apiref.cmake               writes docs/API.md
#   cmake -DOUT=<file> -P scripts/generate/apiref.cmake  or elsewhere
#
# The header comments are the API documentation (CONTRIBUTING.md says so), and
# a reference kept by hand beside them is a second copy that drifts. So
# this one is extracted: every CF_API declaration, with the comment
# written directly above it, grouped under the section banners of the
# header it is in. gate.apiref regenerates it and fails when the result
# differs from docs/API.md, so the file cannot fall behind the headers.
#
# Written in CMake for the reason the other scripts are: it runs wherever
# the build does. No Doxygen: the comments are prose, not markup, and
# should stay that way.

cmake_minimum_required(VERSION 3.10)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT DEFINED OUT)
  set(OUT "${REPO}/docs/API.md")
endif()

# The facade first, as a reader meets it; the rest by name.
file(GLOB paths "${REPO}/lib/*/include/configforge/*.h"
     "${REPO}/tools/doctor/include/configforge/*.h")
set(names "")
foreach(p ${paths})
  get_filename_component(n "${p}" NAME)
  set(path_of_${n} "${p}")
  list(APPEND names "${n}")
endforeach()
list(SORT names)
list(REMOVE_ITEM names "configforge.h")
set(names "configforge.h;${names}")

# A comment's text without its delimiters and the leading " * " or
# indentation of each line.
function(clean_comment raw out)
  string(REGEX REPLACE "^[ \t]*/\\*+[ \t]?" "" t "${raw}")
  string(REGEX REPLACE "[ \t]*\\*+/[ \t]*$" "" t "${t}")
  string(REPLACE "<NL>" "\n" t "${t}")
  if(t MATCHES "\n[ \t]*\\*")
    string(REGEX REPLACE "\n[ \t]*\\* ?" "\n" t "${t}")
  else()
    string(REPLACE "\n   " "\n" t "${t}")
  endif()
  string(STRIP "${t}" t)
  set(${out}
      "${t}"
      PARENT_SCOPE)
endfunction()

# CMake reads semicolons and brackets as list syntax, so they are put
# away before a file becomes a list of lines and put back on output.
function(restore text out)
  string(REPLACE "<SEMI>" ";" t "${text}")
  string(REPLACE "<LB>" "[" t "${t}")
  string(REPLACE "<RB>" "]" t "${t}")
  set(${out}
      "${t}"
      PARENT_SCOPE)
endfunction()

# Prose for Markdown: restored, and with "<" escaped, which a renderer
# would otherwise take for the start of a tag and hide - the comments
# say "<sensitive>" in exactly the place it matters.
function(prose text out)
  restore("${text}" t)
  string(REPLACE "<" "&lt;" t "${t}")
  set(${out}
      "${t}"
      PARENT_SCOPE)
endfunction()

# Index definitions, not calls or declarations, including platform variants.
file(
  GLOB_RECURSE implementations
  RELATIVE "${REPO}"
  "${REPO}/lib/*.c" "${REPO}/tools/doctor/*.c")
list(SORT implementations)
set(definition_pattern "(^|\n)[A-Za-z_][A-Za-z0-9_ \t*]*")
# C permits (name)(args), e.g. to define a legacy symbol without invoking a macro.
set(definition_symbol "(cfi?_[A-Za-z0-9_]+)")
string(APPEND definition_pattern
       "([ \t*]${definition_symbol}|\\(${definition_symbol}\\))[ \t]*\\([^;{}]*\\)[ \t\r\n]*\\{")
foreach(source IN LISTS implementations)
  file(READ "${REPO}/${source}" implementation)
  string(REPLACE "[" "<LB>" implementation "${implementation}")
  string(REPLACE "]" "<RB>" implementation "${implementation}")
  string(REGEX MATCHALL "${definition_pattern}" definitions "${implementation}")
  set(seen "")
  foreach(definition IN LISTS definitions)
    string(REGEX MATCH "${definition_symbol}\\)?[ \t]*\\(" match "${definition}")
    set(symbol "${CMAKE_MATCH_1}")
    if(symbol IN_LIST seen)
      continue()
    endif()
    list(APPEND seen "${symbol}")
    string(REGEX REPLACE "^\n" "" definition "${definition}")
    string(FIND "${implementation}" "${definition}" offset)
    string(SUBSTRING "${implementation}" 0 ${offset} prefix)
    string(REGEX MATCHALL "\n" preceding_lines "${prefix}")
    list(LENGTH preceding_lines line)
    math(EXPR line "${line} + 1")
    set(link "[`${symbol}` (${source})](")
    string(APPEND link "https://github.com/develooper1994/configforge/"
           "blob/main/${source}#L${line})")
    list(APPEND source_links_${symbol} "${link}")
  endforeach()
endforeach()

# Render a declaration group with its comments and implementation links.
function(
  render_group
  declarations
  comment
  internal
  since
  out)
  string(REPLACE ";" "\n" g "${declarations}")
  restore("${g}" g)
  set(rendered "```c\n${g}\n```\n\n")
  if(internal)
    string(
      APPEND
      rendered
      "Internal (`CF_INTERNAL_API`): exported for the "
      "library's own layers, Doctor and the tests, outside the 1.x "
      "promise; a program does not see it.\n\n")
  endif()
  if(NOT since STREQUAL "")
    string(
      APPEND rendered
      "Experimental since ${since}: outside the 1.x promise until the next "
      "minor release makes it promised or removes it.\n\n")
  endif()
  set(links "")
  foreach(declaration IN LISTS declarations)
    string(REGEX MATCH "(cfi?_[A-Za-z0-9_]+)[ \t]*\\(" match "${declaration}")
    set(symbol "${CMAKE_MATCH_1}")
    if(NOT source_links_${symbol})
      message(FATAL_ERROR "no implementation found for ${symbol}")
    endif()
    list(APPEND links ${source_links_${symbol}})
  endforeach()
  string(REPLACE ";" ", " links "${links}")
  string(APPEND rendered "Implementation: ${links}.\n\n")
  if(NOT comment STREQUAL "")
    prose("${comment}" gc)
    string(APPEND rendered "${gc}\n\n")
  endif()
  set(${out}
      "${rendered}"
      PARENT_SCOPE)
endfunction()

set(doc "")
string(
  APPEND
  doc
  "# API reference\n\n"
  "Generated from the public headers by `scripts/generate/apiref.cmake`, and\n"
  "checked against them by `gate.apiref`: edit the comment in the\n"
  "header, then run the script. Every function is listed with the\n"
  "comment written above it, under the section of the header it is\n"
  "in; the types are in the headers themselves. Implementation links\n"
  "open the source on `main`, with platform variants listed together.\n\n"
  "## What 1.x promises\n\n"
  "Three tiers. **Promised**: every function not marked otherwise\n"
  "below; semantic versioning holds it (D-56) - within 1.x a program\n"
  "built against an earlier release links and runs against a later\n"
  "one. **Experimental**: marked so, with the release it came in;\n"
  "exported, and outside the promise until the next minor release,\n"
  "which makes it promised or removes it (D-89). **Internal**: marked\n"
  "so; declared only where `CF_INTERNAL_API` is 1, the library's own\n"
  "build, Doctor's and the tests' (D-51, D-88); free to change in any\n"
  "release. The flags a definition takes are bits 0-15 and a source's\n"
  "bits 16 and up; an unknown bit is refused by name.\n\n"
  "A struct the caller fills and the library reads - `cf_error`,\n"
  "`cf_def`, `cf_live_options`, `cf_live_status`, `cf_log_event`,\n"
  "`cf_report_info` and Doctor's `cf_doctor_gate` - begins with\n"
  "`size`, so 1.x can append a member (D-51): start from\n"
  "`CF_ERROR_INIT`, `cf_def_init`, `CF_LIVE_OPTIONS_INIT`,\n"
  "`CF_REPORT_INFO_INIT` or `CF_DOCTOR_GATE_INIT`, or set `size` to\n"
  "`sizeof` the struct. Their members are in the headers.\n\n"
  "In C11 and later `configforge.h` also has `cf_get(cfg, key, &out)`,\n"
  "a macro typed by `out` - `int`, `long`, `long long`, `_Bool`,\n"
  "`const char*`, and `double` where `CF_WITH_REAL` is on - that calls\n"
  "the matching `cf_get_*` below; C++ has `get<T>` instead.\n\n"
  "**The serialization library**, `configforge_serialize`, is made of\n"
  "the headers `cf_port.h`, `cf_error.h`, `cf_numeric.h`, `cf_value.h`,\n"
  "`cf_alloc.h`, `cf_platform_file.h`, `cf_serialize.h` and\n"
  "`cf_serialize_version.h`, and holds their functions to the same three\n"
  "tiers; `libconfigforge` carries every one of them, so a program links\n"
  "one library or the other, never both.\n\n")

# The error codes, from the one list every other place takes them from,
# so the table cannot name a code the library does not have.
file(STRINGS "${REPO}/lib/base/include/configforge/cf_code.def" codes
     REGEX "^CF_CODE_(LAST_)?X\\(CF_")
string(
  APPEND
  doc
  "Every error carries one of these codes, stable from 1.0;\n"
  "`cf_code_name` and `cf_code_description` give the last two columns.\n\n"
  "| Code | Name | Meaning |\n"
  "| ---- | ---- | ------- |\n")
foreach(l IN LISTS codes)
  if(l MATCHES "\\((CF_[A-Z_]+), *\"([a-z]+)\", *\"([^\"]*)\"\\)")
    string(APPEND doc "| `${CMAKE_MATCH_1}` | `${CMAKE_MATCH_2}` | "
           "${CMAKE_MATCH_3} |\n")
  endif()
endforeach()
string(APPEND doc "\n")
file(STRINGS "${REPO}/lib/base/include/configforge/cf_reason.def" reasons
     REGEX "^CF_REASON_(LAST_)?X\\(CF_")
string(
  APPEND
  doc
  "Document refusals also carry a reason and, where known, a line and column.\n"
  "\n"
  "| Reason | Name | Meaning |\n| ------ | ---- | ------- |\n")
foreach(l IN LISTS reasons)
  if(l MATCHES "\\((CF_REASON_[A-Z0-9_]+), *\"([a-z0-9-]+)\", *\"([^\"]*)\"\\)")
    string(APPEND doc
           "| `${CMAKE_MATCH_1}` | `${CMAKE_MATCH_2}` | ${CMAKE_MATCH_3} |\n")
  endif()
endforeach()
string(APPEND doc "\n")
set(toc "")
set(sections "")

set(total 0)
# A declaration: CF_API, CF_DOCTOR_API or CF_EXPERIMENTAL(major, minor).
string(CONCAT decl_re "^(CF_NODISCARD[ \t]+)?(CF_(DOCTOR_)?API[ \t]|"
              "CF_EXPERIMENTAL\\([0-9]+, *[0-9]+\\)[ \t])")
foreach(h ${names})
  file(READ "${path_of_${h}}" text)
  string(REPLACE ";" "<SEMI>" text "${text}")
  string(REPLACE "[" "<LB>" text "${text}")
  string(REPLACE "]" "<RB>" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")

  set(section "")
  set(intro "")
  set(comment "")
  set(in_comment FALSE)
  set(raw "")
  set(decl "")
  set(in_decl FALSE)
  set(group "")
  set(group_comment "")
  set(group_internal FALSE)
  set(group_since "")
  set(fence_stack "")
  set(body "")
  set(count 0)

  foreach(l IN LISTS lines)
    if(in_comment)
      string(APPEND raw "<NL>${l}")
      if(l MATCHES "\\*/")
        set(in_comment FALSE)
        clean_comment("${raw}" c)
        if(raw MATCHES "^/\\* -+ \\*<NL> \\* ([^<]+)<NL>")
          # A section banner: its second line is the title.
          set(title "${CMAKE_MATCH_1}")
          string(STRIP "${title}" title)
          string(REGEX REPLACE "^-+ \\*\n[^\n]*\n?" "" c "${c}")
          string(REGEX REPLACE "\n?-+[ *]*$" "" c "${c}")
          string(STRIP "${c}" c)
          prose("${c}" c)
          string(APPEND body "\n### ${title}\n\n")
          if(NOT c STREQUAL "")
            string(APPEND body "${c}\n\n")
          endif()
          set(comment "")
        elseif(intro STREQUAL "" AND body STREQUAL "")
          prose("${c}" intro)
          set(comment "")
        else()
          set(comment "${c}")
        endif()
      endif()
      continue()
    endif()
    if(in_decl)
      string(STRIP "${l}" s)
      string(APPEND decl " ${s}")
      if(l MATCHES "<SEMI>")
        set(in_decl FALSE)
        list(APPEND group "${decl}")
      endif()
      continue()
    endif()
    if(l MATCHES "^[ \t]*/\\*")
      # A new comment ends any group the previous one introduced.
      if(group)
        render_group(
          "${group}"
          "${group_comment}"
          "${group_internal}"
          "${group_since}"
          rendered)
        string(APPEND body "${rendered}")
        set(group "")
      endif()
      set(raw "${l}")
      if(l MATCHES "\\*/")
        clean_comment("${raw}" c)
        set(comment "${c}")
      else()
        set(in_comment TRUE)
      endif()
      continue()
    endif()
    if(l MATCHES "${decl_re}")
      # The release an experimental declaration came in, or nothing.
      set(here_since "")
      if(l MATCHES "CF_EXPERIMENTAL\\(([0-9]+), *([0-9]+)\\)")
        set(here_since "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}")
      endif()
      # Inside the fence or not, as the open conditionals say now; a group
      # does not straddle the fence's edge.
      set(here_internal FALSE)
      if("internal" IN_LIST fence_stack)
        set(here_internal TRUE)
      endif()
      if(group AND (NOT here_internal STREQUAL group_internal
                    OR NOT here_since STREQUAL group_since))
        render_group(
          "${group}"
          "${group_comment}"
          "${group_internal}"
          "${group_since}"
          rendered)
        string(APPEND body "${rendered}")
        set(group "")
        set(comment "")
      endif()
      if(NOT group)
        set(group_comment "${comment}")
        set(group_internal "${here_internal}")
        set(group_since "${here_since}")
        set(comment "")
      endif()
      math(EXPR count "${count} + 1")
      string(REGEX REPLACE "[ \t]+" " " decl "${l}")
      if(l MATCHES "<SEMI>")
        list(APPEND group "${decl}")
      else()
        set(in_decl TRUE)
      endif()
      continue()
    endif()
    # Anything else - a blank line, a type, a macro - ends a group, and a
    # comment that was not followed by a declaration belongs to nothing
    # listed here.
    string(STRIP "${l}" s)
    if(s MATCHES "^#[ \t]*(if|endif|else|elif)")
      # What is open, as gate.abi reads it: #if CF_INTERNAL_API is the
      # fence, any other #if is something else, #endif closes the last.
      if(s MATCHES "^#[ \t]*endif")
        list(LENGTH fence_stack depth)
        if(depth GREATER 0)
          math(EXPR last "${depth} - 1")
          list(REMOVE_AT fence_stack ${last})
        endif()
      elseif(s MATCHES "^#[ \t]*if[ \t]+CF_INTERNAL_API([^A-Za-z0-9_]|$)")
        list(APPEND fence_stack "internal")
      elseif(s MATCHES "^#[ \t]*if")
        list(APPEND fence_stack "other")
      endif()
      continue() # a declaration under a feature test still belongs
    endif()
    if(group)
      render_group(
        "${group}"
        "${group_comment}"
        "${group_internal}"
        "${group_since}"
        rendered)
      string(APPEND body "${rendered}")
      set(group "")
    endif()
    if(NOT s STREQUAL "")
      set(comment "")
    endif()
  endforeach()

  if(count EQUAL 0)
    continue()
  endif()
  math(EXPR total "${total} + ${count}")
  string(REGEX REPLACE "[^a-z0-9_-]" "" anchor "${h}")
  string(APPEND toc "- [`${h}`](#${anchor}) - ${count}\n")
  string(APPEND sections "## ${h}\n\n")
  if(NOT intro STREQUAL "")
    string(APPEND sections "${intro}\n\n")
  endif()
  string(APPEND sections "${body}")
endforeach()

string(APPEND doc "${toc}\n${sections}")
restore("${doc}" doc)
string(REGEX REPLACE "\n\n\n+" "\n\n" doc "${doc}")
# LF on every system: file(WRITE) writes CRLF on Windows, which the text
# gate refuses and git rewrites on every commit.
include("${REPO}/cmake/ConfigForgeVersion.cmake")
configforge_write_lf("${OUT}" "${doc}")
message("apiref: ${total} functions from ${OUT}")
