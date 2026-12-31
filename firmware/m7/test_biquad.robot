*** Variables ***
# The firmware to run. Override with: renode-test --variable ELF:<path> test_biquad.robot
${ELF}    ${CURDIR}/../../build-arm/firmware/m7/m7_test_biquad.elf

*** Test Cases ***
Biquad Filter Unit Tests Pass On The M7
    Execute Command           mach create
    Execute Command           machine LoadPlatformDescription @platforms/cpus/stm32h743.repl
    Execute Command           sysbus LoadELF @${ELF}
    # The tests run 4096-sample filter-response loops, many times over: allow more time than the default
    Create Terminal Tester    sysbus.usart3    timeout=120
    Start Emulation
    # Unity's summary line comes just before OK or FAIL
    ${summary}=               Wait For Line On Uart    ^(\\d+) Tests (\\d+) Failures (\\d+) Ignored    treatAsRegex=true
    Log                       Unity: ${summary.Groups[0]} tests, ${summary.Groups[1]} failures, ${summary.Groups[2]} ignored
    Should Be Equal As Integers    ${summary.Groups[1]}    0
    # Unity's last line is exactly OK or FAIL
    ${result}=                Wait For Line On Uart    ^(OK|FAIL)\\s*$    treatAsRegex=true
    Should Be Equal           ${result.Groups[0]}    OK
