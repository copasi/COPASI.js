cmake_minimum_required(VERSION 3.15)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt")

    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" VersionString NEWLINE_CONSUME)
    string(STRIP "${VersionString}" VersionString)
    set(COPASIJS_DOTTED_VERSION ${VersionString})
    string(REPLACE "." ";" VersionString "${VersionString}" )
    string(REPLACE "-" ";" VersionString "${VersionString}" )
    list(LENGTH VersionString versionLength)
    list(GET VersionString 0 COPASIJS_VERSION_MAJOR )
    list(GET VersionString 1 COPASIJS_VERSION_MINOR )
    list(GET VersionString 2 COPASIJS_VERSION_PATCH )

    if(${versionLength} GREATER 3)
        list(GET VersionString 3 COPASIJS_VERSION_RELEASE )
    endif()

endif()

# version number needs to be calculated correctly
MATH(EXPR COPASIJS_VERSION_NUMERIC "${COPASIJS_VERSION_MAJOR} * 10000 + ${COPASIJS_VERSION_MINOR} * 100 + ${COPASIJS_VERSION_PATCH}" )


project(copasijs LANGUAGES CXX VERSION ${COPASIJS_DOTTED_VERSION})

enable_testing()

set(CMAKE_CXX_STANDARD 20)

# Specify directory with dependencies
set(COPASIJS_DEPENDENCY_DIR "dependencies" CACHE PATH "Directory with dependencies")

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/CMakeModules")
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${COPASIJS_DEPENDENCY_DIR}/share/copasi/CMakeModules")

find_package(LibCOPASISE REQUIRED)

# Add library target
if (EMSCRIPTEN)
option(COPASIJS_INCLUDE_EXAMPLE_FILES "Include example files in the build" OFF)
option(COPASIJS_SINGLE_FILE "Build single js (on) or js + wasm (if off)" OFF)
option(COPASIJS_EXPORT_ES6 "Emit an ES module default export of createCpsModule" OFF)
set (COPASIJS_ENVIRONMENT "web" CACHE STRING "Environment for which to build one of: web, node")

# Only Emscripten runtime helpers belong in EXPORTED_RUNTIME_METHODS.
# The COPASI API itself is exposed through embind in src/copasijs.cpp.
set (EXPORTED_RUNTIME_METHODS "ccall,cwrap,FS")
set (PRELOAD_FILE)
set (DATA_FILE)
if (COPASIJS_INCLUDE_EXAMPLE_FILES)
  set (EXPORTED_RUNTIME_METHODS "${EXPORTED_RUNTIME_METHODS},FS")
  set (PRELOAD_FILE "--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/example_files@/")
  set (DATA_FILE "${CMAKE_CURRENT_BINARY_DIR}/copasijs.data") 
endif ()

add_executable(copasijs src/copasijs.cpp src/copasijs.h src/)

target_link_libraries(copasijs PUBLIC embind)
set(CMAKE_EXECUTABLE_SUFFIX ".js")

# Optimization and debug info come from CMAKE_BUILD_TYPE (CMake's per-config
# flags also reach the link): Release -O3, MinSizeRel -Os, RelWithDebInfo
# -O2 -g, Debug -g (no optimization). Without a build type nothing would be
# optimized, so default to Release.
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Native WASM exceptions: about 2x faster than the JS-emulated -fexceptions.
# All linked WASM code must use the same model, so COPASI
# and its dependencies have to be built with -fwasm-exceptions as well (see
# .github/workflows/emscripten.yml). Needs Node 17+ / browsers from 2022.
set(COPASIJS_OPT_FLAGS "-fwasm-exceptions")
set(COPASIJS_COMPILE_FLAGS)
set(COPASIJS_LINK_FLAGS)

# Emscripten runtime assertions cost ~30% of run time, so they are off in
# Release and MinSizeRel. AUTO turns them on for Debug and RelWithDebInfo.
set(COPASIJS_ASSERTIONS "AUTO" CACHE STRING "Emscripten runtime assertions (-sASSERTIONS): AUTO, ON or OFF")
set_property(CACHE COPASIJS_ASSERTIONS PROPERTY STRINGS AUTO ON OFF)
if (COPASIJS_ASSERTIONS STREQUAL "AUTO")
  if (CMAKE_BUILD_TYPE MATCHES "^(Debug|RelWithDebInfo)$")
    set(_copasijs_assertions ON)
  else()
    set(_copasijs_assertions OFF)
  endif()
else()
  set(_copasijs_assertions ${COPASIJS_ASSERTIONS})
endif()
if (_copasijs_assertions)
  string(APPEND COPASIJS_LINK_FLAGS " -sASSERTIONS")
endif()

set (WASM_FILE)
if (COPASIJS_SINGLE_FILE)
set (SINGLE_FILE "-sSINGLE_FILE=1 ")
else()
set (WASM_FILE ${CMAKE_CURRENT_BINARY_DIR}/copasijs.wasm)
set (SINGLE_FILE "-sSINGLE_FILE=0 ")
endif()

