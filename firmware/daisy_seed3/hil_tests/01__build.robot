*** Settings ***
Documentation     Builds the Seed 3 test harness in the embedded container, so the suites after this
...               one flash what's in the source tree now.
...
...               Runs first because of its 01__ prefix (Robot drops the prefix from the name). Run the
...               whole folder with -X, so a failed build stops the run before anything is flashed:
...                   robot -X --outputdir build-hil --variable PORT:COM9 firmware/daisy_seed3/hil_tests
Library           OperatingSystem
Library           Process
Library           String
Suite Setup       Find The Repo

*** Variables ***
${LIBDAISY}       C:/Users/cwlau/vs-code-workspace/DaisyExamples/libDaisy
${IMAGE}          ghcr.io/floyd08/guitar_pedal_dev-embedded:9f5ddc5
${BIN}            ${CURDIR}/../build/seed3_test_harness.bin

*** Test Cases ***
Docker Is Running
    ${result}=    Run Process    docker    info    stderr=STDOUT    timeout=30s
    Should Be Equal As Integers    ${result.rc}    0
    ...    msg=Docker isn't answering: start Docker Desktop and run again

The ARM Build Is Configured
    # The Seed's Makefile takes Unity from build-arm/_deps, which CMake fetches when it configures.
    # Configuring again is quick when nothing has changed.
    Run In Container    cmake -S . -B build-arm -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake -DBUILD_HOST_APP=OFF

The Harness Builds
    ${output}=    Run In Container    cd firmware/daisy_seed3 && make
    File Should Exist    ${BIN}
    # Keep the linker's memory table in the log, so every run records how full each region is
    ${memory}=    Get Lines Matching Regexp    ${output}    ^\\s*(Memory region|\\w+:\\s+\\d+).*
    Log    ${memory}

*** Keywords ***
Find The Repo
    [Documentation]    The repo root, three folders up from this file, as a plain path for Docker.
    ${repo}=    Normalize Path    ${CURDIR}/../../..
    Set Suite Variable    ${REPO}    ${repo}

Run In Container
    [Documentation]    Runs shell commands in the embedded image, with the repo at /work and libDaisy at
    ...                /libDaisy, and fails if they fail. Everything they print goes into the log.
    [Arguments]    ${commands}    ${timeout}=10 min
    ${result}=    Run Process    docker    run    --rm
    ...           -v    ${REPO}:/work    -v    ${LIBDAISY}:/libDaisy    -w    /work
    ...           ${IMAGE}    bash    -c    ${commands}
    ...           stderr=STDOUT    timeout=${timeout}    on_timeout=terminate
    Log    ${result.stdout}
    Should Be Equal As Integers    ${result.rc}    0
    ...    msg=failed in the container: ${commands} (see the log for its output)
    RETURN    ${result.stdout}