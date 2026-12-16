# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.21)

# Runtime estático no MSVC: o executável não depende do Visual C++ Redistributable.
# Precisa vir antes de project().
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Só a base: o terceiro número é o de commits, posto por cmake/Versao.cmake.
# O segundo acompanha a etapa do PLANO.md; 1.0 é a versão 1 completa.
project(Fasor VERSION 0.10 LANGUAGES C CXX)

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
if(POLICY CMP0135) # CMake 3.24+: data de extração nos arquivos do .zip
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(sqlite
    URL https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip
    URL_HASH SHA3_256=d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214
)
FetchContent_MakeAvailable(sqlite)
add_library(sqlite3 STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3 SYSTEM PUBLIC ${sqlite_SOURCE_DIR})
target_compile_definitions(sqlite3 PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_DEFAULT_MEMSTATUS=0)

find_package(Threads REQUIRED)

set(FASOR_GERADOS ${CMAKE_BINARY_DIR}/gerados)
find_package(Git QUIET)
add_custom_target(fasor_versao
    COMMAND ${CMAKE_COMMAND} -DBASE=${PROJECT_VERSION} -DFONTES=${CMAKE_SOURCE_DIR} -DGIT=${GIT_EXECUTABLE}
        -DSAIDA=${FASOR_GERADOS}/Versao.h -P ${CMAKE_SOURCE_DIR}/cmake/Versao.cmake
    BYPRODUCTS ${FASOR_GERADOS}/Versao.h
    COMMENT "Versão a partir do Git" VERBATIM)

add_library(fasor_nucleo STATIC
    src/rede/TcpClient.cpp
    src/modbus/ModbusClient.cpp
    src/cck/CckClient.cpp
    src/cck/MassMemory.cpp
    src/cck/MemoryDownload.cpp
    src/cck/MemoryStats.cpp
    src/medidor/RegisterMap.cpp
    src/medidor/MeterReader.cpp
    src/medidor/MeterWorker.cpp
    src/medidor/PolarityWatch.cpp
    src/medidor/RecentReadings.cpp
    src/medidor/TransformerRatio.cpp
    src/medidor/VoltageLimits.cpp
    src/medidor/VoltageWatch.cpp
    src/app/Alarm.cpp
    src/app/Config.cpp
    src/app/Format.cpp
    src/app/KeepAwake.cpp
    src/app/MeterService.cpp
    src/app/Paths.cpp
    src/app/Report.cpp
    src/app/Version.cpp
    src/consumo/ConsumptionLog.cpp
    src/consumo/LocalTime.cpp
    src/dados/Database.cpp
    src/dados/Store.cpp
    src/datalog/Datalog.cpp
    src/datalog/DatalogStore.cpp
    src/datalog/WindowStats.cpp
)
target_include_directories(fasor_nucleo PUBLIC src PRIVATE ${FASOR_GERADOS})
add_dependencies(fasor_nucleo fasor_versao)
target_link_libraries(fasor_nucleo PUBLIC yaml-cpp::yaml-cpp Threads::Threads PRIVATE sqlite3)
if(WIN32)
    target_compile_definitions(fasor_nucleo PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(fasor_nucleo PUBLIC ws2_32)
endif()
if(MSVC)
    target_compile_options(fasor_nucleo PUBLIC /utf-8 /permissive-)
    target_compile_options(fasor_nucleo PRIVATE /W4)
    target_compile_definitions(fasor_nucleo PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(fasor_nucleo PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Leitor de linha de comando: testa um medidor sem a interface
add_executable(fasor-cli src/cli/main.cpp)
target_link_libraries(fasor-cli PRIVATE fasor_nucleo)

# Interface gráfica: GLFW + OpenGL 3, o mesmo código no Windows e no Linux
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG d9d6f0f1f967807ffade6598ea9a631ebaf37a56 # 3.5.1
)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG 1ddd7ee13d12cf2663ca175141e38398fab39711 # 1.93.1
)
FetchContent_Declare(implot
    GIT_REPOSITORY https://github.com/epezent/implot.git
    GIT_TAG 819f200639455a58b6b3d4156b70e4271aeb2d00 # 1.1
)
FetchContent_MakeAvailable(glfw imgui implot)
set(OpenGL_GL_PREFERENCE LEGACY) # no Linux, a libGL.so.1: está em mais instalações que a libOpenGL.so.0
find_package(OpenGL REQUIRED)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${implot_SOURCE_DIR})
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

