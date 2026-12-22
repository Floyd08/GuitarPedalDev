*** Settings ***
Documentation     Runs the DSP tools tests on a real Daisy Seed 3, and checks Unity's results.
...
...               Before running: put the Seed into DFU mode (hold BOOT, press RESET, release BOOT).
...               Run from the repo root, with the Seed's COM port:
...                   robot --outputdir build-hil --variable PORT:COM9 hil/test_dsp_tools_seed.robot
Library           OperatingSystem
Library           Process
Library           String
Library           SerialLibrary    encoding=ascii
Suite Teardown    Delete All Ports

*** Variables ***
${PORT}           COM9
${BIN}            ${CURDIR}/../build/seed3_test_harness.bin
${FLASH}          True    # --variable FLASH:False skips flashing, to rerun what's on the board

*** Test Cases ***
DSP Tools Unit Tests Pass On The Seed
    IF    ${FLASH}    Flash Firmware    ${BIN}
    Open Seed Port
    # The harness prints "waiting" once a second until it receives "run"
    Wait For Line     ^(READY|waiting)    timeout=15s
    Write Data        run\n
    # Unity's summary line comes just before OK or FAIL
    ${summary}=       Wait For Line    ^\\d+ Tests \\d+ Failures \\d+ Ignored    timeout=30s
    ${counts}=        Get Regexp Matches    ${summary}    ^(\\d+) Tests (\\d+) Failures (\\d+) Ignored    1    2    3
    Log               Unity: ${counts[0][0]} tests, ${counts[0][1]} failures, ${counts[0][2]} ignored
    Should Be Equal As Integers    ${counts[0][1]}    0
    # Unity's last line is exactly OK or FAIL, then the harness's own DONE line
    ${result}=        Wait For Line    ^(OK|FAIL)$    timeout=5s
    Should Be Equal   ${result}    OK
    Wait For Line     ^DONE 0$    timeout=5s

*** Keywords ***
Flash Firmware
    [Documentation]    Writes the image with dfu-util. dfu-util often reports an error after a
    ...                successful write, when the board restarts, so check its text, not its exit code.
    [Arguments]    ${bin}
    File Should Exist    ${bin}
    ${flash}=    Run Process    dfu-util    -a    0    -s    0x08000000:leave    -D    ${bin}    stderr=STDOUT
    Log    ${flash.stdout}
    Should Contain    ${flash.stdout}    File downloaded successfully

Open Seed Port
    [Documentation]    After the restart, Windows takes a moment to bring the COM port back: keep trying.
    Wait Until Keyword Succeeds    15s    1s    Add Port    ${PORT}    baudrate=115200    timeout=1

Wait For Line
    [Documentation]    Reads lines until one matches the regular expression, and returns it.
    ...                Every line read is logged, so the whole output ends up in log.html.
    [Arguments]    ${pattern}    ${timeout}=10s
    WHILE    True    limit=${timeout}
        ${line}=    Read Until
        ${line}=    Strip String    ${line}
        IF    $line
            Log    ${line}
        END
        ${matches}=    Get Regexp Matches    ${line}    ${pattern}
        IF    $matches
            RETURN    ${line}
        END
    END
