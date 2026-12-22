# A project of its own: it finds the installed serialization SDK
# (lib/serialize/README.md) and is not part of ConfigForge's build.
cmake_minimum_required(VERSION 3.10)
project(serialize_sdk_example LANGUAGES C)
find_package(ConfigForgeSerialize 2 CONFIG REQUIRED)
add_executable(checkdoc checkdoc.c)
target_link_libraries(checkdoc PRIVATE ConfigForge::configforge_serialize)
