cmake_minimum_required(VERSION 3.16)
project(MemcardRexLinux LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED libusb-1.0)

add_executable(ps1memcardreader
    src/main.cpp
    src/MainWindow.cpp src/MainWindow.h
    src/MemoryCard.cpp src/MemoryCard.h
    src/Dialogs.cpp src/Dialogs.h
    src/Ps2Card.cpp src/Ps2Card.h
    src/Ps3Adapter.cpp src/Ps3Adapter.h)
target_include_directories(ps1memcardreader PRIVATE ${LIBUSB_INCLUDE_DIRS})
target_link_libraries(ps1memcardreader PRIVATE Qt6::Widgets ${LIBUSB_LIBRARIES})
install(TARGETS ps1memcardreader RUNTIME DESTINATION bin)
