cmake_minimum_required(VERSION 3.16)
project(rfcli LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Force-include <limits> ahead of every C++ TU (some libstdc++/reflect-cpp
# combinations rely on it being visible). C sources (e.g. yyjson.c) must not get
# this -- <limits> is a C++ header and would fail to resolve for the C compiler.
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include limits>")

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(RFCLI_USE_MOCK_BACKENDS
    "Link software mocks of libxrfclk and libxrfdc instead of the real BSP \
libraries, for host-side development/testing without RFSoC hardware."
    OFF)

# Bundled dependencies (reflect-cpp + its yyjson, and the header-only argparse)
# are compiled into their own target with warnings disabled, and their headers
# are exposed to consumers as SYSTEM includes. This keeps -Wall -Wextra applied
# to our own code while third-party template instantiations stay silent.
add_library(thirdparty STATIC
    third_party/reflect_cpp/src/reflectcpp.cpp
    third_party/reflect_cpp/src/reflectcpp_json.cpp
    third_party/reflect_cpp/src/yyjson.c
)
target_include_directories(thirdparty SYSTEM PUBLIC
    third_party
    third_party/argparse/include
    third_party/reflect_cpp/include
    third_party/reflect_cpp/include/rfl/thirdparty
)
target_compile_options(thirdparty PRIVATE -w)

add_executable(rfcli
    src/main.cpp
    src/cli/args.cpp
    src/cli/color.cpp
    src/cli/commands.cpp
    src/cli/diagnostics.cpp
    src/cli/json_out.cpp
    src/cli/parsers.cpp
    src/cli/render.cpp
    src/clock_controller.cpp
    src/preset_table.cpp
    src/config.cpp
)
target_include_directories(rfcli PRIVATE include)
target_link_libraries(rfcli PRIVATE thirdparty)
target_compile_options(rfcli PRIVATE -Wall -Wextra)

if(RFCLI_USE_MOCK_BACKENDS)
    message(STATUS "rfcli: building against mock xrfclk/xrfdc backends (host testing mode)")
    target_sources(rfcli PRIVATE
        mock/mock_xrfclk.cpp
        mock/mock_rfdc_controller.cpp
    )
    target_compile_definitions(rfcli PRIVATE RFCLI_FORCE_FALLBACK_DECLS)

    enable_testing()
    add_executable(rfcli_selftest
        tests/selftest.cpp
        src/clock_controller.cpp
        src/preset_table.cpp
        src/config.cpp
        mock/mock_xrfclk.cpp
        mock/mock_rfdc_controller.cpp
    )
    target_include_directories(rfcli_selftest PRIVATE include)
    target_link_libraries(rfcli_selftest PRIVATE thirdparty)
    target_compile_definitions(rfcli_selftest PRIVATE RFCLI_FORCE_FALLBACK_DECLS)
    # The self-test is built entirely on assert(). Release-style build types
    # define NDEBUG, which would compile every assertion out and turn the suite
    # into a no-op, so force NDEBUG back off for this target only.
    target_compile_options(rfcli_selftest PRIVATE -UNDEBUG)
    # Both suites load fixture files (rfcli.json, clocks.json) by relative path,
    # so they must run from the source tree rather than the build directory.
    add_test(
        NAME selftest
        COMMAND rfcli_selftest
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # End-to-end test of the diagnostic `check` commands: drives the mock CLI
    # with redirected (non-TTY) stdout and asserts the per-check lines survive.
    add_test(
        NAME check-output
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_output.sh $<TARGET_FILE:rfcli>
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
else()
    target_sources(rfcli PRIVATE
        src/rfdc_controller.cpp
        src/rfdc_controller_lifecycle.cpp
        src/rfdc_controller_calibration.cpp
        src/rfdc_controller_datapath.cpp
        src/rfdc_controller_mts.cpp
    )

    find_library(XRFCLK_LIB NAMES xrfclk)
    if(NOT XRFCLK_LIB)
        message(WARNING
            "libxrfclk not found via find_library on this host; assuming a "
            "cross sysroot will provide it at link/runtime and falling back "
            "to linking '-lxrfclk' by name. Build with "
            "-DRFCLI_USE_MOCK_BACKENDS=ON if you just want to build/test on "
            "this host without hardware or a cross sysroot.")
        set(XRFCLK_LIB xrfclk)
    endif()

    find_library(XRFDC_LIB NAMES xrfdc)
    if(NOT XRFDC_LIB)
        message(WARNING "libxrfdc not found via find_library; falling back to '-lxrfdc'")
        set(XRFDC_LIB xrfdc)
    endif()

    find_library(METAL_LIB NAMES metal)
    if(NOT METAL_LIB)
        message(WARNING "libmetal not found via find_library; falling back to '-lmetal'")
        set(METAL_LIB metal)
    endif()

    target_link_libraries(rfcli PRIVATE ${XRFCLK_LIB} ${XRFDC_LIB} ${METAL_LIB})
endif()

install(TARGETS rfcli RUNTIME DESTINATION bin)
