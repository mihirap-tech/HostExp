cmake_minimum_required(VERSION 3.16)
project(HostExp CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(PostgreSQL REQUIRED)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
add_executable(hostexp ${SOURCES})

target_include_directories(hostexp PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
  ${PostgreSQL_INCLUDE_DIRS}
)

target_link_libraries(hostexp PRIVATE
  PostgreSQL::PostgreSQL
  Threads::Threads
)

if(WIN32)
  target_link_libraries(hostexp PRIVATE ws2_32)
  target_compile_definitions(hostexp PRIVATE _WIN32_WINNT=0x0A00)
endif()
