cmake_minimum_required(VERSION 3.16)
project(tab5_gran_desktop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SHARED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../shared)

set(GRAN_SOURCES
  ${SHARED_DIR}/src/engine.cpp
  ${SHARED_DIR}/src/buffers.cpp
  ${SHARED_DIR}/src/presets.cpp
)

add_executable(gran_desktop WIN32
  src/main.cpp
  ${GRAN_SOURCES}
)

target_include_directories(gran_desktop PRIVATE
  ${SHARED_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}
)

if(WIN32)
  target_compile_definitions(gran_desktop PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gran_desktop PRIVATE user32 gdi32 winmm ole32)
endif()

if(MSVC)
  target_compile_options(gran_desktop PRIVATE /W3 /O2 /utf-8)
else()
  target_compile_options(gran_desktop PRIVATE -O2 -Wall)
endif()

add_executable(gran_smoke
  src/smoke_test.cpp
  ${GRAN_SOURCES}
)
target_include_directories(gran_smoke PRIVATE ${SHARED_DIR}/include)
if(WIN32)
  target_compile_definitions(gran_smoke PRIVATE NOMINMAX)
endif()
if(MSVC)
  target_compile_options(gran_smoke PRIVATE /utf-8)
endif()
