*** Settings ***
Documentation     Runs the unit test suites on a real Daisy Seed 3 and checks each one's Unity results.
...
...               The harness runs the suites one after another and prints each one's results over
...               USB serial, so the test cases below read that output in order: run the whole file,
...               not one test case on its own.
...
...               Robot puts the Seed into the Daisy bootloader itself (the harness's reboot command),
...               so no buttons are needed, unless the firmware has hung: then press RESET once.
...               Run the whole folder from the repo root, so the build suite goes first:
...                   robot -X --outputdir build-hil --variable PORT:COM9 firmware/daisy_seed3/hil_tests
Library           OperatingSystem
Library           Process
Library           Collections
Library           String
Library           SerialLibrary    encoding=ascii
Resource          effect_limits.resource    # each effect's limit, as a % of the buffer budget
Suite Setup       Flash And Start The Tests
Suite Teardown    Delete All Ports

*** Variables ***
${PORT}           COM9
${BIN}            ${CURDIR}/../build/seed3_test_harness.bin
${FLASH}          True    # --variable FLASH:False skips flashing, to rerun what's on the board

*** Test Cases ***
DSP Tools Unit Tests Pass On The Seed
    Unity Suite Should Pass    timeout=30s

One-Pole Filter Unit Tests Pass On The Seed
    Unity Suite Should Pass    timeout=30s

Biquad Filter Unit Tests Pass On The Seed
    Unity Suite Should Pass    timeout=30s

FX Chain Unit Tests Pass On The Seed
    # every effect processes a second of audio, several times over: allow much longer
    Unity Suite Should Pass    timeout=120s

Effects Profile On The Seed
    [Documentation]    Collects the profiler's line for every effect, saves them as a table, and
    ...                fails if any effect couldn't be profiled or costs more than its limit in
    ...                effect_limits.resource.
    @{lines}=         Create List
    WHILE    True    limit=300s
        ${line}=      Wait For Line    ^(effect:|PROFILE DONE)    timeout=300s
        IF    $line.startswith('PROFILE DONE')    BREAK
        Append To List    ${lines}    ${line}
    END
    ${table}=         Catenate    SEPARATOR=\n    @{lines}
    Create File       ${OUTPUT DIR}/effect_costs_seed.txt    ${table}
    Set Test Message  ${table}
    Should Be Equal   ${line}    PROFILE DONE 0    msg=effects that couldn't be profiled: ${line}
    Effects Should Be Within Their Limits    @{lines}

Harness Reports No Failures In Total
    # DONE carries the failure count across every suite: a check that nothing was missed
    ${done}=          Wait For Line    ^DONE \\d+$    timeout=10s
    Should Be Equal   ${done}    DONE 0    msg=the harness counted failures across the suites: ${done}

*** Keywords ***
Flash And Start The Tests
    [Documentation]    Flashes the harness (unless FLASH is False), waits until it's listening,
    ...                and tells it to start.
    IF    ${FLASH}    
        Put Seed In Bootloader
        Flash Firmware    ${BIN}
    END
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

Effects Should Be Within Their Limits
    [Documentation]    Checks every profiler line against its effect's limit. Every effect is
    ...                checked before failing, so one run lists all the slow ones, not just the first.
    [Arguments]    @{lines}
    @{problems}=      Create List
    FOR    ${line}    IN    @{lines}
        ${parts}=     Get Regexp Matches    ${line}    ^effect: (\\S+)\\s.*---\\s+([\\d.]+)\\s*% of budget    1    2
        IF    not $parts
            Append To List    ${problems}    couldn't read the line "${line}"
            CONTINUE
        END
        ${name}    ${percent}=    Set Variable    ${parts[0][0]}    ${parts[0][1]}
        IF    $name not in $EFFECT_LIMITS
            Append To List    ${problems}    ${name} has no limit in effect_limits.resource
            CONTINUE
        END
        ${limit}=     Get From Dictionary    ${EFFECT_LIMITS}    ${name}
        IF    float($percent) > float($limit)
            Append To List    ${problems}    ${name} costs ${percent}% of the budget, over its limit of ${limit}%
        END
    END
    ${report}=        Catenate    SEPARATOR=\n    @{problems}
    Should Be Empty   ${problems}    msg=${report}

Put Seed In Bootloader
    [Documentation]    If the harness is running, asks it to reboot into the Daisy bootloader. If its
    ...                port isn't there, the board is most likely in the bootloader already.
    ${running}=    Run Keyword And Return Status    Add Port    ${PORT}    baudrate=115200    timeout=1
    IF    ${running}
        Write Data    reboot\n
        Sleep         0.2s
        Delete All Ports
    END
    Wait Until Keyword Succeeds    15s    1s    DFU Device Is Present

DFU Device Is Present
    ${list}=    Run Process    dfu-util    -l    stderr=STDOUT
    Should Contain    ${list.stdout}    Found DFU