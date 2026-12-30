*** Settings ***
Documentation     Runs the unit test suites on a real Daisy Seed 3 and checks each one's Unity results.
...
...               The harness runs the suites one after another and prints each one's results over
...               USB serial, so the test cases below read that output in order: run the whole file,
...               not one test case on its own.
...
...               Before running: the Seed must be in the Daisy bootloader. After a normal run it
...               waits there; otherwise press RESET and start this within 2 seconds.
...               Run from the repo root, with the Seed's COM port:
...                   robot --outputdir build-hil --variable PORT:COM9 firmware/daisy_seed3/hil_tests/test_seed_suites.robot
Library           OperatingSystem
Library           Process
Library           String
Library           SerialLibrary    encoding=ascii
Suite Setup       Flash And Start The Tests
Suite Teardown    Delete All Ports

*** Variables ***
${PORT}           COM9
${BIN}            ${CURDIR}/../build/seed3_test_harness.bin
${FLASH}          True    # --variable FLASH:False skips flashing, to rerun what's on the board

*** Test Cases ***
DSP Tools Unit Tests Pass On The Seed
    Unity Suite Should Pass    timeout=30s

FX Chain Unit Tests Pass On The Seed
    # every effect processes a second of audio, several times over: allow much longer
    Unity Suite Should Pass    timeout=120s

Harness Reports No Failures In Total
    # DONE carries the failure count across every suite: a check that nothing was missed
    ${done}=          Wait For Line    ^DONE \\d+$    timeout=10s
    Should Be Equal   ${done}    DONE 0    msg=the harness counted failures across the suites: ${done}

*** Keywords ***
Flash And Start The Tests
    [Documentation]    Flashes the harness (unless FLASH is False), waits until it's listening,
    ...                and tells it to start.
    IF    ${FLASH}    Flash Firmware    ${BIN}
    Open Seed Port
    # The harness prints "waiting" once a second until it receives "run"
    Wait For Line     ^(READY|waiting)    timeout=15s
    Write Data        run\n

Unity Suite Should Pass
    [Documentation]    Reads the next suite's summary line and its OK or FAIL line, then checks
    ...                them. Both lines are read before checking, so a failing suite doesn't leave
    ...                its last line behind for the next test case to trip over.
    [Arguments]    ${timeout}
    ${summary}=       Wait For Line    ^\\d+ Tests \\d+ Failures \\d+ Ignored    timeout=${timeout}
    ${result}=        Wait For Line    ^(OK|FAIL)$    timeout=5s
    ${counts}=        Get Regexp Matches    ${summary}    ^(\\d+) Tests (\\d+) Failures (\\d+) Ignored    1    2    3
    Log               Unity: ${counts[0][0]} tests, ${counts[0][1]} failures, ${counts[0][2]} ignored
    Should Be Equal As Integers    ${counts[0][1]}    0    msg=${counts[0][1]} of ${counts[0][0]} tests failed: see the log for which
    Should Be Equal   ${result}    OK

Flash Firmware
    [Documentation]    Writes the image with dfu-util. dfu-util often reports an error after a
    ...                successful write, when the board restarts, so check its text, not its exit code.
    [Arguments]    ${bin}
    File Should Exist    ${bin}
    ${flash}=    Run Process    dfu-util    -a    0    -s    0x90040000:leave    -D    ${bin}    stderr=STDOUT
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