option(COPASJS_EXCEPTION_DEBUG "print stack trace on exception throw" OFF)
if (COPASJS_EXCEPTION_DEBUG)
string(APPEND COPASIJS_COMPILE_FLAGS " -DCOPASIJS_EXCEPTION_DEBUG")
string(APPEND COPASIJS_LINK_FLAGS " -Wl,--wrap=__cxa_throw")
endif()

set(EXPORT_ES6_FLAG "")
if (COPASIJS_EXPORT_ES6)
  set(EXPORT_ES6_FLAG "-sEXPORT_ES6=1")
endif()

set_target_properties(copasijs PROPERTIES COMPILE_FLAGS "${COPASIJS_OPT_FLAGS} ${COPASIJS_COMPILE_FLAGS}")
set_target_properties(copasijs PROPERTIES LINK_FLAGS    "${COPASIJS_OPT_FLAGS} ${COPASIJS_LINK_FLAGS} -s ALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=65536000 -sMAXIMUM_MEMORY=2GB -m32 -s WASM_BIGINT=0 -sENVIRONMENT=${COPASIJS_ENVIRONMENT} ${SINGLE_FILE} -s WASM=1 -sMODULARIZE=1 -s 'EXPORT_NAME=createCpsModule' ${EXPORT_ES6_FLAG} --no-entry ${PRELOAD_FILE} -sEXPORTED_RUNTIME_METHODS=${EXPORTED_RUNTIME_METHODS}")

install(
  FILES 
    ${CMAKE_CURRENT_BINARY_DIR}/copasijs.js
    ${CMAKE_CURRENT_SOURCE_DIR}/js/copasi.js
    ${CMAKE_CURRENT_SOURCE_DIR}/js/copasi.d.ts
    ${DATA_FILE}
    ${WASM_FILE}

  DESTINATION ${CMAKE_INSTALL_PREFIX}
)

else()
add_library(copasijs src/copasijs.cpp src/copasijs.h src/)
endif()

# Add include directory from dependencies
target_include_directories(copasijs PRIVATE ${CMAKE_SOURCE_DIR}/src)

# Link dependencies
target_link_libraries(copasijs PUBLIC LibCOPASISE)


if (NOT EMSCRIPTEN)
# These tests can use the Catch2-provided main
add_executable(copasijs_test test/copasijs_test.cpp)
target_include_directories(copasijs_test PUBLIC ${COPASIJS_DEPENDENCY_DIR}/include)
target_include_directories(copasijs_test PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/dev)
target_link_libraries(copasijs_test PRIVATE copasijs)

# the test file has more sections than MSVC's default object format allows
if (MSVC)
  target_compile_options(copasijs_test PRIVATE /bigobj)
endif()

if (APPLE)
  target_link_libraries(copasijs_test PRIVATE "-framework CoreFoundation -framework Accelerate")
endif()

add_test(NAME copasijs_test_run COMMAND copasijs_test)
set_tests_properties(copasijs_test_run PROPERTIES 
  ENVIRONMENT "srcdir=${CMAKE_CURRENT_SOURCE_DIR}/test"
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

endif()


message(STATUS "
----------------------------------------------------------------------
COPASIJS version ${COPASIJS_DOTTED_VERSION}
----------------------------------------------------------------------

   More information and the latest version are available online at
   https://copasi.org

   Please report problems using the issue tracker at
   https://github.com/copasi/COPASI.js/issues

   To contact the developers directly, email copasi-user-forum@googlegroups.com

   Configured on host '${HOSTNAME}'
     host type                       = ${CMAKE_SYSTEM_NAME}
     host operating system           = ${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_VERSION}
     host CPU architecture           = ${CMAKE_SYSTEM_PROCESSOR}

   General build flags:
     CC                              = ${CMAKE_C_COMPILER}
     CXX                             = ${CMAKE_CXX_COMPILER}
     CPPFLAGS                        = ${BUILD_DEFINITIONS}
     CFLAGS                          = ${CMAKE_C_FLAGS}
     CXXFLAGS                        = ${CMAKE_CXX_FLAGS}
     LDFLAGS                         = ${CMAKE_EXE_LINKER_FLAGS}

   Dependencies directory            = ${COPASIJS_DEPENDENCY_DIR}

   COPASISE configuration:
     Version                         = ${LibCOPASISE_VERSION}
     Libraries                       = ${LibCOPASISE_LIBRARY}
     Include directory               = ${LibCOPASISE_INCLUDE_DIR}

     LibSBML                         = ${LIBSBML_VERSION}
     LibSEDML                        = ${LIBSEDML_VERSION}
     LibCOMBINE                      = ${LIBCOMBINE_VERSION}

   Other libSBML configuration settings:
     Installation $prefix            = ${CMAKE_INSTALL_PREFIX}
     
")
