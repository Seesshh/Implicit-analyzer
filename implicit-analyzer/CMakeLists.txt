#===============================================================================
# Implicit Conversion Hazard Analyzer for C/C++
# CMake build configuration
#
# This build script is designed to work with Homebrew LLVM on both Apple Silicon
# and Intel macOS, as well as system LLVM installations on Ubuntu/Linux.
#===============================================================================

cmake_minimum_required(VERSION 3.13.4)
project(implicit-analyzer C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Force colored output and useful warnings.
add_compile_options(-Wall -Wextra -Wno-unused-parameter -fno-rtti)

#-------------------------------------------------------------------------------
# Locate LLVM / Clang
#
# We try to be helpful to macOS users by automatically picking the right
# Homebrew prefix.  Users may override by passing
#    -DLLVM_DIR=/path/to/llvm/lib/cmake/llvm
#    -DClang_DIR=/path/to/clang/lib/cmake/clang
#-------------------------------------------------------------------------------
if(NOT DEFINED LLVM_DIR AND APPLE)
    if(EXISTS "/opt/homebrew/opt/llvm/lib/cmake/llvm")
        # Apple Silicon
        set(LLVM_DIR "/opt/homebrew/opt/llvm/lib/cmake/llvm")
        set(Clang_DIR "/opt/homebrew/opt/llvm/lib/cmake/clang")
    elseif(EXISTS "/usr/local/opt/llvm/lib/cmake/llvm")
        # Intel Mac
        set(LLVM_DIR "/usr/local/opt/llvm/lib/cmake/llvm")
        set(Clang_DIR "/usr/local/opt/llvm/lib/cmake/clang")
    endif()
endif()

find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")
message(STATUS "Using LLVMConfig.cmake in: ${LLVM_DIR}")
message(STATUS "Using ClangConfig.cmake in: ${Clang_DIR}")

include_directories(SYSTEM ${LLVM_INCLUDE_DIRS})
include_directories(SYSTEM ${CLANG_INCLUDE_DIRS})
add_definitions(${LLVM_DEFINITIONS})

# Disable RTTI to match LLVM's build (otherwise linker errors abound).
if(NOT LLVM_ENABLE_RTTI)
    add_compile_options(-fno-rtti)
endif()

#-------------------------------------------------------------------------------
# Our headers
#-------------------------------------------------------------------------------
include_directories(${CMAKE_SOURCE_DIR}/include)

#-------------------------------------------------------------------------------
# Sources
#-------------------------------------------------------------------------------
set(ANALYZER_SOURCES
    src/main.cpp
    src/ConversionVisitor.cpp
    src/RiskModel.cpp
    src/ContextAnalyzer.cpp
    src/Diagnostics.cpp
    src/JsonReporter.cpp
    src/FixSuggestions.cpp
)

add_executable(implicit-analyzer ${ANALYZER_SOURCES})

#-------------------------------------------------------------------------------
# Link Clang/LLVM libraries.
#
# We use the high-level Clang component libraries provided by the package.
#-------------------------------------------------------------------------------
target_link_libraries(implicit-analyzer
    PRIVATE
        clangTooling
        clangFrontend
        clangSerialization
        clangAST
        clangASTMatchers
        clangBasic
        clangLex
        clangDriver
        clangParse
        clangSema
        clangEdit
        clangAnalysis
        clangRewrite
)

# On macOS Homebrew installs, the runtime loader sometimes can't find libLLVM*.
if(APPLE)
    set_target_properties(implicit-analyzer PROPERTIES
        BUILD_RPATH   "${LLVM_LIBRARY_DIR}"
        INSTALL_RPATH "${LLVM_LIBRARY_DIR}"
    )
endif()

#-------------------------------------------------------------------------------
# Install
#-------------------------------------------------------------------------------
install(TARGETS implicit-analyzer RUNTIME DESTINATION bin)

message(STATUS "implicit-analyzer configured.")
message(STATUS "  Build with:   cmake --build .")
message(STATUS "  Run with:     ./implicit-analyzer ../examples/dangerous.cpp --")
