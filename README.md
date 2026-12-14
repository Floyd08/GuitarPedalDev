# GuitarPedalDev
[![CircleCI](https://dl.circleci.com/status-badge/img/circleci/LisWcf6uJdrDoDCedxeDau/R7cMrPBP8vmt9QnGvP1kMU/tree/main.svg?style=svg)](https://dl.circleci.com/status-badge/redirect/circleci/LisWcf6uJdrDoDCedxeDau/R7cMrPBP8vmt9QnGvP1kMU/tree/main)

A software engine meant to run my own multi-effects unit

This project was originally intended as space to experiment with Audio effects for guitar, with the ultimate goal being to deploy those effects to a multi-effects pedal. It has since grown into a desktop effects app that integrates PortAudio to capture signal from an audio interface. Future work will expand and improve the CI pipeline to deploy these same effects in an image I can flash to a Daisy Seed 3.

# How to get started:
The application should build and run on Windows, Mac, and Linux with a few prerequisites.

| OS | Install first |
| --- | --- |
| Windows | MSYS2 with the MinGW-w64 GCC toolchain, CMake, and an ASIO driver for your interface (ASIO4ALL if it has none) |
| macOS | Xcode command-line tools (`xcode-select --install`), CMake (`brew install cmake`) |
| Linux (Ubuntu/Debian) | `build-essential`, `cmake`, `pkg-config`, `libasound2-dev`, `libjack-jackd2-dev` |
| All (for the panels) | Python 3.12 or newer, then `pip install -r requirements-ui.txt` |

So to use this yourself you can clone the repo, open a terminal at the project root, and run the following commands:

	Windows -> 		cmake -S . -B build -G "MinGW Makefiles"
					cmake --build build

	Mac/Linux -> 	cmake -S . -B build
					cmake --build build

Once you have the app built, you can run it from /build folder with the following command

	./pedal_processor "<device name>"
	OR
	./pedal_processor "<input device>" "<output device>"

If you aren’t sure of the exact name of your Audio Device, you can run the application with no arguments and the app should ask you if you want a list of all detected audio devices so you can get a name that PortAudio will recognize.

The UI must be started separately, but CMake will copy control_panel.py into the /build folder. You may need to update your Python distribution and add numpy and PySide6 to get this to run, but you can do that from the project root with:

	pip install -r requirements-ui.txt

You can start it before or after pedal_processor with:
	python control_panel.py (python3 on macOS and Linux)
You can also run oscilloscope.py, to start the UI for the analysis tools so you can visualise the wave form, examine the frequency spectrum, and run test signals through the effects chain.

The app will load the default signal chain (Compressor > Distortion > Amp Head > Phaser > Reverb > Tremolo > Amp Cab > Master_effects), and for the moment the UI has no way to change that, so to access other effects you would have to edit this in main, in pedal_processor.c. A future update will make this possible from the UI.


# Application structure in brief:

pedal_processor.c is where it all happens. It has a main and a callback function. Main initializes everything needed for Audio processing, finds the given audio interface and gets its details from the OS, configures the audio stream, and then starts it.

callback runs repeatedly as audio arrives. It hands off pointers to input and output buffers to a series of processing objects, and the signal path is the order in which these objects are appended to the chain. 

Each "engine" processes output in blocks, defined by "FRAMES_PER_BUFFER" in pedal_processor.h

gain_effects handles the creation and initialization of a distortion engine object. This object takes a complete audio buffer and handles any processing that needs to happen on the entire buffer(like oversampling). The engine handles any buffer level processing, and then loops through a set of distortion_stages.

EQ_effects implements a 3 band equalization effect, with sweep controls for the Bass, Mid, and Treble bands

Compressor_effects implements a compressor with five parameters: Attack, Release, Makeup gain, threshold, and ratio.

Delay_effects implements a 3 parameter delay(Dry/Wet, Delay time, Echo)

Modulation_effects implements Chorus, Flanger, and Phaser
	- Chorus parameters: Dry/Wet mix, Rate, Depth
	- Flanger parameters: Rate, Depth, feedback, feedforward, blend, tone(hpf)
	- Phaser parameters: Rate, Depth, Dry level, Wet level

Reverb_effects implements two reverb designs.
	- 5 allpass filters in series
	- A Freeverb implementation (8 comb filters in parallel, into 4 allpass in series)

Amplitude_effects implements Tremolo and Harmonic Tremolo
	- Parameters for both effects: Rate, depth, Dry/Wet mix

Master_effects handles Master control of the application, and for now handles only Master Volume, which is processed at the very end of the signal chain.

The signal chain is defined at startup in main, and callback routes audio through each module by looping though the fx_chain

# User Interface
The application has a very simple UI written in Python. This UI sends control signals to 127.0.0.1 with UDP, and the C application has a control layer(ui_listener.c) that parses these control signals and updates some shared memory. This has since been expanded to read control definitions from each effects module, and generate the desired controls on a virtual control panel. This has since been upgraded to display live parameter values, and to more intelligently organize control sets into sub panels(and it's colour coded!) 

On the subject of threading:
The main function of pedal_processor starts the Audio stream, which then runs on a separate thread(callback) while Main blocks until the stream is closed. 
ui_listener runs on its own thread, and this frees it from any real-time constraints. The control layer uses atomic operations to make changes to shared parameter variables that callback can read atomically.
