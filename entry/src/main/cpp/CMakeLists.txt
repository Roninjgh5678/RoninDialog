# 最低 CMake 版本（原有保留）
cmake_minimum_required(VERSION 3.5.0)
project(githubcppHttp)

# ✨ 新增：设置 C++ 标准为 C++11（cpp-httplib 依赖 C++11+）
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 原有：NAPI 相关路径（保留）
set(NATIVERENDER_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR})
if(DEFINED PACKAGE_FIND_FILE)
    include(${PACKAGE_FIND_FILE})
endif()

# ✨ 新增：添加 cpp-httplib 的头文件路径（因为 httplib.h 在当前 cpp 目录）
# ${CMAKE_CURRENT_SOURCE_DIR} 就是 src/main/cpp 目录
include_directories(
    ${NATIVERENDER_ROOT_PATH}
    ${NATIVERENDER_ROOT_PATH}/include
    ${CMAKE_CURRENT_SOURCE_DIR}  # 让编译器找到 httplib.h
)

# 原有：生成 entry 动态库（保留，新增下载源码到源文件列表）
# 源文件：napi_init.cpp（原有）+ 后续可新增下载相关 cpp（当前暂用 napi_init.cpp 承载）
add_library(entry SHARED
    napi_init.cpp
)

# ✨ 修改：链接依赖库（修正网络库名称）
# 1. 鸿蒙 NAPI 核心库（原有保留）
# 2. 鸿蒙网络库（使用正确的库名称）
# 3. 鸿蒙日志库（可选，方便调试下载过程）
target_link_libraries(entry PUBLIC
    ace_napi.z.so             # 修正：去掉 lib 前缀
    hilog_ndk.z.so            # 修正：去掉 lib 前缀
    # 网络相关功能由系统默认提供，不需要显式链接
)

# ✨ 新增：设置库输出路径（可选，方便找到生成的 libentry.so）
set_target_properties(entry PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/lib
)