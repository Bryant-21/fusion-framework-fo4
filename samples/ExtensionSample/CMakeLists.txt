cmake_minimum_required(VERSION 3.28)
project(ExtensionSample VERSION 1.0.0 LANGUAGES CXX)

set(FUSIONFRAMEWORK_SDK "${CMAKE_CURRENT_SOURCE_DIR}/extern/FusionFramework-SDK" CACHE PATH "The unpacked SDK zip")

# FusionFramework.dll takes and returns std::string, so every configuration needs its runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)

# The CommonLibF4 your plugin already has, by find_package or add_subdirectory.
find_package(CommonLibF4 CONFIG REQUIRED)
include("${FUSIONFRAMEWORK_SDK}/cmake/FusionFramework.cmake")

add_library(ExtensionSample SHARED main.cpp Version.cpp)
target_link_libraries(ExtensionSample PRIVATE CommonLibF4::CommonLibF4 FusionFramework::UI)
