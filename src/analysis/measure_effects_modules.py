import sys
from pathlib import Path
import soundfile
# from scipy.io import wavfile
import numpy
import spectrum

SILENCE_THRESHOLD = 1e-6        # -120 dBFS: anything quieter counts as silent
FFT_SIZE = 8192
PER_SIGNAL_TESTS = 2

def main():

	# Check 1: the folder to measure must be given on the command line
	if len(sys.argv) < 2:
		print("usage: python measure_effects_modules.py <folder of .wav files>", file=sys.stderr)
		return 2
	folder = Path(sys.argv[1])

	# Check 2: the folder must exist
	if not folder.is_dir():
		print(f"error: '{folder}' is not a folder", file=sys.stderr)
		return 2
	files = sorted(folder.glob("*.wav"))

	# Check 3: finding no files is a failure, not a pass
	if len(files) == 0:
		print(f"error: no .wav files found in '{folder}'", file=sys.stderr)
		return 1

	failures = 0

	for file in files:
		# print(file)
		data, rate = soundfile.read(file)
		info = soundfile.info(file)

		print(f"file tested: {info.name}")
		print(f"sample rate = {rate}")
		print(f"bits per sample = {info.subtype}")
		print(f"frames: {info.frames}")
		print(f"length in seconds: {info.duration}")

		if not numpy.all(numpy.isfinite(data)):
			nan_count = numpy.count_nonzero(numpy.isnan(data))
			inf_count = numpy.count_nonzero(numpy.isinf(data))
			print(f"FAIL {file.name} contains: {nan_count} NaN and {inf_count} infinite samples", file=sys.stderr)
			failures += 1
			continue

		peak = numpy.max(numpy.abs(data))
		if peak < SILENCE_THRESHOLD:
			print(f"FAIL {file.name}: output is silent (peak below -120 dBFS)", file=sys.stderr)
			failures += 1
			continue

		peak_dbfs = 20 * numpy.log10(peak)
		
		print(f"peak dbfs = {peak_dbfs}")

		power = spectrum.measured_power(data, FFT_SIZE)          # samples: a 1D array, 1.0 = full scale
		result = spectrum.measure(power, FFT_SIZE, rate)
		if result is None:
			print("no clear test tone (expected for noise or real guitar)")
			continue

		print(f"frequency: {result['freq_hz']} Hz")
		print(f"THD: {result['thd_percent']}")
		print(f"Aliases: {result['alias_dbc']}")
		print(f"other_dbc: {result['other_dbc']}")

		
	if failures > 0:
		print(f"{failures} of {len(files)} files failed", file=sys.stderr)
		return 1

	print(f"all {len(files)} files PASSED")

	return 0

if __name__ == "__main__":
	sys.exit(main())

