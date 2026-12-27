cmake_minimum_required(VERSION 3.22)
project(Shenmue VERSION 1.0)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

add_subdirectory(src)
add_subdirectory(vendor/raylib)
# The mix is at the rate of the game, whatever the device has: its limiter (src/audio/audioLimiter.c) depends on it
set(AUDIO_OUTPUT_RATE 48000)
target_compile_definitions(raylib PRIVATE AUDIO_DEVICE_SAMPLE_RATE=${AUDIO_OUTPUT_RATE})
add_subdirectory(vendor/nativefiledialog-extended)
# The interface (src/shell), in C++
set(IMGUI
    vendor/imgui/imgui.cpp
    vendor/imgui/imgui_draw.cpp
    vendor/imgui/imgui_tables.cpp
    vendor/imgui/imgui_widgets.cpp
    vendor/imgui/backends/imgui_impl_glfw.cpp
    vendor/imgui/backends/imgui_impl_opengl3.cpp)
set(CJSON
    vendor/cJSON/cJSON.h
    vendor/cJSON/cJSON.c)

# The core, the formats, the SH-4 code and the programs of the scenes, shared by the application and the tests
add_library(ShenmueCore STATIC ${SRC_CORE})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/src PREFIX src FILES ${SRC_CORE})
set_target_properties(ShenmueCore PROPERTIES C_STANDARD 11 FOLDER libraries)
target_include_directories(ShenmueCore PUBLIC src)
# raylib: the gzip decompression and the file functions
target_link_libraries(ShenmueCore PUBLIC raylib)

# Media Foundation, for the WMA decoder of the xWMA files
if (WIN32)
    target_link_libraries(ShenmueCore PUBLIC mfplat mfuuid ole32 wmcodecdspuuid)
endif()

# The threads of the TAD extraction
if (NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(ShenmueCore PUBLIC Threads::Threads)
endif()

# The engine: the game, the rendering, the audio and the playing of the cutscenes, shared by the application and the
# tests (they don't draw: the functions that need a window aren't called)
add_library(ShenmueEngine STATIC ${SRC_ENGINE} ${CJSON})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/src PREFIX src FILES ${SRC_ENGINE})
set_target_properties(ShenmueEngine PROPERTIES C_STANDARD 11 FOLDER libraries)
target_include_directories(ShenmueEngine PRIVATE vendor/cJSON)
target_link_libraries(ShenmueEngine PUBLIC ShenmueCore)
target_compile_definitions(ShenmueEngine PRIVATE AUDIO_OUTPUT_RATE=${AUDIO_OUTPUT_RATE})
# The folder of Steam is in the registry
if (WIN32)
    target_link_libraries(ShenmueEngine PUBLIC advapi32)
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/src PREFIX src FILES ${SRC})
source_group(cJSON   FILES ${CJSON})
source_group(imgui   FILES ${IMGUI})
add_executable(Shenmue)

set_target_properties(Shenmue PROPERTIES
    C_STANDARD 11
    CXX_STANDARD 17
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT Shenmue)
# The Debug builds edit some tables of the sources (e.g. the view of the picture of each map)
target_compile_definitions(Shenmue PRIVATE $<$<CONFIG:Debug>:SHENMUE_RESOURCES="${CMAKE_SOURCE_DIR}/resources">)

target_sources(Shenmue PRIVATE ${SRC} ${IMGUI})
# GLFW of raylib: the headless mode gives the input to the callbacks of the window
target_include_directories(${PROJECT_NAME} PRIVATE src vendor/cJSON vendor/stb vendor/raylib/src/external/glfw/include
    vendor/imgui vendor/imgui/backends)
target_link_libraries(${PROJECT_NAME} PRIVATE ShenmueEngine raylib nfd)

# Icon of the executable and of the window, and the manifest with the code page of its paths
if (WIN32)
    target_sources(${PROJECT_NAME} PRIVATE icon/Shenmue.rc icon/Shenmue.manifest)
    target_link_libraries(${PROJECT_NAME} PRIVATE dwmapi)
endif()

# Checks if OSX and links appropriate frameworks (only required on MacOS)
if (APPLE)
    target_link_libraries(${PROJECT_NAME} "-framework IOKit")
    target_link_libraries(${PROJECT_NAME} "-framework Cocoa")
    target_link_libraries(${PROJECT_NAME} "-framework OpenGL")
endif()

# The databases of resources/ go inside the executable: tools/embed.c turns each one into a C array at build time
add_executable(embed tools/embed.c)
set_target_properties(embed PROPERTIES FOLDER tools)

function(embed_resource target file symbol)
    set(output ${CMAKE_CURRENT_BINARY_DIR}/generated/${symbol}.c)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
        COMMAND embed ${CMAKE_CURRENT_SOURCE_DIR}/resources/${file} ${output} ${symbol}
        DEPENDS embed ${CMAKE_CURRENT_SOURCE_DIR}/resources/${file}
        COMMENT "Embedding resources/${file}"
        VERBATIM)
    target_sources(${target} PRIVATE ${output})
    source_group(generated FILES ${output})
endfunction()

embed_resource(ShenmueEngine FilenameDatabase.txt g_filenameDatabase)
embed_resource(ShenmueEngine Shenmue1Characters.tsv g_shenmue1Characters)
embed_resource(ShenmueEngine Shenmue1Maps.tsv g_shenmue1Maps)
embed_resource(ShenmueEngine Shenmue1GameFunctions.tsv g_shenmue1GameFunctions)
embed_resource(ShenmueEngine Shenmue1Cutscenes.tsv g_shenmue1Cutscenes)
embed_resource(ShenmueEngine Shenmue1Slots.tsv g_shenmue1Slots)
embed_resource(ShenmueEngine Shenmue1Unused.tsv g_shenmue1Unused)
embed_resource(ShenmueEngine Shenmue1Arrivals.tsv g_shenmue1Arrivals)
# The fonts of the new interface
embed_resource(Shenmue fonts/Inter-Regular.ttf g_interRegular)
embed_resource(Shenmue fonts/Inter-SemiBold.ttf g_interSemiBold)
embed_resource(Shenmue fonts/Lucide.ttf g_lucide)

# Tests over the files of the game: cmake --build build --config Release --target ShenmueTests, then
# ctest --test-dir build -C Release -j 8 (they run in parallel; the emulation is several times slower in Debug)
cmake_host_system_information(RESULT SHENMUE_CORES QUERY NUMBER_OF_LOGICAL_CORES)
set(CMAKE_CTEST_ARGUMENTS --parallel ${SHENMUE_CORES} --output-on-failure)    # Of the RUN_TESTS target
enable_testing()
set(SHENMUE_CONTENT "${CMAKE_SOURCE_DIR}/content/Shenmue1" CACHE PATH "Folder with the extracted files of Shenmue I, for the tests")
add_subdirectory(tests)