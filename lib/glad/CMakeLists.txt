# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# OpenGL 4.5 Core loader generated with glad (see README.md).
add_library(glad STATIC src/glad.c)
target_include_directories(glad SYSTEM PUBLIC include)
set_target_properties(glad PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(glad PUBLIC ${CMAKE_DL_LIBS})
