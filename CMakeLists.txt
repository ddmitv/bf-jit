cmake_minimum_required(VERSION 4.0 FATAL_ERROR)

project(bf-jit VERSION 0.0.0 LANGUAGES CXX)

function(util_add_warnings target)
    if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        set(compiler_opts /Wall /permissive- /wd4820 /wd4514 /wd5045 /wd5039 /wd4625 /wd4626 /wd5027 /wd4710 /wd4711)
    else()
        set(compiler_opts
            -Wall -Wextra -Wpedantic -Wunused -Wold-style-cast -Wshadow -Wcast-align -Wconversion -Wcast-qual -Wctor-dtor-privacy -Winit-self
            -Woverloaded-virtual -Wsign-conversion -Wsign-promo -Wstrict-overflow=5)
    endif()
    target_compile_options(${target} PRIVATE ${compiler_opts})
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR TRUE LINK_WARNING_AS_ERROR TRUE)
endfunction()

set(CMAKE_CXX_SCAN_FOR_MODULES FALSE)

add_library(bf-jit
    "src/bf-jit.cpp"
    "include/bf-jit.hpp"
)
target_include_directories(bf-jit PUBLIC "include/")
target_compile_features(bf-jit PUBLIC cxx_std_20)
set_target_properties(bf-jit PROPERTIES
    CXX_STANDARD_REQUIRED TRUE
    CXX_EXTENSIONS FALSE
)
util_add_warnings(bf-jit)

add_subdirectory(test)
add_subdirectory(cli)
