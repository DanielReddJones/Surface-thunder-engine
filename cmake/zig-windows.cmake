# Builds the Windows program on Linux or macOS with Zig (https://ziglang.org), which needs no installation:
#   cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/zig-windows.cmake -DZIG=/path/to/zig
set(ZIG zig CACHE STRING "The zig program")
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ZIG)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

# CMake wants single programs, not "zig cc"
set(dir "${CMAKE_BINARY_DIR}/zig-tools")
foreach(t "cc;cc -target x86_64-windows-gnu" "cxx;c++ -target x86_64-windows-gnu" "ar;ar" "ranlib;ranlib" "rc;rc")
  list(GET t 0 name)
  list(GET t 1 command)
  if(NOT EXISTS "${dir}/${name}")
    file(WRITE "${dir}/${name}" "#!/bin/sh\nexec \"${ZIG}\" ${command} \"$@\"\n")
    file(CHMOD "${dir}/${name}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  endif()
endforeach()
set(CMAKE_C_COMPILER "${dir}/cc")
set(CMAKE_CXX_COMPILER "${dir}/cxx")
set(CMAKE_AR "${dir}/ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${dir}/ranlib" CACHE FILEPATH "")
set(CMAKE_RC_COMPILER "${dir}/rc")
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
