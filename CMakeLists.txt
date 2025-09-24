cmake_minimum_required(VERSION 3.16)
project(LogBench)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 编译器特定的优化选项
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -O3")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4 /O2")
endif()

# 头文件目录
include_directories(src)

# 查找线程库
find_package(Threads REQUIRED)

# 创建基准测试可执行文件
add_executable(benchmark_logger
    src/benchmark_logger.cpp
)

target_link_libraries(benchmark_logger 
    Threads::Threads
)