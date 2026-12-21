*** Variables ***
# The firmware to run. Override with: renode-test --variable ELF:<path> test_fx_chain.robot
${ELF}    ${CURDIR}/../../build-arm/firmware/m7/m7_test_fx_chain.elf

*** Test Cases ***
FX Chain Unit Tests Pass On The M7
    Execute Command           mach create
    Execute Command           machine LoadPlatformDescription @platforms/cpus/stm32h743.repl
    Execute Command           sysbus LoadELF @${ELF}
    # Watch Renode's own log, to catch reads and writes to memory that doesn't exist
    Create Log Tester         0
    # Every test runs every effect over many buffers, so allow plenty of time
    Create Terminal Tester    sysbus.usart3    timeout=120
    Start Emulation
    # Unity's summary line comes just before OK or FAIL
    ${summary}=               Wait For Line On Uart    ^(\\d+) Tests (\\d+) Failures (\\d+) Ignored    treatAsRegex=true
    Log                       Unity: ${summary.Groups[0]} tests, ${summary.Groups[1]} failures, ${summary.Groups[2]} ignored
    Should Be Equal As Integers    ${summary.Groups[1]}    0
    # Unity's last line is exactly OK or FAIL
    ${result}=                Wait For Line On Uart    ^(OK|FAIL)\\s*$    treatAsRegex=true
    Should Be Equal           ${result.Groups[0]}    OK
    # A pass only counts if no memory access fell outside the chip's real memory
    Should Not Be In Log      non existing peripheral
    # One-off check: the value of brk, the top of the used heap, at the end of the run
