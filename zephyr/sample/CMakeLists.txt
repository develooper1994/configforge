# Copyright (C) 2026 Mustafa Selcuk Caglar
# SPDX-License-Identifier: Zlib
#
#   west build -b native_sim zephyr/sample
cmake_minimum_required(VERSION 3.20)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(configforge_sample LANGUAGES C)
target_sources(app PRIVATE src/main.c)
