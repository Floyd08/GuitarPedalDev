import numpy as np
import soundfile as sf
from pathlib import Path

SAMPLE_RATE = 48000
LEVEL_DBFS = -8		
DURATION = 5			# in seconds
RANDO_SEED = 42			# because this is for testing, we want the same white noise each time

amplitude = 10 ** (LEVEL_DBFS / 20)


rng = np.random.default_rng(RANDO_SEED)
num_samples = int(SAMPLE_RATE * DURATION)
signal = amplitude * rng.uniform(-1.0, 1.0, num_samples)

script_dir = Path(__file__).resolve().parent
filename = f"test_whitenoise_{LEVEL_DBFS}dBFS_32bit.wav"
output_path = script_dir / filename

sf.write(filename, signal, SAMPLE_RATE, subtype="PCM_32")