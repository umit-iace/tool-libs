
add_library(tool-libs-stm INTERFACE)
target_sources(tool-libs-stm INTERFACE hal.cpp)
target_link_libraries(tool-libs-stm INTERFACE tool-libs)
target_compile_definitions(tool-libs-stm INTERFACE
    HAL_TIM_MODULE_ENABLED USE_HAL_TIM_REGISTER_CALLBACKS=1
    )
target_include_directories(tool-libs-stm INTERFACE .)

add_library(tool-libs-stm-i2c INTERFACE)
target_sources(tool-libs-stm-i2c INTERFACE i2c.cpp)
target_link_libraries(tool-libs-stm-i2c INTERFACE tool-libs-stm)
target_compile_definitions(tool-libs-stm-i2c INTERFACE
    HAL_I2C_MODULE_ENABLED USE_HAL_I2C_REGISTER_CALLBACKS=1)

add_library(tool-libs-stm-spi INTERFACE)
target_sources(tool-libs-stm-spi INTERFACE spi.cpp)
target_link_libraries(tool-libs-stm-spi INTERFACE tool-libs-stm)
target_compile_definitions(tool-libs-stm-spi INTERFACE
    HAL_SPI_MODULE_ENABLED USE_HAL_SPI_REGISTER_CALLBACKS=1)

add_library(tool-libs-stm-uart INTERFACE)
target_sources(tool-libs-stm-uart INTERFACE uart.cpp)
target_link_libraries(tool-libs-stm-uart INTERFACE tool-libs-stm)
target_compile_definitions(tool-libs-stm-uart INTERFACE
    HAL_UART_MODULE_ENABLED USE_HAL_UART_REGISTER_CALLBACKS=1)

add_library(tool-libs-stm-can INTERFACE)
target_sources(tool-libs-stm-can INTERFACE can.cpp)
target_link_libraries(tool-libs-stm-can INTERFACE tool-libs-stm)
target_compile_definitions(tool-libs-stm-can INTERFACE
    HAL_CAN_MODULE_ENABLED USE_HAL_CAN_REGISTER_CALLBACKS=1)

add_library(tool-libs-stm-adc INTERFACE)
target_link_libraries(tool-libs-stm-adc INTERFACE tool-libs-stm)
target_compile_definitions(tool-libs-stm-adc INTERFACE HAL_ADC_MODULE_ENABLED)

# HAL modules (stm32-cmake HAL::STM32::<family>::<module>) each part of tool-libs-stm needs
set(TOOL_LIBS_STM_HAL_base CORTEX RCC GPIO TIM DMA CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_uart UART DMA CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_spi SPI DMA CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_i2c I2C CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_can CAN CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_adc ADC DMA CACHE INTERNAL "")
# pwm, encoder, timer, gpio only need what base already links
set(TOOL_LIBS_STM_HAL_pwm "" CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_encoder "" CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_timer "" CACHE INTERNAL "")
set(TOOL_LIBS_STM_HAL_gpio "" CACHE INTERNAL "")

#[[
tool_libs_stm_link(<target> <chip> [uart spi i2c can adc pwm encoder timer gpio])

Links <target> to tool-libs-stm, the tool-libs-stm-<part> targets and the
stm32-cmake CMSIS/HAL targets they need, e.g.
    find_package(CMSIS COMPONENTS STM32F7 REQUIRED)
    find_package(HAL COMPONENTS STM32F7 REQUIRED)
    tool_libs_stm_link(firmware STM32F767ZI uart spi adc)
The project still sets up the stm32-cmake toolchain and its own startup/linker script.
]]
function(tool_libs_stm_link target chip)
    get_target_property(type ${target} TYPE)
    if(NOT type STREQUAL EXECUTABLE)
        message(FATAL_ERROR "tool_libs_stm_link: ${target} is not an executable")
    endif()
    stm32_get_chip_info(${chip} FAMILY family DEVICE device)
    set(modules ${TOOL_LIBS_STM_HAL_base})
    set(libs tool-libs-stm CMSIS::STM32::${device})
    foreach(part IN LISTS ARGN)
        if(NOT DEFINED TOOL_LIBS_STM_HAL_${part})
            message(FATAL_ERROR "tool_libs_stm_link: unknown part '${part}'")
        endif()
        list(APPEND modules ${TOOL_LIBS_STM_HAL_${part}})
        if(TARGET tool-libs-stm-${part})
            list(APPEND libs tool-libs-stm-${part})
        endif()
    endforeach()
    list(REMOVE_DUPLICATES modules)
    foreach(m IN LISTS modules)
        set(hal HAL::STM32::${family}::${m})
        if(NOT TARGET ${hal})
            message(FATAL_ERROR "tool_libs_stm_link: ${hal} missing, call find_package(HAL COMPONENTS STM32${family}) first")
        endif()
        list(APPEND libs ${hal})
        # extension modules (UARTEx, TIMEx, ...) exist only in some families
        if(TARGET ${hal}Ex)
            list(APPEND libs ${hal}Ex)
        endif()
    endforeach()
    # the property instead of target_link_libraries(): works whether the caller links with or without keywords
    set_property(TARGET ${target} APPEND PROPERTY LINK_LIBRARIES ${libs})
endfunction()
