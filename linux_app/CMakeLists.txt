cmake_minimum_required(VERSION 3.16)
project(G5_SystemMonitor LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_AUTOMOC ON)

find_package(Qt5 REQUIRED COMPONENTS Widgets)
find_package(Threads REQUIRED)

# Helper 1 (M1): /proc reader child binary
add_executable(proc_reader helpers/proc_reader.c)

# Helper 2 (M2): workload job child binary
add_executable(workload_job helpers/workload_job.c)
target_link_libraries(workload_job PRIVATE m)

# Helper 3 (M3): renice / signal helper child binary
add_executable(renice_helper helpers/renice_helper.c)

# Main Qt Application (M1 + M2 + M3 + Group Top Bar)
add_executable(g5_app
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/m1_monitor.cpp
    src/m2_replay.cpp
    src/m3_controller.cpp
    include/m1_monitor.h
    include/m2_replay.h
    include/m3_controller.h
    src/gui/simple_chart.cpp
    src/gui/simple_chart.h
    src/gui/tab1_monitor.cpp
    src/gui/tab1_monitor.h
    src/gui/tab2_replay.cpp
    src/gui/tab2_replay.h
    src/gui/tab3_controller.cpp
    src/gui/tab3_controller.h
)

target_include_directories(g5_app PRIVATE include src src/gui)
target_link_libraries(g5_app PRIVATE Qt5::Widgets Threads::Threads rt)
