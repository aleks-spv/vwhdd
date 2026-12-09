find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets)

set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(vwhdd-gui
    main.cpp
    mainwindow.cpp
    mainwindow.h
    blockmap.cpp
    blockmap.h
    speedgraph.cpp
    speedgraph.h
    scanrunner.cpp
    scanrunner.h
    smartview.cpp
    smartview.h
    selftestview.cpp
    advancedview.cpp
    advancedview.h
    selftestview.h
    theme.cpp
    theme.h
    )

target_include_directories(vwhdd-gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/..)
target_compile_options(vwhdd-gui PRIVATE -Wall -Wextra)
target_link_libraries(vwhdd-gui PRIVATE devcheck Qt6::Widgets)

install(TARGETS vwhdd-gui DESTINATION ${CMAKE_INSTALL_SBINDIR})
