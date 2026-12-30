cmake_minimum_required(VERSION 3.20)
project(Vigilante8Recomp LANGUAGES C CXX)

set(V8_LOCAL_INPUTS
    lib/rt64/CMakeLists.txt
    lib/N64ModernRuntime/CMakeLists.txt
    lib/N64ModernRuntime/N64Recomp/include
    lib/cgltf/cgltf.h
    lib/meshoptimizer/src/meshoptimizer.h
    lib/ufbx/ufbx.c
    RecompiledFuncs/lookup.cpp
    RecompiledFuncs/recomp_overlays.inl
    include/v8_dlls.h
    src/n_aspMain_rsp.cpp
    src/v8_i18n.cpp
    src/v8_texts.cpp
)
foreach(input IN LISTS V8_LOCAL_INPUTS)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${input}")
        message(FATAL_ERROR "Missing local build input: ${input}. See README.md for the required files.")
    endif()
endforeach()

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(RT64_STATIC TRUE)
add_compile_definitions(HLSL_CPU NOMINMAX)

if(WIN32)
    set(SDL2_WIN32_DEPS "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3")
    include_directories("${SDL2_WIN32_DEPS}/include")
    link_directories("${SDL2_WIN32_DEPS}/lib/x64")
endif()

add_subdirectory("${CMAKE_SOURCE_DIR}/lib/rt64" "${CMAKE_BINARY_DIR}/rt64")
target_include_directories(rt64 PRIVATE "${CMAKE_BINARY_DIR}/rt64/src")

add_subdirectory("${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime" "${CMAKE_BINARY_DIR}/N64ModernRuntime")

