cmake_minimum_required(VERSION 3.20)
project(netx VERSION 0.1.0 DESCRIPTION "Linux network diagnostics" LANGUAGES CXX)

# Single-config generators build Release unless told otherwise, so a plain `cmake -S . -B build` is optimized.
get_property(netx_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT netx_multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

option(NETX_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(NETX_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

include(CTest)
include(GNUInstallDirs)

configure_file(cmake/version.hpp.in generated/netx/version.hpp @ONLY)

function(netx_warnings target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(NETX_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(NETX_SANITIZE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "NETX_SANITIZE needs GCC or Clang")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(CURL REQUIRED)
add_library(netx_cli STATIC src/cli.cpp src/dns.cpp src/report.cpp src/web.cpp src/system.cpp)
target_link_libraries(netx_cli PUBLIC resolv CURL::libcurl)
target_compile_features(netx_cli PUBLIC cxx_std_17)
set_target_properties(netx_cli PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(netx_cli PUBLIC include "${CMAKE_CURRENT_BINARY_DIR}/generated")
netx_warnings(netx_cli)

add_executable(netx src/main.cpp)
target_link_libraries(netx PRIVATE netx_cli)
set_target_properties(netx PROPERTIES CXX_EXTENSIONS OFF)
netx_warnings(netx)

# Debian policy wants compressed manual pages and changelogs; fall back to plain files when gzip is missing.
find_program(NETX_GZIP gzip)
set(netx_man docs/netx.1)
if(NETX_GZIP)
    set(netx_man "${CMAKE_CURRENT_BINARY_DIR}/netx.1.gz")
    set(netx_changelog "${CMAKE_CURRENT_BINARY_DIR}/changelog.gz")
    add_custom_command(OUTPUT "${netx_man}"
        COMMAND "${NETX_GZIP}" -9 -n -c "${CMAKE_CURRENT_SOURCE_DIR}/docs/netx.1" > "${netx_man}"
        DEPENDS docs/netx.1 VERBATIM)
    add_custom_command(OUTPUT "${netx_changelog}"
        COMMAND "${NETX_GZIP}" -9 -n -c "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/changelog" > "${netx_changelog}"
        DEPENDS packaging/debian/changelog VERBATIM)
    add_custom_target(netx_docs ALL DEPENDS "${netx_man}" "${netx_changelog}")
    install(FILES "${netx_changelog}" DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

install(TARGETS netx RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES "${netx_man}" DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES completions/netx.bash DESTINATION ${CMAKE_INSTALL_DATADIR}/bash-completion/completions RENAME netx)
install(FILES docs/json-schema-1.json CLI_SPEC.md README.md packaging/debian/copyright
        DESTINATION ${CMAKE_INSTALL_DOCDIR})

# Debian package: `cpack --config build/CPackConfig.cmake` writes build/packages/netx-<version>-Linux.deb.
set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME netx)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_VENDOR "netx contributors")
set(CPACK_PACKAGE_CONTACT "Safal Bhattarai <safalbhattarai775@gmail.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Linux network diagnostic CLI")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
set(CPACK_STRIP_FILES ON)
# CPack (3.16+) takes the synopsis from the summary and the extended description from CPACK_PACKAGE_DESCRIPTION.
set(CPACK_PACKAGE_DESCRIPTION "netx checks DNS records, HTTP endpoints, TLS certificates, TCP ports,
listening sockets, ICMP reachability and routes, and runs a dependency-aware
DNS, TCP, TLS and HTTP diagnosis of a service. Every command prints a
readable report or a versioned JSON document and uses stable exit codes.")
set(CPACK_DEBIAN_PACKAGE_SECTION net)
set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/Coder-safal/netx")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "ca-certificates, iputils-ping, traceroute")
include(CPack)

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME offline_integration COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/checks.py $<TARGET_FILE:netx>)
    set_tests_properties(offline_integration PROPERTIES TIMEOUT 300)
    add_executable(netx_cli_tests tests/cli_test.cpp)
    target_link_libraries(netx_cli_tests PRIVATE netx_cli)
    netx_warnings(netx_cli_tests)
    add_test(NAME cli_unit COMMAND netx_cli_tests)
    add_executable(netx_dns_tests tests/dns_test.cpp)
    target_link_libraries(netx_dns_tests PRIVATE netx_cli)
    netx_warnings(netx_dns_tests)
    add_test(NAME dns_unit COMMAND netx_dns_tests)
    add_test(NAME cli_version COMMAND netx --version)
    set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "netx ${PROJECT_VERSION}")
    add_test(NAME docs_consistency COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/docs_check.py $<TARGET_FILE:netx>)
    set_tests_properties(docs_consistency PROPERTIES TIMEOUT 120)
    add_test(NAME cli_help COMMAND netx --help)
    set_tests_properties(cli_help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: netx")
endif()
