cmake_minimum_required(VERSION 3.16)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# La version sale del tag git (vX.Y.Z): release.sh crea el tag antes del build
# limpio y comprueba que el .bin lleva exactamente esa version. Sin git (o sin
# tags) queda "dev"; no se publica desde ahi.
set(PROJECT_VER "dev")
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
    execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty --match "v*"
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_DESC
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(GIT_DESC)
        set(PROJECT_VER "${GIT_DESC}")
    endif()
endif()
message(STATUS "35mp3 version: ${PROJECT_VER}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(35mp3)
