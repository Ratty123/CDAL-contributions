# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
include_guard(GLOBAL)
if(NOT CMAKE_CXX_COMPILER_LOADED)
    enable_language(CXX) # C plugins use the same resident helper.
endif()
set(BSX_RELOAD_PLUGINS "" CACHE PATH "Development BSX/plugins folder for <target>_install and <target>_reload")

# Add to an existing C or C++ BSX MODULE/SHARED target. The companion
# targets are independent so the live build never relinks the resident DLL.
function(bsx_enable_reload target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "LOGIC;ALTERNATE")
    if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_CXX_COMPILER_LOADED)
        message(FATAL_ERROR "BSX reload needs Windows x64 and a C++17 compiler. Use project(... LANGUAGES C CXX).")
    endif()
    if(NOT TARGET "${target}" OR NOT target MATCHES "^[A-Za-z0-9_][A-Za-z0-9_.-]*$" OR target MATCHES "[.]$" OR
       NOT arg_LOGIC OR arg_UNPARSED_ARGUMENTS OR arg_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "Use bsx_enable_reload(MyPlugin LOGIC logic.cpp [ALTERNATE other.cpp]) after add_library")
    endif()
    string(LENGTH "${target}" n)
    get_target_property(kind "${target}" TYPE)
    if(n GREATER 63 OR NOT kind MATCHES "^(MODULE|SHARED)_LIBRARY$" OR
       target MATCHES "^([Cc][Oo][Nn]|[Pp][Rr][Nn]|[Aa][Uu][Xx]|[Nn][Uu][Ll]|[Cc][Oo][Mm][0-9]|[Ll][Pp][Tt][0-9])([.]|$)")
        message(FATAL_ERROR "Use a Windows-safe BSX plugin target name of at most 63 characters")
    endif()
    set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    # A project's PCH or unity build can introduce the plugin's own FRAME
    # handler and globals into the helper's anonymous namespace.
    set_source_files_properties("${here}/reload/host.cpp" PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    target_sources(${target} PRIVATE "${here}/reload/host.cpp")
    target_include_directories(${target} PRIVATE "${here}/..")
    target_compile_features(${target} PRIVATE cxx_std_17)
    if(CMAKE_C_COMPILER_LOADED)
        target_compile_features(${target} PRIVATE c_std_11)
    endif()
    target_compile_definitions(${target} PRIVATE BSX_RELOAD_OWNER="${target}")
    set(folder "BSX/plugins/${target}")
    install(TARGETS ${target} LIBRARY DESTINATION BSX/plugins COMPONENT ${target} EXCLUDE_FROM_ALL
                               RUNTIME DESTINATION BSX/plugins COMPONENT ${target} EXCLUDE_FROM_ALL)
    foreach(slot IN ITEMS A B)
        if(slot STREQUAL "A")
            set(module "${target}_logic")
            set(sources ${arg_LOGIC})
        elseif(arg_ALTERNATE)
            set(module "${target}_alternate")
            set(sources ${arg_ALTERNATE})
        else()
            continue()
        endif()
        add_library(${module} MODULE ${sources})
        target_include_directories(${module} PRIVATE "${here}/..")
        target_compile_definitions(${module} PRIVATE BSX_RELOAD_OWNER="${target}")
        set_target_properties(${module} PROPERTIES PREFIX "" OUTPUT_NAME "${target}.${slot}"
            C_STANDARD 11 C_STANDARD_REQUIRED ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        add_dependencies(${target} ${module})
        install(TARGETS ${module} LIBRARY DESTINATION "${folder}" COMPONENT ${target} EXCLUDE_FROM_ALL)
    endforeach()
    if(BSX_RELOAD_PLUGINS)
        if(CMAKE_VERSION VERSION_LESS 3.21)
            message(FATAL_ERROR "Publishing live builds requires CMake 3.21 or later")
        endif()
        # MSBuild's file tracker can ignore headers under Windows Temp.
        # Force compilation in development projects, even for header-only edits.
        # The reload target still builds only the primary companion.
        if(CMAKE_GENERATOR MATCHES "^Visual Studio")
            set_property(TARGET ${target} ${target}_logic PROPERTY VS_GLOBAL_ForceRebuild true)
            if(arg_ALTERNATE)
                set_property(TARGET ${target}_alternate PROPERTY VS_GLOBAL_ForceRebuild true)
            endif()
        endif()
        # Reuse the install component so the first deployment includes the
        # author's resources. Never install anything as part of a normal build.
        get_filename_component(plugins "${BSX_RELOAD_PLUGINS}" ABSOLUTE)
        if(NOT plugins MATCHES "/[Bb][Ss][Xx]/[Pp][Ll][Uu][Gg][Ii][Nn][Ss]$")
            message(FATAL_ERROR "Set BSX_RELOAD_PLUGINS to the BSX/plugins folder under bin64.")
        endif()
        get_filename_component(bin "${plugins}/../.." ABSOLUTE)
        add_custom_target(${target}_install
            COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_CURRENT_BINARY_DIR}"
                --config "$<CONFIG>" --prefix "${bin}" --component "${target}"
            DEPENDS ${target} VERBATIM)
        target_compile_definitions(${target} PRIVATE BSX_RELOAD_WATCH=1)
        add_custom_target(${target}_reload
            COMMAND "${CMAKE_COMMAND}" "-Dsource=$<TARGET_FILE:${target}_logic>"
                "-Dfolder=${plugins}/${target}" "-Dname=${target}"
                -P "${here}/reload/publish.cmake"
            DEPENDS ${target}_logic VERBATIM)
    endif()
endfunction()
