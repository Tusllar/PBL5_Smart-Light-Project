cmake_minimum_required(VERSION 3.5)

add_compile_options(-fdiagnostics-color=always)

# Add RainMaker components and other common application components
set(EXTRA_COMPONENT_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/../components/light_driver
    ${CMAKE_CURRENT_LIST_DIR}/../components/button
    ${CMAKE_CURRENT_LIST_DIR}/../components/app_storage
    ${CMAKE_CURRENT_LIST_DIR}/../components/app_wifi_bai7
    # D:/Espressif/esp-rainmaker/components/esp-insights/components
    # D:/Espressif/esp-rainmaker/examples/common/app_insights
    /home/tu/esp/esp-rainmaker/components/esp-insights/components
    /home/tu/esp/esp-rainmaker/examples/common/app_insights
)

set(EXCLUDE_COMPONENTS "coap" "asio")

include(D:/Espressif/frameworks/esp-idf-v5.5.1/tools/cmake/project.cmake)
project(7_insights)
