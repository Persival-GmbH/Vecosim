# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Configure-time check (try_compile in tests/fmus): can the protobuf library be linked into a shared library, as an
# FMU with its own copy of protobuf needs it?
cmake_minimum_required(VERSION 3.22)
project(protobuf_pic_check LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
find_package(Protobuf REQUIRED)
add_library(protobuf_pic_check SHARED protobuf_pic_check.cpp)
target_link_libraries(protobuf_pic_check PRIVATE protobuf::libprotobuf)
