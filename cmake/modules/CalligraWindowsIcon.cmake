# SPDX-License-Identifier: BSD-3-Clause

function(calligra_add_windows_icon target)
    if(NOT WIN32)
        return()
    endif()

    set(icon "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../data/windows/icons/${target}.ico")
    set(resource "${CMAKE_CURRENT_BINARY_DIR}/${target}-icon.rc")
    file(GENERATE OUTPUT "${resource}" CONTENT "1 ICON \"${icon}\"\n")
    set_source_files_properties("${resource}" PROPERTIES OBJECT_DEPENDS "${icon}")
    target_sources(${target} PRIVATE "${resource}")
endfunction()
