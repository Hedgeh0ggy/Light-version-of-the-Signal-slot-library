cmake_minimum_required(VERSION 3.10)

project(SignalSlotLib)

add_executable(${PROJECT_NAME} src/main.cpp)

target_include_directories(${PROJECT_NAME} PRIVATE lib)