# Recompiled game functions library
file(GLOB RECOMP_C_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/RecompiledFuncs/*.c")
if(NOT RECOMP_C_SOURCES)
    message(FATAL_ERROR "Missing locally generated game functions in RecompiledFuncs/. See README.md.")
endif()
add_library(RecompiledFuncs STATIC ${RECOMP_C_SOURCES})
target_include_directories(RecompiledFuncs PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/RecompiledFuncs"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/ultramodern/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/librecomp/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include"
)
if(MSVC)
    target_compile_options(RecompiledFuncs PRIVATE /W0 /wd4101 /wd4244 /wd4146 /O2)
else()
    target_compile_options(RecompiledFuncs PRIVATE -fno-strict-aliasing -Wno-unused-variable -Wno-implicit-function-declaration -Wno-unused-function -O2)
endif()

set(V8_COMMON_SOURCES
    src/rt64_render_context.cpp
    src/register_overlays.cpp
    src/v8_hooks.cpp
    src/v8_i18n.cpp
    src/v8_texts.cpp
    src/v8_car.cpp
    src/v8_editor.cpp
    src/v8_editor_object.cpp
    src/v8_track_editor.cpp
    src/v8_import.cpp
    src/v8_mods.cpp
    src/v8_net.cpp
    src/v8_save.cpp
    src/v8_steps.cpp
    src/v8_hud.cpp
    src/v8_script.cpp
    src/v8_combos.cpp
    src/v8_selector.cpp
    src/v8_special.cpp
    src/v8_model.cpp
    src/v8_objects.cpp
    src/v8_track.cpp
    src/n_aspMain_rsp.cpp
    RecompiledFuncs/lookup.cpp
)

# Only what the editor of cars needs of each one
add_library(v8_models STATIC
    lib/meshoptimizer/src/allocator.cpp
    lib/meshoptimizer/src/indexgenerator.cpp
    lib/meshoptimizer/src/simplifier.cpp
    lib/meshoptimizer/src/vfetchoptimizer.cpp
    lib/ufbx/ufbx.c
)
target_include_directories(v8_models SYSTEM PUBLIC lib/cgltf lib/meshoptimizer/src lib/ufbx)

if(ANDROID)
    add_library(v8recomp SHARED
        src/android_main.cpp
        src/android_editor.cpp
        ${V8_COMMON_SOURCES}
    )
    set(V8_TARGET v8recomp)
else()
    add_executable(Vigilante8Recomp
        src/main.cpp
        $<$<BOOL:${WIN32}>:src/v8_launcher_win.cpp>
        $<$<BOOL:${WIN32}>:src/v8_notices_win.cpp>
        $<$<BOOL:${WIN32}>:src/v8_room_win.cpp>
        ${V8_COMMON_SOURCES}
    )
    set(V8_TARGET Vigilante8Recomp)
endif()

target_include_directories(${V8_TARGET} PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/RecompiledFuncs"
    "${CMAKE_SOURCE_DIR}/lib/rt64/src"
    "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib"
    "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/hlslpp/include"
    "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/plume/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/ultramodern/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/librecomp/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include"
    "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/thirdparty"
)

target_link_libraries(${V8_TARGET} PRIVATE
    RecompiledFuncs
    librecomp
    ultramodern
    rt64
    miniz
    v8_models
)
set_source_files_properties(src/v8_script.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/lib/lua")
# A car has to be the same in every device of a match, down to the last bit.
if(NOT MSVC)
    set_source_files_properties(src/v82_cars.cpp src/v8_car.cpp src/v8_model.cpp src/v8_mods.cpp src/v8_objects.cpp src/v8_script.cpp src/v8_special.cpp src/v8_track.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()

if(ANDROID)
    target_link_libraries(${V8_TARGET} PRIVATE android aaudio log)
elseif(WIN32)
    target_link_libraries(${V8_TARGET} PRIVATE SDL2 dwmapi d3dcompiler winmm ws2_32 gdiplus comdlg32)
    # Without a console window. The output still goes wherever it's redirected.
    if(MSVC)
        target_compile_options(${V8_TARGET} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
        target_link_options(${V8_TARGET} PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    endif()
    add_custom_command(TARGET Vigilante8Recomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SDL2_WIN32_DEPS}/lib/x64/SDL2.dll"
            "$<TARGET_FILE_DIR:Vigilante8Recomp>/SDL2.dll"
    )
    if(EXISTS "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxil.dll")
        add_custom_command(TARGET Vigilante8Recomp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxil.dll"
                "$<TARGET_FILE_DIR:Vigilante8Recomp>/dxil.dll"
        )
    endif()
    if(EXISTS "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxcompiler.dll")
        add_custom_command(TARGET Vigilante8Recomp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/bin/x64/dxcompiler.dll"
                "$<TARGET_FILE_DIR:Vigilante8Recomp>/dxcompiler.dll"
        )
    endif()
endif()

# Vigilante 8: 2nd Offense, only if its functions have been generated in segunda/.
file(GLOB RECOMP2_C_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/segunda/RecompiledFuncs/*.c")
if((WIN32 OR ANDROID) AND RECOMP2_C_SOURCES)
    set(V82_FUNCS "${CMAKE_SOURCE_DIR}/segunda/RecompiledFuncs")
    get_target_property(V8_FUNCS_OPTIONS RecompiledFuncs COMPILE_OPTIONS)
    add_library(RecompiledFuncs2 STATIC ${RECOMP2_C_SOURCES})
    target_include_directories(RecompiledFuncs2 PRIVATE
        "${CMAKE_SOURCE_DIR}/include"
        "${V82_FUNCS}"
        "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/ultramodern/include"
        "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/librecomp/include"
        "${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include"
    )
    target_compile_options(RecompiledFuncs2 PRIVATE ${V8_FUNCS_OPTIONS})

    set(V82_SOURCES
        src/rt64_render_context.cpp
        src/register_overlays.cpp
        src/v82_hooks.cpp
        src/v82_cars.cpp
        src/v82_texts.cpp
        src/v8_car.cpp
        src/v8_model.cpp
        src/v8_mods.cpp
        src/v8_objects.cpp
        src/v8_script.cpp
        src/v8_combos.cpp
        src/v8_selector.cpp
        src/v8_special.cpp
        src/v8_track.cpp
        src/v8_save.cpp
        src/v8_steps.cpp
        src/v8_hud.cpp
        src/v8_net.cpp
        $<$<BOOL:${WIN32}>:src/v8_notices_win.cpp>
        $<$<BOOL:${WIN32}>:src/v8_room_win.cpp>
        src/v8_i18n.cpp
        src/n_aspMain_rsp.cpp
        "${V82_FUNCS}/lookup.cpp"
    )
    if(ANDROID)
        set(V82_TARGET v82recomp)
        add_library(${V82_TARGET} SHARED src/android_main.cpp ${V82_SOURCES})
        target_link_libraries(${V82_TARGET} PRIVATE android aaudio log)
    else()
        set(V82_TARGET Vigilante82Recomp)
        add_executable(${V82_TARGET} src/main.cpp ${V82_SOURCES})
        target_link_libraries(${V82_TARGET} PRIVATE SDL2 dwmapi d3dcompiler winmm ws2_32 gdiplus)
        target_compile_options(${V82_TARGET} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
        target_link_options(${V82_TARGET} PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    endif()
    target_compile_definitions(${V82_TARGET} PRIVATE V8_SECOND)
    get_target_property(V8_INCLUDES ${V8_TARGET} INCLUDE_DIRECTORIES)
    list(REMOVE_ITEM V8_INCLUDES "${CMAKE_SOURCE_DIR}/RecompiledFuncs")
    target_include_directories(${V82_TARGET} PRIVATE "${V82_FUNCS}" "${CMAKE_SOURCE_DIR}/segunda" ${V8_INCLUDES})
    target_link_libraries(${V82_TARGET} PRIVATE RecompiledFuncs2 librecomp ultramodern rt64 miniz)
endif()
