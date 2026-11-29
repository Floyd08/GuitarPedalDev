import sys
import numpy as np
import soundfile as sf

SAMPLE_RATE = 48000
AMPLITUDE = 0.9			
DURATION = 5			# in seconds
			
frequency = 647			# in Hz - this is the default value, but the freq can be set at command line

if len(sys.argv) > 1:
	frequency = float(sys.argv[1])

sample_timepoint = np.arange(int(SAMPLE_RATE * DURATION)) / SAMPLE_RATE
signal = AMPLITUDE * np.sin(2 * np.pi * frequency * sample_timepoint)

filename = f"test_sine_{frequency}Hz_32bit.wav"
sf.write(filename, signal, SAMPLE_RATE, subtype="PCM_32")