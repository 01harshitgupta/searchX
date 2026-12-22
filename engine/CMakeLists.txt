cmake_minimum_required(VERSION 3.20)
project(SearchXEngine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(searchx_core INTERFACE)
target_include_directories(searchx_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
    target_compile_options(searchx_core INTERFACE /W4 /permissive-)
else()
    target_compile_options(searchx_core INTERFACE -Wall -Wextra -Wpedantic -Wconversion)
endif()

# Workaround for WinLibs GCC on Windows when installed under a path with spaces
# (e.g. C:\Users\First Last\...): unquoted default-manifest.o%s breaks ld.exe.
if(MINGW AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/winlibs_fix.specs")
    target_link_options(searchx_core INTERFACE "-specs=${CMAKE_CURRENT_SOURCE_DIR}/cmake/winlibs_fix.specs")
endif()

# Phase 1: Production query/autocomplete CLI + persistent loopback daemon
add_executable(searchx_engine src/main.cpp)
target_link_libraries(searchx_engine PRIVATE searchx_core)
if(WIN32)
    target_link_libraries(searchx_engine PRIVATE ws2_32)
endif()

# Phase 2, 3 & 4: Crawler, Indexer & PageRank CLIs (PostgreSQL libpq)
set(PG_ROOT "C:/Program Files/PostgreSQL/19" CACHE PATH "PostgreSQL installation root")
if(WIN32 AND EXISTS "${PG_ROOT}/include/libpq-fe.h")
    add_executable(searchx_crawler src/crawler_main.cpp)
    target_link_libraries(searchx_crawler PRIVATE searchx_core winhttp ws2_32)
    target_include_directories(searchx_crawler PRIVATE "${PG_ROOT}/include")

    add_executable(searchx_indexer src/indexer_main.cpp)
    target_link_libraries(searchx_indexer PRIVATE searchx_core)
    target_include_directories(searchx_indexer PRIVATE "${PG_ROOT}/include")

    add_executable(searchx_pagerank src/pagerank_main.cpp)
    target_link_libraries(searchx_pagerank PRIVATE searchx_core)
    target_include_directories(searchx_pagerank PRIVATE "${PG_ROOT}/include")

    if(MINGW)
        target_link_directories(searchx_crawler PRIVATE "${PG_ROOT}/bin")
        target_link_libraries(searchx_crawler PRIVATE pq)
        target_link_directories(searchx_indexer PRIVATE "${PG_ROOT}/bin")
        target_link_libraries(searchx_indexer PRIVATE pq)
        target_link_directories(searchx_pagerank PRIVATE "${PG_ROOT}/bin")
        target_link_libraries(searchx_pagerank PRIVATE pq)
    else()
        target_link_directories(searchx_crawler PRIVATE "${PG_ROOT}/lib")
        target_link_libraries(searchx_crawler PRIVATE libpq)
        target_link_directories(searchx_indexer PRIVATE "${PG_ROOT}/lib")
        target_link_libraries(searchx_indexer PRIVATE libpq)
        target_link_directories(searchx_pagerank PRIVATE "${PG_ROOT}/lib")
        target_link_libraries(searchx_pagerank PRIVATE libpq)
    endif()
endif()

# Standalone unit tests (isolated from production binaries)
enable_testing()

add_executable(test_phase1 tests/test_phase1.cpp)
target_link_libraries(test_phase1 PRIVATE searchx_core)
add_test(NAME Phase1CoreTests COMMAND test_phase1)

add_executable(test_phase2 tests/test_phase2.cpp)
target_link_libraries(test_phase2 PRIVATE searchx_core)
add_test(NAME Phase2ParserTests COMMAND test_phase2)

add_executable(test_phase3 tests/test_phase3.cpp)
target_link_libraries(test_phase3 PRIVATE searchx_core)
add_test(NAME Phase3BM25Tests COMMAND test_phase3)

add_executable(test_phase4 tests/test_phase4.cpp)
target_link_libraries(test_phase4 PRIVATE searchx_core)
add_test(NAME Phase4PageRankTests COMMAND test_phase4)

add_executable(test_security tests/test_security.cpp)
target_link_libraries(test_security PRIVATE searchx_core)
if(WIN32)
    target_link_libraries(test_security PRIVATE ws2_32)
endif()
add_test(NAME SecurityTests COMMAND test_security)

add_executable(test_search_quality tests/test_search_quality.cpp)
target_link_libraries(test_search_quality PRIVATE searchx_core)
add_test(NAME SearchQualityTests COMMAND test_search_quality)

add_executable(searchx_eval src/eval_main.cpp)
target_link_libraries(searchx_eval PRIVATE searchx_core)
add_test(NAME EvalBenchmark COMMAND searchx_eval)

add_executable(test_index_v4 tests/test_index_v4.cpp)
target_link_libraries(test_index_v4 PRIVATE searchx_core)
add_test(NAME IndexV4Tests COMMAND test_index_v4)
