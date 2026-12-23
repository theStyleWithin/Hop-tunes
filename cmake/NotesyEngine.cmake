# SPDX-License-Identifier: LicenseRef-REE-2.0
# Builds Notesy's engine (llama.cpp's llama-server, MIT licence) from a pinned release and installs it beside the app as
# "notesy-engine" (desktop) or as libnotesy_engine.so (Android, so the package installer puts it in the native library folder).
# Off by default: it needs the llama.cpp source (a download) and a long compile. Release builds turn it on.
#   -DHOPTUNES_BUNDLE_LLAMA=ON                         download the pinned source and build it
#   -DHOPTUNES_LLAMA_SOURCE_DIR=/path/to/llama.cpp     or use a source folder you already have (no download)
#   -DHOPTUNES_LLAMA_GPU=OFF|vulkan|metal              CPU only by default; the engine falls back to the CPU anyway
option(HOPTUNES_BUNDLE_LLAMA "Build and bundle the offline chat engine (llama.cpp's llama-server) for Notesy" OFF)
set(HOPTUNES_LLAMA_TAG "b12949" CACHE STRING "llama.cpp release tag to build")
set(HOPTUNES_LLAMA_SOURCE_DIR "" CACHE PATH "an existing llama.cpp source folder (otherwise the tag is downloaded)")
set(HOPTUNES_LLAMA_GPU "OFF" CACHE STRING "OFF, vulkan or metal")

function(hoptunes_bundle_llama)
    if(NOT HOPTUNES_BUNDLE_LLAMA)
        return()
    endif()
    include(ExternalProject)
    set(args
        -DCMAKE_BUILD_TYPE=Release
        -DBUILD_SHARED_LIBS=OFF
        -DLLAMA_CURL=OFF            # the engine never touches the internet: Hop-tunes downloads models through its own gateway
        -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_SERVER=ON
        -DGGML_NATIVE=OFF           # no -march=native: the build must run on other people's computers
        -DGGML_BACKEND_DL=OFF
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON)
    if(HOPTUNES_LLAMA_GPU STREQUAL "vulkan")
        list(APPEND args -DGGML_VULKAN=ON)
    elseif(HOPTUNES_LLAMA_GPU STREQUAL "metal")
        list(APPEND args -DGGML_METAL=ON -DGGML_METAL_EMBED_LIBRARY=ON)
    endif()
    if(ANDROID)
        list(APPEND args -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE} -DANDROID_ABI=${ANDROID_ABI}
            -DANDROID_PLATFORM=${ANDROID_PLATFORM} -DGGML_OPENMP=OFF -DLLAMA_OPENSSL=OFF)
    elseif(CMAKE_CROSSCOMPILING)
        list(APPEND args -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE})
    endif()
    if(WIN32)
        list(APPEND args "-DCMAKE_EXE_LINKER_FLAGS=-static -static-libgcc -static-libstdc++")
    endif()

    if(HOPTUNES_LLAMA_SOURCE_DIR)
        set(src SOURCE_DIR ${HOPTUNES_LLAMA_SOURCE_DIR})
    else()
        set(src GIT_REPOSITORY https://github.com/ggml-org/llama.cpp.git GIT_TAG ${HOPTUNES_LLAMA_TAG} GIT_SHALLOW ON)
    endif()
    set(exe llama-server${CMAKE_EXECUTABLE_SUFFIX})
    ExternalProject_Add(notesy_engine_build
        ${src}
        CMAKE_ARGS ${args}
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target llama-server --parallel
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS <BINARY_DIR>/bin/${exe})
    ExternalProject_Get_Property(notesy_engine_build BINARY_DIR)
    set(built ${BINARY_DIR}/bin/${exe})

    if(ANDROID)
        # Android only runs programs that ship as native libraries: it lands in the app's lib folder as libnotesy_engine.so
        set(HOPTUNES_ENGINE_FILE ${CMAKE_BINARY_DIR}/libnotesy_engine.so)
        add_custom_target(notesy_engine ALL DEPENDS notesy_engine_build
            COMMAND ${CMAKE_COMMAND} -E copy ${built} ${HOPTUNES_ENGINE_FILE})
        # androiddeployqt packs it with the other native libraries (the manifest extracts them, so it can be run)
        if(TARGET hop-tunes)
            set_property(TARGET hop-tunes APPEND PROPERTY QT_ANDROID_EXTRA_LIBS ${HOPTUNES_ENGINE_FILE})
        endif()
    else()
        set(HOPTUNES_ENGINE_FILE ${CMAKE_BINARY_DIR}/notesy-engine${CMAKE_EXECUTABLE_SUFFIX})
        add_custom_target(notesy_engine ALL DEPENDS notesy_engine_build
            COMMAND ${CMAKE_COMMAND} -E copy ${built} ${HOPTUNES_ENGINE_FILE})
        include(GNUInstallDirs)
        install(PROGRAMS ${HOPTUNES_ENGINE_FILE} DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
    set(HOPTUNES_ENGINE_FILE ${HOPTUNES_ENGINE_FILE} PARENT_SCOPE)
    # tests and the app look for it beside the executable
    if(TARGET hop-tunes)
        add_dependencies(hop-tunes notesy_engine)
    endif()
endfunction()
