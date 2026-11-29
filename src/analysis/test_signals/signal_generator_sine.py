import sys
import numpy as np
import soundfile as sf
from pathlib import Path

SAMPLE_RATE = 48000
LEVEL_DBFS = -8
DURATION = 5			# in seconds

frequency = 647			# in Hz - this is the default value, but the freq can be set at command line
amplitude = 10 ** (LEVEL_DBFS / 20)


if len(sys.argv) > 1:
	frequency = float(sys.argv[1])

sample_timepoint = np.arange(int(SAMPLE_RATE * DURATION)) / SAMPLE_RATE
signal = amplitude * np.sin(2 * np.pi * frequency * sample_timepoint)

script_dir = Path(__file__).resolve().parent
filename = f"test_sine_{frequency}Hz_{LEVEL_DBFS}dBFS_32bit.wav"
output_path = script_dir / filename

sf.write(filename, signal, SAMPLE_RATE, subtype="PCM_32")