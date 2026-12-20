*** Variables ***
# The firmware to run. Override with: renode-test --variable ELF:<path> hello.robot
${ELF}    ${CURDIR}/../../build-arm/firmware/m7/m7_hello.elf

*** Test Cases ***
Should Say Hello
    Execute Command           mach create
    Execute Command           machine LoadPlatformDescription @platforms/cpus/stm32h743.repl
    Execute Command           sysbus LoadELF @${ELF}
    Create Terminal Tester    sysbus.usart3
    Start Emulation
    Wait For Line On Uart     hello from the M7
