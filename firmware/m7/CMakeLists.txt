# Firmware for the STM32H7 (Cortex-M7). Only added when cross-compiling with
# cmake/arm-none-eabi.cmake; see the top-level CMakeLists.txt.

# What every firmware image needs: the vector table and reset handler, and the
# UART output. An OBJECT library, not STATIC, so these files are always linked in
# whole. From a static library the linker only takes a file when something asks
# for a symbol in it, and nothing calls the vector table or _write directly.
# syscalls.c contains dummy implementations of system calls that won't be needed. This is mostly to silence the resulting warnings
add_library(m7_runtime OBJECT
	startup.c
	syscalls.c
	uart.c
)
target_include_directories(m7_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(m7_runtime PRIVATE -Wall -Wextra)

# How to link a firmware image. INTERFACE means: not used to build m7_runtime
# itself, but passed on to every target that links it.
#   -T             the linker script: where everything goes in the chip's memory
#   -nostartfiles  use our startup.c instead of the C library's start-up code
#   nano.specs     the smaller build of newlib
#   nosys.specs    empty system calls, so the C library links with no OS
set(M7_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/stm32h743_renode.ld)
target_link_options(m7_runtime INTERFACE
	-T${M7_LINKER_SCRIPT}
	-nostartfiles
	--specs=nano.specs
	--specs=nosys.specs
	-Wl,--print-memory-usage
)

# The first firmware: prints one line over USART3
add_executable(m7_hello main_hello.c)
target_link_libraries(m7_hello PRIVATE m7_runtime)
target_compile_options(m7_hello PRIVATE -Wall -Wextra)
target_link_options(m7_hello PRIVATE -Wl,-Map=m7_hello.map)
set_target_properties(m7_hello PROPERTIES
	SUFFIX ".elf"                       # name the output m7_hello.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)

# Tests
add_executable(m7_test_dsp_tools)
target_link_libraries(m7_test_dsp_tools PRIVATE m7_runtime unity::framework dsp_lib)
target_sources(m7_test_dsp_tools PRIVATE ${PROJECT_SOURCE_DIR}/src/tests/test_dsp_tools.c)
target_compile_options(m7_test_dsp_tools PRIVATE -Wall -Wextra)
target_link_options(m7_test_dsp_tools PRIVATE -Wl,-u,_printf_float -Wl,-Map=m7_test_dsp_tools.map)
set_target_properties(m7_test_dsp_tools PROPERTIES
	SUFFIX ".elf"                       # name the output m7_test_dsp_tools.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)

add_executable(m7_test_metrics)
target_link_libraries(m7_test_metrics  PRIVATE m7_runtime unity::framework metrics)
target_sources(m7_test_metrics  PRIVATE ${PROJECT_SOURCE_DIR}/src/tests/test_metrics.c)
target_compile_options(m7_test_metrics  PRIVATE -Wall -Wextra)
target_link_options(m7_test_metrics  PRIVATE -Wl,-u,_printf_float -Wl,-Map=m7_test_metrics.map)
set_target_properties(m7_test_metrics  PROPERTIES
	SUFFIX ".elf"                       # name the output m7_test_metrics.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)

add_executable(m7_test_fx_chain)
target_link_libraries(m7_test_fx_chain PRIVATE m7_runtime unity::framework fx_core)
target_sources(m7_test_fx_chain PRIVATE ${PROJECT_SOURCE_DIR}/src/tests/test_fx_chain.c)
target_compile_options(m7_test_fx_chain PRIVATE -Wall -Wextra)
target_link_options(m7_test_fx_chain PRIVATE -Wl,-u,_printf_float -Wl,-Map=m7_test_fx_chain.map)
set_target_properties(m7_test_fx_chain PROPERTIES
	SUFFIX ".elf"                       # name the output m7_test_fx_chain.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)

add_executable(m7_test_one_pole)
target_link_libraries(m7_test_one_pole PRIVATE m7_runtime unity::framework dsp_lib)
target_sources(m7_test_one_pole PRIVATE ${PROJECT_SOURCE_DIR}/src/tests/test_one_pole.c)
target_compile_options(m7_test_one_pole PRIVATE -Wall -Wextra)
target_link_options(m7_test_one_pole PRIVATE -Wl,-u,_printf_float -Wl,-Map=m7_test_one_pole.map)
set_target_properties(m7_test_one_pole PROPERTIES
	SUFFIX ".elf"                       # name the output m7_test_one_pole.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)

add_executable(m7_test_biquad)
target_link_libraries(m7_test_biquad PRIVATE m7_runtime unity::framework dsp_lib)
target_sources(m7_test_biquad PRIVATE ${PROJECT_SOURCE_DIR}/src/tests/test_biquad.c)
target_compile_options(m7_test_biquad PRIVATE -Wall -Wextra)
target_link_options(m7_test_biquad PRIVATE -Wl,-u,_printf_float -Wl,-Map=m7_test_biquad.map)
set_target_properties(m7_test_biquad PROPERTIES
	SUFFIX ".elf"                       # name the output m7_test_biquad.elf
	LINK_DEPENDS ${M7_LINKER_SCRIPT}    # relink when the linker script changes
)


