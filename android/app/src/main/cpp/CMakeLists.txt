cmake_minimum_required(VERSION 3.22)
project(byteling C CXX)

# The game itself is the board's firmware code, unchanged: same rules, screens and sprites.
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../firmware/byteling)

add_library(byteling SHARED
    host_android.cpp
    ${CORE}/pet.cpp ${CORE}/history.cpp ${CORE}/species.cpp ${CORE}/battle.cpp ${CORE}/gfx.cpp
    ${CORE}/sprites.cpp ${CORE}/scene.cpp ${CORE}/ui.cpp ${CORE}/settings.cpp
    ${CORE}/api.cpp ${CORE}/sprite_data.cpp)
target_include_directories(byteling PRIVATE ${CORE})
target_compile_features(byteling PRIVATE cxx_std_17)
target_compile_options(byteling PRIVATE -O2 -Wall -Wno-format-truncation -Wno-unused-function)
target_link_libraries(byteling android jnigraphics log)
