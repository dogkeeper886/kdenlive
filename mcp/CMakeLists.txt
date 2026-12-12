# SPDX-License-Identifier: BSD-2-Clause
# SPDX-FileCopyrightText: 2026 dogkeeper886

add_executable(kdenlive_mcp kdenlive_mcp.cpp)
ecm_mark_nongui_executable(kdenlive_mcp)
target_include_directories(kdenlive_mcp PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
target_link_libraries(kdenlive_mcp
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Network)

install(TARGETS kdenlive_mcp DESTINATION ${KDE_INSTALL_BINDIR})
