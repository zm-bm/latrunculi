cmake_minimum_required(VERSION 3.23)
project(Latrunculi VERSION 2.0.1 LANGUAGES CXX)

# Build options
option(BUILD_TESTING "Build tests" OFF)
option(LATRUNCULI_SEARCH_STATS "Enable search diagnostics" OFF)
option(LATRUNCULI_TUNING "Expose search parameters for SPSA" OFF)
option(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE
    "Enable link-time optimization in Release builds" ON
)

if(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE)
    include(CheckIPOSupported)
    check_ipo_supported(LANGUAGES CXX)
endif()

# Dependencies
find_package(Threads REQUIRED)

# Embedded NNUE network
file(REAL_PATH "networks/nn-82215d0fd0df.nnue" NNUE_FILE)

# Compiler depfiles do not track the inline assembly's binary input.
set_source_files_properties(src/eval/network.cpp PROPERTIES
    COMPILE_DEFINITIONS "LATRUNCULI_NNUE_FILE=\"${NNUE_FILE}\""
    OBJECT_DEPENDS "${NNUE_FILE}"
)

# Engine library
# Share engine objects and the embedded network across the engine and test executables.
add_library(latrunculi_lib OBJECT
    src/board/board_fen.cpp
    src/board/board_move.cpp
    src/board/board_representation.cpp
    src/board/board_rules.cpp
    src/board/board_see.cpp
    src/board/notation.cpp
    src/cli/cli.cpp
    src/core/attacks_sliding.cpp
    src/core/move.cpp
    src/core/notation.cpp
    src/eval/evaluation.cpp
    src/eval/kernels_avx2.cpp
    src/eval/network.cpp
    src/movegen/move_sources.cpp
    src/movegen/perft.cpp
    src/search/instrumentation.cpp
    src/search/parameters.cpp
    src/search/root_search.cpp
    src/search/search.cpp
    src/search/thread_pool.cpp
    src/search/time_manager.cpp
    src/search/tt.cpp
    src/search/worker.cpp
    src/uci/engine.cpp
    src/uci/options.cpp
    src/uci/writer.cpp
)

# Consumers of engine headers need the same language and feature settings.
target_compile_features(latrunculi_lib PUBLIC cxx_std_23)
target_include_directories(latrunculi_lib
    PUBLIC src
    PRIVATE third_party/incbin
)
target_compile_definitions(latrunculi_lib PUBLIC
    LATRUNCULI_TUNING=$<BOOL:${LATRUNCULI_TUNING}>
    LATRUNCULI_SEARCH_STATS=$<BOOL:${LATRUNCULI_SEARCH_STATS}>
    LATRUNCULI_VERSION="${PROJECT_VERSION}"
)
target_link_libraries(latrunculi_lib PUBLIC Threads::Threads)

# Engine executable
add_executable(latrunculi src/main.cpp)
target_link_libraries(latrunculi PRIVATE latrunculi_lib)

# Tests
if(BUILD_TESTING)
    enable_testing()
    set(BUILD_GMOCK OFF)
    set(INSTALL_GTEST OFF)
    add_subdirectory(third_party/googletest EXCLUDE_FROM_ALL)

    add_executable(tests
        tests/main.cpp
        tests/board/board_fen.test.cpp
        tests/board/board_move.test.cpp
        tests/board/board_representation.test.cpp
        tests/board/board_rules.test.cpp
        tests/board/board_see.test.cpp
        tests/board/notation.test.cpp
        tests/cli/cli.test.cpp
        tests/core/attacks.test.cpp
        tests/core/attacks_sliding.test.cpp
        tests/core/bitboard.test.cpp
        tests/core/move.test.cpp
        tests/core/move_geometry.test.cpp
        tests/core/notation.test.cpp
        tests/core/piece.test.cpp
        tests/core/square.test.cpp
        tests/eval/nnue.test.cpp
        tests/eval/nnue_network.test.cpp
        tests/eval/nnue_reference.test.cpp
        tests/movegen/generator.test.cpp
        tests/movegen/moves.test.cpp
        tests/movegen/perft.test.cpp
        tests/search/history.test.cpp
        tests/search/instrumentation.test.cpp
        tests/search/limits.test.cpp
        tests/search/parameters.test.cpp
        tests/search/pruning.test.cpp
        tests/search/pv.test.cpp
        tests/search/quiescence.test.cpp
        tests/search/root_search.test.cpp
        tests/search/search.test.cpp
        tests/search/thread_pool.test.cpp
        tests/search/time_manager.test.cpp
        tests/search/tt.test.cpp
        tests/search/tt_clock.test.cpp
        tests/search/worker.test.cpp
        tests/uci/engine.test.cpp
        tests/uci/engine_options.test.cpp
        tests/uci/engine_position.test.cpp
        tests/uci/engine_search.test.cpp
        tests/uci/options.test.cpp
        tests/uci/writer.test.cpp
    )

    target_include_directories(tests PRIVATE tests)
    target_link_libraries(tests PRIVATE latrunculi_lib GTest::gtest)
    add_test(NAME unit_tests COMMAND tests)

    add_executable(latrunculi-stress tests/stress/randomized.test.cpp)
    target_include_directories(latrunculi-stress PRIVATE tests)
    target_link_libraries(latrunculi-stress PRIVATE latrunculi_lib GTest::gtest)
    add_test(NAME randomized_stress COMMAND latrunculi-stress)
    set_tests_properties(unit_tests randomized_stress PROPERTIES TIMEOUT 600)
endif()
