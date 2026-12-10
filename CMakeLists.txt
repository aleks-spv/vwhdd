cmake_minimum_required(VERSION 3.16)
project(vwhdd C)

option(VWHDD_GUI "Build Qt6 graphical frontend vwhdd-gui" ON)

include(GNUInstallDirs)
include(CheckSymbolExists)
enable_testing()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
add_compile_definitions(_GNU_SOURCE _FILE_OFFSET_BITS=64)
add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(NCURSESW REQUIRED IMPORTED_TARGET ncursesw)

# Generated headers go to the build dir
check_symbol_exists(CLOCK_MONOTONIC_RAW "time.h" HAVE_CLOCK_MONOTONIC_RAW)
configure_file(libdevcheck/config.h.in ${CMAKE_CURRENT_BINARY_DIR}/config.h)
execute_process(COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/version.sh ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE VWHDD_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/version.h.tmp "#define WHDD_VERSION \"${VWHDD_VERSION}\"\n")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/version.h.tmp ${CMAKE_CURRENT_BINARY_DIR}/version.h COPYONLY)

add_library(devcheck STATIC
    libdevcheck/procedure.c
    libdevcheck/libdevcheck.c
    libdevcheck/read_test.c
    libdevcheck/utils.c
    libdevcheck/posix_write_zeros.c
    libdevcheck/log.c
    libdevcheck/ata.c
    libdevcheck/scsi.c
    libdevcheck/copy.c
    libdevcheck/copy_read_strategies.c
    libdevcheck/render.c
    libdevcheck/hpa_set.c
    libdevcheck/smart_show.c
    libdevcheck/scan_stats.c
    libdevcheck/passport.c
    libdevcheck/ata_settings.c
    libdevcheck/erase.c
    ui_mutual.c
    )
target_include_directories(devcheck PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/libdevcheck
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
    )
target_link_libraries(devcheck PUBLIC Threads::Threads rt)

add_executable(vwhdd-cli cli/main.c)
target_link_libraries(vwhdd-cli devcheck)

add_executable(vwhdd
    tui/main.c
    tui/widgets.c
    tui/theme.c
    tui/scan_view.c
    tui/selftest.c
    )
target_link_libraries(vwhdd devcheck PkgConfig::NCURSESW m)

install(TARGETS vwhdd vwhdd-cli DESTINATION ${CMAKE_INSTALL_SBINDIR})

add_executable(test_scan_stats tests/test_scan_stats.c)
target_link_libraries(test_scan_stats devcheck)
add_test(NAME scan_stats COMMAND test_scan_stats)
add_executable(test_passport tests/test_passport.c)
target_link_libraries(test_passport devcheck)
add_test(NAME passport COMMAND test_passport)

if (VWHDD_GUI)
    enable_language(CXX)
    add_subdirectory(gui)
    install(FILES data/vwhdd-gui.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES data/io.github.vwhdd.gui.policy DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
    install(FILES data/vwhdd.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif ()
