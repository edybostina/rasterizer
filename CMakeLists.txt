cmake_minimum_required(VERSION 3.15)
project(rasterizer VERSION 1.0.0 LANGUAGES CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Compiler flags
if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    # No fused multiply-add: the fill rule needs both triangles on a shared edge
    # to round identically
    add_compile_options(-ffp-contract=off)
endif()

# Output directories
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Find SDL2
find_package(SDL2 QUIET)

if(NOT SDL2_FOUND)
    # Try using pkg-config as fallback
    find_package(PkgConfig)
    if(PkgConfig_FOUND)
        pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
        if(SDL2_FOUND)
            # The imported target keeps the library's full path
            set(SDL2_LIBRARIES PkgConfig::SDL2)
        endif()
    endif()
    
    # Manual search as last resort
    if(NOT SDL2_FOUND)
        if(APPLE)
            # Check Homebrew paths on macOS
            set(SDL2_INCLUDE_HINTS
                /opt/homebrew/include
                /opt/homebrew/include/SDL2
                /usr/local/include
                /usr/local/include/SDL2
            )
            set(SDL2_LIBRARY_HINTS
                /opt/homebrew/lib
                /usr/local/lib
            )
        elseif(UNIX)
            # Check standard Linux paths
            set(SDL2_INCLUDE_HINTS
                /usr/include/SDL2
                /usr/local/include/SDL2
            )
            set(SDL2_LIBRARY_HINTS
                /usr/lib
                /usr/local/lib
                /usr/lib/x86_64-linux-gnu
            )
        endif()
        
        find_path(SDL2_INCLUDE_DIR
            NAMES SDL.h
            HINTS ${SDL2_INCLUDE_HINTS}
            PATH_SUFFIXES SDL2
        )
        
        find_library(SDL2_LIBRARY
            NAMES SDL2
            HINTS ${SDL2_LIBRARY_HINTS}
        )
        
        if(SDL2_INCLUDE_DIR AND SDL2_LIBRARY)
            set(SDL2_FOUND TRUE)
            set(SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIR})
            set(SDL2_LIBRARIES ${SDL2_LIBRARY})
        endif()
    endif()
endif()

if(NOT SDL2_FOUND)
    message(FATAL_ERROR "SDL2 not found! Please install SDL2:\n"
                        "  macOS:   brew install sdl2\n"
                        "  Ubuntu:  sudo apt-get install libsdl2-dev\n"
                        "  Fedora:  sudo dnf install SDL2-devel\n"
                        "  Arch:    sudo pacman -S sdl2")
endif()

# Sources use <SDL2/SDL.h>, so the parent of the SDL2 header dir is needed too
foreach(dir IN LISTS SDL2_INCLUDE_DIRS)
    if(dir MATCHES "/SDL2$")
        get_filename_component(parent "${dir}" DIRECTORY)
        list(APPEND SDL2_INCLUDE_DIRS "${parent}")
    endif()
endforeach()
list(REMOVE_DUPLICATES SDL2_INCLUDE_DIRS)

# Print SDL2 configuration
message(STATUS "SDL2 found:")
message(STATUS "  Include dirs: ${SDL2_INCLUDE_DIRS}")
message(STATUS "  Libraries: ${SDL2_LIBRARIES}")

find_package(Threads REQUIRED)

# JSON parser for the scene files
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
)
FetchContent_MakeAvailable(json)

# Renderer library: no SDL, so that tests and tools can link it on its own
add_library(rasterizer_core STATIC
    src/math.cpp
    src/object_loader.cpp
    src/image_creator.cpp
    src/util.cpp
    src/rasterizer.cpp
    src/thread_pool.cpp
    src/scene_loader.cpp
    src/shadow_map.cpp
)
target_include_directories(rasterizer_core PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rasterizer_core PUBLIC Threads::Threads)
target_link_libraries(rasterizer_core PRIVATE nlohmann_json::nlohmann_json)
if(UNIX AND NOT APPLE)
    target_link_libraries(rasterizer_core PUBLIC m)
endif()

# The app: window, input and command line
add_executable(app
    src/main.cpp
    src/app.cpp
    src/benchmark.cpp
)
target_include_directories(app PRIVATE ${SDL2_INCLUDE_DIRS})
target_link_libraries(app PRIVATE rasterizer_core ${SDL2_LIBRARIES})
if(APPLE)
    target_link_libraries(app PRIVATE "-framework CoreFoundation")
endif()

# Unit tests: run with ctest. Turn off with -DBUILD_TESTING=OFF
include(CTest)
if(BUILD_TESTING)
    add_executable(unit_tests
        tests/main.cpp
        tests/test_vector.cpp
        tests/test_transform.cpp
        tests/test_projection.cpp
        tests/test_thread_pool.cpp
        tests/test_assets.cpp
        tests/test_scene.cpp
        tests/test_lighting.cpp
        tests/test_shadow.cpp
    )
    target_link_libraries(unit_tests PRIVATE rasterizer_core)
    add_test(NAME unit_tests COMMAND unit_tests
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )

    # Golden image test: see tests/golden_test.cpp
    add_executable(golden_test tests/golden_test.cpp)
    target_link_libraries(golden_test PRIVATE rasterizer_core)
    set(GOLDEN_IMAGE ${CMAKE_SOURCE_DIR}/tests/golden/main.bmp)
    set(GOLDEN_OUTPUT ${CMAKE_BINARY_DIR}/golden_output)
    file(MAKE_DIRECTORY ${GOLDEN_OUTPUT})
    add_test(NAME golden_main
        COMMAND golden_test ${GOLDEN_IMAGE} ${GOLDEN_OUTPUT}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    # Regenerates the reference image, only when asked for by name
    add_custom_target(update_golden
        COMMAND golden_test --update ${GOLDEN_IMAGE}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        VERBATIM
    )
endif()

# Installation rules
install(TARGETS app
    RUNTIME DESTINATION bin
)

# Copy resources to build directory (optional)
file(COPY ${CMAKE_SOURCE_DIR}/objects DESTINATION ${CMAKE_BINARY_DIR})
file(COPY ${CMAKE_SOURCE_DIR}/textures DESTINATION ${CMAKE_BINARY_DIR})
file(COPY ${CMAKE_SOURCE_DIR}/scenes DESTINATION ${CMAKE_BINARY_DIR})

# Print build information
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C++ standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "System: ${CMAKE_SYSTEM_NAME}")
