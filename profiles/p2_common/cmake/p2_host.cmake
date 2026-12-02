set(P2_COMMON_HOST_DIR "${PROJECT_SOURCE_DIR}/profiles/p2_common/host")

function(p2_configure_host_target target_name)
    target_sources(${target_name} PRIVATE
        "${P2_COMMON_HOST_DIR}/p2_bootstrap.cpp"
        "${P2_COMMON_HOST_DIR}/p2_kernel.cpp"
        "${P2_COMMON_HOST_DIR}/p2_iso.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_sysmem.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_threadman.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_system.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_io.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_media.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_utility.cpp"
        "${P2_COMMON_HOST_DIR}/p2_hle_audio_codecs.cpp"
        "${P2_COMMON_HOST_DIR}/p2_sas_core.cpp"
        "${P2_COMMON_HOST_DIR}/p2_ge_state.cpp"
        "${P2_COMMON_HOST_DIR}/p2_texture_decode.cpp"
        "${P2_COMMON_HOST_DIR}/p2_texture_pack.cpp"
        "${P2_COMMON_HOST_DIR}/p2_prompt_glyphs.cpp"
        "${P2_COMMON_HOST_DIR}/p2_xbrz.cpp"
        "${P2_COMMON_HOST_DIR}/p2_soft_gpu.cpp"
        "${P2_COMMON_HOST_DIR}/p2_d3d11_gpu.cpp"
        "${P2_COMMON_HOST_DIR}/p2_vulkan_gpu.cpp"
        "${P2_COMMON_HOST_DIR}/p2_postprocess.cpp"
        "${P2_COMMON_HOST_DIR}/p2_discord_rpc.cpp"
        "${P2_COMMON_HOST_DIR}/p2_input.cpp"
        "${P2_COMMON_HOST_DIR}/p2_sdl_host.cpp")
    target_include_directories(${target_name} PRIVATE "${P2_COMMON_HOST_DIR}")
    target_compile_definitions(${target_name} PRIVATE
        P2_DEFAULT_NIDS_CSV="${PROJECT_SOURCE_DIR}/configs/nids.csv")

    if(WIN32)
        # Launch as a native Windows GUI app so Explorer double-clicks never pop a CMD window.
        set_target_properties(${target_name} PROPERTIES WIN32_EXECUTABLE TRUE)
        target_link_libraries(${target_name} PRIVATE d3d11 dxgi d3dcompiler_47 windowscodecs ole32)
        if(MSVC)
            target_link_options(${target_name} PRIVATE "/STACK:67108864" "/ENTRY:mainCRTStartup")
        else()
            target_link_options(${target_name} PRIVATE "-Wl,--stack,67108864")
            if(MINGW)
                # Keep Windows executables standalone outside MSYS2 shells.
                target_link_options(${target_name} PRIVATE
                    "-static-libgcc"
                    "-static-libstdc++")
                get_filename_component(_p2_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
                if(EXISTS "${_p2_mingw_bin}/libwinpthread-1.dll")
                    add_custom_command(TARGET ${target_name} POST_BUILD
                        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${_p2_mingw_bin}/libwinpthread-1.dll"
                            $<TARGET_FILE_DIR:${target_name}>
                        COMMENT "Copying libwinpthread-1.dll next to ${target_name}")
                endif()
            endif()
        endif()
    endif()

    find_path(P2_FFMPEG_INCLUDE_DIR NAMES libavcodec/avcodec.h HINTS "${_p2_mingw_bin}/../include" "C:/msys64/ucrt64/include")
    find_library(P2_AVCODEC_LIB NAMES avcodec HINTS "${_p2_mingw_bin}/../lib" "C:/msys64/ucrt64/lib")
    find_library(P2_AVUTIL_LIB NAMES avutil HINTS "${_p2_mingw_bin}/../lib" "C:/msys64/ucrt64/lib")
    if(P2_FFMPEG_INCLUDE_DIR AND P2_AVCODEC_LIB AND P2_AVUTIL_LIB AND NOT ANDROID)
        target_include_directories(${target_name} PRIVATE "${P2_FFMPEG_INCLUDE_DIR}")
        target_link_libraries(${target_name} PRIVATE "${P2_AVCODEC_LIB}" "${P2_AVUTIL_LIB}")
        target_compile_definitions(${target_name} PRIVATE P2_HAS_FFMPEG=1)
        message(STATUS "${target_name}: FFmpeg ATRAC3/ATRAC3+ decoding enabled (${P2_AVCODEC_LIB})")
    endif()

    find_package(SDL3 QUIET)
    if(SDL3_FOUND AND NOT ANDROID)
        target_link_libraries(${target_name} PRIVATE SDL3::SDL3)
        target_compile_definitions(${target_name} PRIVATE P2_HAS_SDL3=1)
        find_program(P2_GLSLANG_VALIDATOR NAMES glslangValidator HINTS "${_p2_mingw_bin}" "C:/msys64/ucrt64/bin")
        if(P2_GLSLANG_VALIDATOR)
            set(_p2_spv_dir "${CMAKE_CURRENT_BINARY_DIR}/generated_shaders/${target_name}")
            file(MAKE_DIRECTORY "${_p2_spv_dir}")
            set(_p2_spv_headers)
            foreach(_pair
                "p2_ge.vert|p2_ge_vert_spv.hpp|kGeVertSpv"
                "p2_ge.frag|p2_ge_frag_spv.hpp|kGeFragSpv"
                "p2_post.vert|p2_post_vert_spv.hpp|kPostVertSpv"
                "p2_post.frag|p2_post_frag_spv.hpp|kPostFragSpv"
                "p2_ui.vert|p2_ui_vert_spv.hpp|kUiVertSpv"
                "p2_ui.frag|p2_ui_frag_spv.hpp|kUiFragSpv")
                string(REPLACE "|" ";" _parts "${_pair}")
                list(GET _parts 0 _src_name)
                list(GET _parts 1 _hdr_name)
                list(GET _parts 2 _var_name)
                set(_src_path "${PROJECT_SOURCE_DIR}/profiles/p2_common/shaders/${_src_name}")
                set(_hdr_path "${_p2_spv_dir}/${_hdr_name}")
                add_custom_command(
                    OUTPUT "${_hdr_path}"
                    COMMAND "${P2_GLSLANG_VALIDATOR}" -V "${_src_path}" --vn "${_var_name}" -o "${_hdr_path}"
                    DEPENDS "${_src_path}"
                    COMMENT "Compiling SPIR-V shader ${_src_name} for ${target_name}")
                list(APPEND _p2_spv_headers "${_hdr_path}")
            endforeach()
            target_sources(${target_name} PRIVATE ${_p2_spv_headers})
            target_include_directories(${target_name} PRIVATE "${_p2_spv_dir}")
            target_compile_definitions(${target_name} PRIVATE P2_HAS_VULKAN_GPU=1)
        endif()
        if(WIN32 AND TARGET SDL3::SDL3-shared)
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SDL3::SDL3-shared>
                    $<TARGET_FILE_DIR:${target_name}>
                COMMENT "Copying SDL3.dll next to ${target_name}")
        endif()
    endif()

    if(WIN32 AND MINGW)
        get_filename_component(_p2_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                "-DTARGET_EXE=$<TARGET_FILE:${target_name}>"
                "-DTARGET_DIR=$<TARGET_FILE_DIR:${target_name}>"
                "-DSEARCH_DIRS=${_p2_mingw_bin}"
                -P "${PROJECT_SOURCE_DIR}/profiles/p2_common/cmake/copy_win_deps.cmake"
            COMMENT "Copying Windows runtime DLL dependencies next to ${target_name}")
    endif()
endfunction()
