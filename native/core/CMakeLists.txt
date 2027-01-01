cmake_minimum_required(VERSION 3.22)
project(smart2k_core C)

option(SMART2K_BUILD_JNI "Compile Android JNI wrapper into libsmart2k_core.so" ON)

set(SMART2K_CORE_SOURCES
    smart2k_core.c
)

if(SMART2K_BUILD_JNI AND ANDROID)
    list(APPEND SMART2K_CORE_SOURCES jni/smart2k_jni.c)
endif()

add_library(smart2k_core SHARED ${SMART2K_CORE_SOURCES})

set_target_properties(smart2k_core PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_VISIBILITY_PRESET hidden
    OUTPUT_NAME "smart2k_core"
)

target_include_directories(smart2k_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(smart2k_core PRIVATE -Wall -Wextra -Werror -O2 -fPIC)

if(ANDROID)
    target_link_options(smart2k_core PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(smart2k_core PRIVATE Threads::Threads)
endif()