# A fonte vai dentro do executável, para não depender de mais um arquivo
if(NOT EXISTS ${FASOR_GERADOS}/RobotoMedium.h)
    file(READ ${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf FONTE HEX)
    string(REGEX REPLACE "(..)" "0x\\1," FONTE "${FONTE}")
    file(WRITE ${FASOR_GERADOS}/RobotoMedium.h
        "#pragma once\ninline constexpr unsigned char kRobotoMedium[] = {${FONTE}};\n")
endif()

# Ícone da janela, embutido. No Windows, o do executável vem do fasor.rc.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS recursos/icone64.rgba)
file(READ recursos/icone64.rgba ICONE HEX)
string(REGEX REPLACE "(..)" "0x\\1," ICONE "${ICONE}")
file(CONFIGURE OUTPUT ${FASOR_GERADOS}/Icone64.h
    CONTENT "#pragma once\ninline constexpr unsigned char kIcone64[] = {${ICONE}};\n")

add_library(fasor_ui STATIC
    src/ui/AboutView.cpp
    src/ui/AlertsView.cpp
    src/ui/App.cpp
    src/ui/ConsumptionView.cpp
    src/ui/DatalogView.cpp
    src/ui/HistoryView.cpp
    src/ui/LiveChartView.cpp
    src/ui/MeterDetail.cpp
    src/ui/MeterForm.cpp
    src/ui/MeterList.cpp
    src/ui/MonthlyChart.cpp
    src/ui/Quantities.cpp
    src/ui/Theme.cpp
    src/ui/TimePlot.cpp
    src/ui/Window.cpp
)
target_include_directories(fasor_ui PRIVATE ${FASOR_GERADOS})
target_link_libraries(fasor_ui PUBLIC fasor_nucleo imgui)
if(MSVC)
    target_compile_options(fasor_ui PRIVATE /W4)
else()
    target_compile_options(fasor_ui PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(fasor src/ui/main.cpp)
target_link_libraries(fasor PRIVATE fasor_ui)
if(WIN32)
    enable_language(RC)
    target_sources(fasor PRIVATE recursos/fasor.rc)
    target_include_directories(fasor PRIVATE ${FASOR_GERADOS} recursos)
    set_property(SOURCE recursos/fasor.rc APPEND PROPERTY OBJECT_DEPENDS ${FASOR_GERADOS}/Versao.h)
endif()
if(MSVC)
    # Aplicativo de janela, sem console, mas com main() comum
    set_target_properties(fasor PROPERTIES WIN32_EXECUTABLE ON)
    target_link_options(fasor PRIVATE /ENTRY:mainCRTStartup)
endif()
add_custom_command(TARGET fasor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/mapas $<TARGET_FILE_DIR:fasor>/mapas)

if(UNIX) # para não depender da versão do GCC de quem usa
    target_link_options(fasor PRIVATE -static-libstdc++ -static-libgcc $<$<CONFIG:Release>:-s>)
endif()

add_custom_target(pacote
    COMMAND ${CMAKE_COMMAND} -DVERSAO_H=${FASOR_GERADOS}/Versao.h -DEXECUTAVEL=$<TARGET_FILE:fasor> -DFONTES=${CMAKE_SOURCE_DIR}
        -DSAIDA=${CMAKE_BINARY_DIR}/pacotes -DWINDOWS=$<BOOL:${WIN32}> -DIMGUI=${imgui_SOURCE_DIR} -DIMPLOT=${implot_SOURCE_DIR}
        -DGLFW=${glfw_SOURCE_DIR} -DYAML=${yaml-cpp_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/Pacote.cmake
    COMMENT "Pacote para distribuir" VERBATIM)
add_dependencies(pacote fasor)

if(FASOR_TESTES)
    add_executable(fasor-roteiro tools/ui_roteiro.cpp)
    target_link_libraries(fasor-roteiro PRIVATE fasor_ui)

    enable_testing()
    FetchContent_Declare(doctest
        GIT_REPOSITORY https://github.com/doctest/doctest.git
        GIT_TAG 2d0a9359a60c51affe2a9bebb1be1dca47868151 # 2.5.3
    )
    FetchContent_MakeAvailable(doctest)

    add_executable(fasor-testes tests/test_main.cpp tests/test_register_map.cpp tests/test_app.cpp tests/test_consumo.cpp tests/test_dados.cpp tests/test_cck.cpp tests/test_datalog.cpp tests/test_tensao.cpp)
    target_link_libraries(fasor-testes PRIVATE fasor_nucleo doctest::doctest)
    target_compile_definitions(fasor-testes PRIVATE FASOR_MAPAS="${CMAKE_SOURCE_DIR}/mapas")
    add_test(NAME unidade COMMAND fasor-testes)

    add_executable(fasor-monitor tests/monitor.cpp)
    target_link_libraries(fasor-monitor PRIVATE fasor_nucleo)

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME simulador
            COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tests/test_simulador.py" $<TARGET_FILE:fasor-cli> $<TARGET_FILE:fasor-monitor>)
    endif()
endif()
