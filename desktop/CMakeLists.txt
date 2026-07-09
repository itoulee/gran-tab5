cmake_minimum_required(VERSION 3.16)
project(tab5_fm1_desktop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SHARED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../shared)

add_executable(fm1_desktop
  src/main.cpp
  ${SHARED_DIR}/src/engine.cpp
  ${SHARED_DIR}/src/algorithms.cpp
)

target_include_directories(fm1_desktop PRIVATE
  ${SHARED_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}
)

if(WIN32)
  target_compile_definitions(fm1_desktop PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(fm1_desktop PRIVATE user32 gdi32 winmm ole32)
endif()

if(MSVC)
  target_compile_options(fm1_desktop PRIVATE /W3 /O2)
else()
  target_compile_options(fm1_desktop PRIVATE -O2 -Wall)
endif()
