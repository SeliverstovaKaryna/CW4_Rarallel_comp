cmake_minimum_required(VERSION 3.16)
project(CW_Parallel_Computing)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Bin)

set(DATA_PATH "${CMAKE_SOURCE_DIR}/Data")
add_compile_definitions(DEFAULT_DATA_DIR_PATH="${DATA_PATH}")

include(FetchContent)

FetchContent_Declare(
        json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)

FetchContent_Declare(
        Crow
        GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
        GIT_TAG v1.2.0
)

FetchContent_Declare(
        httplib
        GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
        GIT_TAG v0.18.3
)

FetchContent_MakeAvailable(json Crow httplib)

include_directories(${CMAKE_SOURCE_DIR}/ThirdParty)

add_executable(search_server
        Src/Server/main.cpp
        Src/Server/SearchServer.cpp Src/Server/SearchServer.h
        Src/Server/Document.cpp Src/Server/Document.h
        Src/Server/DocumentReader.cpp Src/Server/DocumentReader.h
        Src/Server/InvertedIndex.cpp Src/Server/InvertedIndex.h
        Src/Server/ThreadPool.cpp Src/Server/ThreadPool.h
        Src/Server/OllamaClient.cpp Src/Server/OllamaClient.h
)

target_link_libraries(search_server PRIVATE
        pthread
        Crow::Crow
        nlohmann_json::nlohmann_json
        httplib::httplib
)

add_executable(search_client
        Src/Cli/main.cpp
        Src/Cli/CliClient.cpp
        Src/Cli/CliClient.h
)

target_link_libraries(search_client PRIVATE
        pthread
        nlohmann_json::nlohmann_json
        httplib::httplib
)

set_target_properties(search_client PROPERTIES OUTPUT_NAME "search")