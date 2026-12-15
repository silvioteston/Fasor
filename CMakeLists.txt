cmake_minimum_required(VERSION 3.21)

# Runtime estático no MSVC: o executável não depende do Visual C++ Redistributable.
# Precisa vir antes de project().
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(Fasor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(FASOR_TESTES "Compila os testes" ON)

# Dependências baixadas pelo próprio CMake, fixadas por commit
include(FetchContent)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(YAML_MSVC_SHARED_RT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(yaml-cpp
    GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
    GIT_TAG 56e3bb550c91fd7005566f19c079cb7a503223cf # 0.9.0
)
FetchContent_MakeAvailable(yaml-cpp)

find_package(Threads REQUIRED)

add_library(fasor_nucleo STATIC
    src/modbus/ModbusClient.cpp
    src/medidor/RegisterMap.cpp
    src/medidor/MeterReader.cpp
)
target_include_directories(fasor_nucleo PUBLIC src)
target_link_libraries(fasor_nucleo PUBLIC yaml-cpp::yaml-cpp Threads::Threads)
if(WIN32)
    target_compile_definitions(fasor_nucleo PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(fasor_nucleo PUBLIC ws2_32)
endif()
if(MSVC)
    target_compile_options(fasor_nucleo PUBLIC /utf-8 /permissive-)
    target_compile_options(fasor_nucleo PRIVATE /W4)
else()
    target_compile_options(fasor_nucleo PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Leitor de linha de comando: testa um medidor sem a interface
add_executable(fasor-cli src/cli/main.cpp)
target_link_libraries(fasor-cli PRIVATE fasor_nucleo)

if(FASOR_TESTES)
    enable_testing()
    FetchContent_Declare(doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG 2d0a9359a60c51affe2a9bebb1be1dca47868151 # 2.5.3
    )
    FetchContent_MakeAvailable(doctest)

    add_executable(fasor-testes tests/test_main.cpp tests/test_register_map.cpp)
    target_link_libraries(fasor-testes PRIVATE fasor_nucleo doctest::doctest)
    target_compile_definitions(fasor-testes PRIVATE FASOR_MAPAS="${CMAKE_SOURCE_DIR}/mapas")
    add_test(NAME unidade COMMAND fasor-testes)

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME simulador
            COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tests/test_simulador.py" $<TARGET_FILE:fasor-cli>)
    endif()
endif()
