# DataCore: modelo de valores (KValue), arena con handles, estructuras,
# heap compartido y canales. Ver docs/datacore-plan.md.
cmake_minimum_required(VERSION 3.16)
project(DataCore C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)   # gnu11: __builtin_*, typeof, rangos en switch

find_package(Threads REQUIRED)

# --- Modelo de valores (5.5) -------------------------------------------------
set(KINTSUGI_VALUE_MODEL "KV64" CACHE STRING "Modelo de valores: KV64 o ID32")
set_property(CACHE KINTSUGI_VALUE_MODEL PROPERTY STRINGS KV64 ID32)
if(NOT KINTSUGI_VALUE_MODEL MATCHES "^(KV64|ID32)$")
    message(FATAL_ERROR
        "KINTSUGI_VALUE_MODEL='${KINTSUGI_VALUE_MODEL}' no es válido. Usa KV64 o ID32.")
endif()
if(KINTSUGI_VALUE_MODEL STREQUAL "ID32")
    message(FATAL_ERROR
        "KINTSUGI_VALUE_MODEL=ID32 todavía no está implementado (fase 16 del plan). Usa KV64.")
endif()
message(STATUS "DataCore: modelo de valores ${KINTSUGI_VALUE_MODEL}")

set(DATACORE_SOURCES
    src/logging.c
    src/hash.c
    src/kvalue.c
    src/numbers.c
    src/arena.c
    src/types.c
    src/refcount.c
    src/values.c
    src/array.c
    src/table.c
    src/tree.c
    src/dict.c
    src/shared.c
    src/channel.c
    src/buffer.c
    src/serializer.c
    src/print.c
)

add_library(DataCore STATIC ${DATACORE_SOURCES})
set_target_properties(DataCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(DataCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(DataCore
    PUBLIC  KINTSUGI_VALUE_MODEL_${KINTSUGI_VALUE_MODEL}=1
    PRIVATE _GNU_SOURCE)
target_link_libraries(DataCore PUBLIC Threads::Threads)

# Modo caos (fase 15): sched_yield() al azar en las secciones críticas.
option(DC_CHAOS "Ceder la CPU al azar dentro de las secciones críticas (tests)" OFF)
if(DC_CHAOS)
    target_compile_definitions(DataCore PRIVATE DC_CHAOS=1)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(DataCore PRIVATE -Wall -Wextra
        -Werror=implicit-function-declaration -Wno-unused-parameter)
endif()

# --- Tests -------------------------------------------------------------------
include(CTest)   # define BUILD_TESTING (ON por defecto) y llama enable_testing()
if(BUILD_TESTING)
    add_subdirectory(test)
endif()
