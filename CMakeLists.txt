cmake_minimum_required(VERSION 3.24)
project(klystron LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# UBSan only: ASan deadlocks at startup on macOS.
option(WITH_SANITIZER "Build with UndefinedBehaviorSanitizer" OFF)
option(NATIVE "Optimize for this CPU" ON)

find_package(Threads REQUIRED)

# Everything but main(), shared with the tests.
add_library(klystron_core STATIC
    src/board.cpp
    src/datagen.cpp
    src/eval.cpp
    src/fathom.cpp
    src/movegen.cpp
    src/nnue.cpp
    src/search.cpp
    src/see.cpp
    src/syzygy.cpp
    src/timeman.cpp
    src/tt.cpp
    src/uci.cpp
)
target_include_directories(klystron_core PUBLIC src PRIVATE src/fathom)
target_link_libraries(klystron_core PUBLIC Threads::Threads)
# The default network, if there is one, is built into the binary.
set(EVALFILE "${CMAKE_SOURCE_DIR}/nets/default.nnue" CACHE FILEPATH "Network to embed")
if(EXISTS "${EVALFILE}")
    set_source_files_properties(src/nnue.cpp PROPERTIES
        COMPILE_DEFINITIONS "KLYSTRON_NET=\"${EVALFILE}\""
        OBJECT_DEPENDS "${EVALFILE}")
endif()
target_compile_options(klystron_core PUBLIC -Wall -Wextra -Wshadow)
if(WITH_SANITIZER)
    target_compile_options(klystron_core PUBLIC -O1 -g -fno-omit-frame-pointer
                           -fsanitize=undefined -fno-sanitize-recover=undefined)
    target_link_options(klystron_core PUBLIC -fsanitize=undefined)
elseif(NATIVE)
    target_compile_options(klystron_core PUBLIC -march=native)
endif()

add_executable(klystron src/main.cpp)
target_link_libraries(klystron PRIVATE klystron_core)

enable_testing()
add_subdirectory(tests)
