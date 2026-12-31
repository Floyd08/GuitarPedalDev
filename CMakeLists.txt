cmake_minimum_required(VERSION 3.25)
project(GuitarPedalDev LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- options
option(ENABLE_SANITIZERS "Build with AddressSanitizer and UndefinedBehavourSanitizer" OFF)
option(BUILD_HOST_APP "Build pedal_processor" ON)
#option(BUILD_HOST_APP "Build pedal_processor" ${WIN32})			# detects the OS. Switches on for Windows, off for everything else

if(ENABLE_SANITIZERS AND MINGW)
    message(FATAL_ERROR "Sanitizers aren't supported with MinGW; use the Linux CI build or WSL")
endif()

if(ENABLE_SANITIZERS)
	add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
	add_link_options(-fsanitize=address,undefined)
endif()

include(FetchContent)


FetchContent_Declare(
	unity
	GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity
	GIT_TAG b6763fbd9cedfacaa89e2ad9fd00d615a234e355			# v2.7.0	checked last on: 2026-11-26
)
FetchContent_MakeAvailable(unity)

FetchContent_Declare(
	dr_libs
	GIT_REPOSITORY https://github.com/mackron/dr_libs.git
	GIT_TAG 35b5c392cc15456736c440a68dbe073178bbffe0			# v0.14.6	checked last on: 2026-11-29
)
FetchContent_MakeAvailable(dr_libs)

if(BUILD_HOST_APP)

	if(WIN32)
		
		set(PA_USE_WASAPI OFF CACHE BOOL "" FORCE)						# turn off any protocol other than ASIO, to make sure we use it
		set(PA_USE_WDMKS OFF CACHE BOOL "" FORCE)						# testing showed ASIO is by far faster for live Audio
		set(PA_USE_DS OFF CACHE BOOL "" FORCE)
		set(PA_USE_ASIO ON CACHE BOOL "" FORCE)
		set(PA_USE_WDMKS_DEVICE_INFO OFF CACHE BOOL "" FORCE)			#without WDMKS, the standard device info won't compile

	elseif(LINUX)														# Linux.

		set(PA_USE_JACK ON CACHE BOOL "" FORCE)

	endif()
	set(PA_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

	FetchContent_Declare(
		portaudio
		GIT_REPOSITORY https://github.com/PortAudio/portaudio
		GIT_TAG e8138474e338f545361065776a30878022c26106			# checked last on: 2026-11-25
	)

	if(WIN32)
		# Pin the ASIO SDK, like the other dependencies. Steinberg's /asiosdk address always serves
		# the newest SDK, and newer ones don't build with PortAudio. Unpack it where PortAudio looks
		# for it, in a lowercase folder: PortAudio's search is case-sensitive on Linux.
		set(ASIO_SDK_URL "https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip")
		set(ASIO_SDK_SHA256 "d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca")
		set(ASIO_SDK_DIR "${FETCHCONTENT_BASE_DIR}/portaudio-build/asiosdk")
		if(NOT EXISTS "${ASIO_SDK_DIR}/common/asio.h")
			set(ASIO_SDK_TMP "${CMAKE_BINARY_DIR}/asiosdk-download")
			message(STATUS "Downloading the ASIO SDK: ${ASIO_SDK_URL}")
			file(DOWNLOAD "${ASIO_SDK_URL}" "${ASIO_SDK_TMP}/asiosdk.zip" EXPECTED_HASH SHA256=${ASIO_SDK_SHA256})
			file(ARCHIVE_EXTRACT INPUT "${ASIO_SDK_TMP}/asiosdk.zip" DESTINATION "${ASIO_SDK_TMP}/unpacked")
			# The SDK's top folder name has changed between releases, so find it by its contents
			file(GLOB_RECURSE ASIO_HEADERS "${ASIO_SDK_TMP}/unpacked/asio.h")
			list(FILTER ASIO_HEADERS INCLUDE REGEX "/common/asio\\.h$")
			list(GET ASIO_HEADERS 0 ASIO_HEADER)
			cmake_path(GET ASIO_HEADER PARENT_PATH ASIO_COMMON_DIR)
			cmake_path(GET ASIO_COMMON_DIR PARENT_PATH ASIO_SDK_ROOT)
			file(MAKE_DIRECTORY "${FETCHCONTENT_BASE_DIR}/portaudio-build")
			file(RENAME "${ASIO_SDK_ROOT}" "${ASIO_SDK_DIR}")
			file(REMOVE_RECURSE "${ASIO_SDK_TMP}")
		endif()
	endif()

	FetchContent_MakeAvailable(portaudio)

endif()

enable_testing()

# --- libraries
add_library(dr_wav STATIC)
target_sources(dr_wav PRIVATE src/util/dr_wav_impl.c)
target_include_directories(dr_wav PUBLIC ${dr_libs_SOURCE_DIR})

add_library(platform STATIC)
target_sources(platform PRIVATE src/util/platform.c)
target_include_directories(platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/util)
target_compile_options(platform PRIVATE -Wall -Wextra)
if(WIN32)
	target_link_libraries(platform PUBLIC ws2_32)
else()
	set(THREADS_PREFER_PTHREAD_FLAG ON)
	find_package(Threads REQUIRED)
	target_link_libraries(platform PUBLIC Threads::Threads)
endif()

add_library(plat_alloc STATIC)
target_sources(plat_alloc PRIVATE src/util/plat_alloc_libc.c)
target_include_directories(plat_alloc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/util)
target_compile_options(plat_alloc PRIVATE -Wall -Wextra)

add_library(dsp_lib STATIC)
target_sources(dsp_lib PRIVATE extensions/BiquadFilter/Biquad.c extensions/BiquadFilter/one_pole.c src/util/dsp_tools.c src/util/test_signals.c)
target_include_directories(dsp_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/extensions/BiquadFilter ${CMAKE_CURRENT_SOURCE_DIR}/src/util)
target_compile_options(dsp_lib PRIVATE -Wall -Wextra -Wdouble-promotion)
target_link_libraries(dsp_lib PUBLIC plat_alloc PRIVATE m)

add_library(fx_core STATIC)
target_sources(fx_core PRIVATE src/fx_chain.c src/effects_engine.c src/effect_registry.c src/amp_model.c src/effects/amplitude_effects.c src/effects/bitcrush_effects.c 
				src/effects/compressor_effects.c src/effects/delay_effects.c src/effects/EQ_effects.c src/effects/gain_effects.c 
				src/effects/master_effects.c src/effects/modulation_effects.c src/effects/reverb_effects.c)
target_include_directories(fx_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/effects)
target_link_libraries(fx_core PUBLIC dsp_lib)
target_compile_options(fx_core PRIVATE -Wall -Wextra)

add_library(metrics STATIC)
target_sources(metrics PRIVATE src/analysis/metrics.c)
target_include_directories(metrics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis)
target_compile_options(metrics PRIVATE -Wall -Wextra)

add_executable(render)
target_sources(render PRIVATE src/analysis/render_effect_test.c)
target_link_libraries(render PRIVATE dr_wav fx_core)
target_compile_options(render PRIVATE -Wall -Wextra)

add_executable(profile_effect)
target_sources(profile_effect PRIVATE src/analysis/effect_profiler.c)
target_link_libraries(profile_effect PRIVATE platform fx_core)
target_compile_options(profile_effect PRIVATE -Wall -Wextra)

# --- Testing
add_executable(test_dsp_tools)
target_sources(test_dsp_tools PRIVATE src/tests/test_dsp_tools.c)
target_link_libraries(test_dsp_tools PRIVATE unity::framework dsp_lib)
target_compile_options(test_dsp_tools PRIVATE -Wall -Wextra)

add_executable(test_amp_model)
target_sources(test_amp_model PRIVATE src/tests/test_amp_model.c)
target_link_libraries(test_amp_model PRIVATE unity::framework fx_core)
target_compile_options(test_amp_model PRIVATE -Wall -Wextra)

add_executable(test_metrics)
target_sources(test_metrics PRIVATE src/tests/test_metrics.c)
target_link_libraries(test_metrics PRIVATE unity::framework metrics)
target_compile_options(test_metrics PRIVATE -Wall -Wextra)

add_executable(test_fx_chain)
target_sources(test_fx_chain PRIVATE src/tests/test_fx_chain.c)
target_link_libraries(test_fx_chain PRIVATE unity::framework fx_core)
target_compile_options(test_fx_chain PRIVATE -Wall -Wextra)

add_executable(test_one_pole)
target_sources(test_one_pole PRIVATE src/tests/test_one_pole.c)
target_link_libraries(test_one_pole PRIVATE unity::framework dsp_lib)
target_compile_options(test_one_pole PRIVATE -Wall -Wextra)

add_executable(test_biquad)
target_sources(test_biquad PRIVATE src/tests/test_biquad.c)
target_link_libraries(test_biquad PRIVATE unity::framework dsp_lib)
target_compile_options(test_biquad PRIVATE -Wall -Wextra)

if(BUILD_HOST_APP)

	add_executable(pedal_processor)
	target_sources(pedal_processor PRIVATE src/pedal_processor.c src/ui/ui_listener.c src/analysis/scope_tap.c src/analysis/metrics_reporter.c)
	target_include_directories(pedal_processor PRIVATE src src/ui src/analysis)
	target_link_libraries(pedal_processor PRIVATE platform dsp_lib fx_core metrics portaudio)
	target_compile_options(pedal_processor PRIVATE -Wall -Wextra)

	if(MINGW)
		#target_link_options(pedal_processor PRIVATE -static-libgcc -static-libstdc++)
		target_link_options(pedal_processor PRIVATE -static)
	endif()

endif()

add_test(NAME test_dsp_tools COMMAND test_dsp_tools)
add_test(NAME test_one_pole COMMAND test_one_pole)
add_test(NAME test_biquad COMMAND test_biquad)
add_test(NAME render_gain_effect COMMAND render ${CMAKE_CURRENT_SOURCE_DIR}/src/analysis/test_signals/test_sine_647Hz_-8dBFS_32bit.wav 
				${CMAKE_CURRENT_BINARY_DIR}/gain_effect_test.wav distortion)
add_test(NAME test_metrics COMMAND test_metrics)
add_test(NAME test_fx_chain COMMAND test_fx_chain)
add_test(NAME test_amp_model COMMAND test_amp_model)

set(PY_SCRIPTS src/ui/control_panel.py src/analysis/spectrum.py src/analysis/oscilloscope.py)
set(PY_COPIES "")
foreach(script IN LISTS PY_SCRIPTS)
	get_filename_component(name ${script} NAME)          # e.g. spectrum.py
	set(dst "${CMAKE_CURRENT_BINARY_DIR}/${name}")
	add_custom_command(
		OUTPUT  "${dst}"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/${script}" "${dst}"
		DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${script}"
		COMMENT "Copying ${name} to the build directory")
	list(APPEND PY_COPIES "${dst}")
endforeach()
add_custom_target(copy_python_scripts ALL DEPENDS ${PY_COPIES})

# Firmware for the microcontroller, only when cross-compiling for it
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
	add_subdirectory(firmware/m7)
endif()

