cmake_minimum_required(VERSION 3.20)
project(obs-beauty-blur VERSION 1.0.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(ENABLE_ONNXRUNTIME "Enable ONNX Runtime for AI portrait background blur (Windows/Linux)" ON)

set(OBS_HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/obs-studio-headers/libobs"
    CACHE PATH "Path to libobs headers")
set(ONNXRUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime"
    CACHE PATH "Path to ONNX Runtime SDK directory")

if(APPLE)
    set(SEGMENTER_SOURCE src/portrait-segmenter-macos.mm)
else()
    set(SEGMENTER_SOURCE src/portrait-segmenter.cpp)
endif()

add_library(${PROJECT_NAME} MODULE
    src/beauty-blur-filter.cpp
    ${SEGMENTER_SOURCE}
    src/portrait-segmenter.hpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${OBS_HEADERS_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/compat"
)

if(APPLE)
    set_source_files_properties(src/portrait-segmenter-macos.mm PROPERTIES
        COMPILE_FLAGS "-fobjc-arc"
    )

    find_library(VISION_FRAMEWORK Vision REQUIRED)
    find_library(COREVIDEO_FRAMEWORK CoreVideo REQUIRED)
    find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)

    target_link_libraries(${PROJECT_NAME} PRIVATE
        ${VISION_FRAMEWORK}
        ${COREVIDEO_FRAMEWORK}
        ${FOUNDATION_FRAMEWORK}
    )

    set_target_properties(${PROJECT_NAME} PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION "plugin"
        PREFIX ""
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/Info.plist.in"
    )

    # Resolve libobs symbols dynamically from OBS.app at load time (compatible across OBS 30-33+)
    target_link_options(${PROJECT_NAME} PRIVATE -undefined dynamic_lookup)

    # Copy plugin data (effects, locale, models) into bundle Contents/Resources
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/data"
            "$<TARGET_BUNDLE_CONTENT_DIR:${PROJECT_NAME}>/Resources"
    )

elseif(WIN32)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        PREFIX ""
    )

    # ONNX Runtime + DirectML on Windows (supports AMD RX 560 GPU acceleration)
    if(ENABLE_ONNXRUNTIME)
        find_path(ORT_INCLUDE_DIR
            NAMES onnxruntime_cxx_api.h
            HINTS "${ONNXRUNTIME_DIR}/include"
                  "${ONNXRUNTIME_DIR}/build/native/include"
        )
        find_library(ORT_LIBRARY
            NAMES onnxruntime
            HINTS "${ONNXRUNTIME_DIR}/lib"
                  "${ONNXRUNTIME_DIR}/runtimes/win-x64/native"
        )

        if(ORT_INCLUDE_DIR AND ORT_LIBRARY)
            message(STATUS "Found ONNX Runtime: ${ORT_LIBRARY}")
            target_compile_definitions(${PROJECT_NAME} PRIVATE ENABLE_ONNXRUNTIME=1)
            target_include_directories(${PROJECT_NAME} PRIVATE "${ORT_INCLUDE_DIR}")
            target_link_libraries(${PROJECT_NAME} PRIVATE "${ORT_LIBRARY}")

            if(EXISTS "${ORT_INCLUDE_DIR}/dml_provider_factory.h")
                message(STATUS "DirectML execution provider header found; enabling USE_DML")
                target_compile_definitions(${PROJECT_NAME} PRIVATE USE_DML=1)
            endif()
        else()
            message(WARNING "ONNX Runtime not found in ${ONNXRUNTIME_DIR}; building without AI background blur.")
        endif()
    endif()

    # Link against obs.lib on Windows
    set(OBS_LIB_DIR "" CACHE PATH "Path to directory containing obs.lib")
    find_library(OBS_LIB
        NAMES obs
        HINTS "${OBS_LIB_DIR}"
              "${CMAKE_CURRENT_SOURCE_DIR}/third_party/obs-deps/lib"
              "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libobs/lib"
    )
    if(OBS_LIB)
        target_link_libraries(${PROJECT_NAME} PRIVATE "${OBS_LIB}")
    else()
        message(FATAL_ERROR "obs.lib not found! Set -DOBS_LIB_DIR=<path to obs.lib>.")
    endif()

    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)

    install(TARGETS ${PROJECT_NAME}
        LIBRARY DESTINATION "obs-plugins/64bit"
        RUNTIME DESTINATION "obs-plugins/64bit"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/data/"
        DESTINATION "data/obs-plugins/${PROJECT_NAME}"
    )
    if(ORT_LIBRARY)
        get_filename_component(ORT_LIB_DIR "${ORT_LIBRARY}" DIRECTORY)
        file(GLOB ORT_DLLS "${ORT_LIB_DIR}/*.dll")
        if(ORT_DLLS)
            install(FILES ${ORT_DLLS} DESTINATION "obs-plugins/64bit")
        endif()
    endif()
endif()
