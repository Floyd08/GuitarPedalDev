import numpy as np
import soundfile as sf

SAMPLE_RATE = 48000
AMPLITUDE = 0.4			
DURATION = 5			# in seconds
RANDO_SEED = 42			# because this is for testing, we want the same white noise each time
			
rng = np.random.default_rng(RANDO_SEED)
num_samples = int(SAMPLE_RATE * DURATION)
signal = AMPLITUDE * rng.uniform(-1.0, 1.0, num_samples)

filename = f"test_whitenoise_32bit.wav"
sf.write(filename, signal, SAMPLE_RATE, subtype="PCM_32")