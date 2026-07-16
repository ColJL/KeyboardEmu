cmake_minimum_required(VERSION 3.16)

project(KeyboardEmu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(KeyboardEmu WIN32
    app.rc
    main.cpp
)

set_target_properties(KeyboardEmu PROPERTIES OUTPUT_NAME AutoType)

target_link_libraries(KeyboardEmu PRIVATE user32 gdi32)
