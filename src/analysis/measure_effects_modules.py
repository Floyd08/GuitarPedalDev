import sys
from pathlib import Path
import soundfile
import numpy
import spectrum

# usage: python measure_effects_modules.py <renders folder> <test signals folder>
#
# The renders folder holds one subfolder per effect, named as in the effect registry:
# renders/distortion/test_sine_647Hz_-8dBFS_32bit.wav
# Each render is compared with the test signal of the same name

SILENCE_THRESHOLD = 1e-6        # -120 dBFS: anything quieter counts as silent
PEAK_CEILING_DBFS = 12.0		# an unstable filter will grow out of control and smash through this
FFT_SIZE = 8192
DC_CEILING_DBFS = -60.0			# checks if the mean value is offset by a DC like offset
PER_SIGNAL_TESTS = 2

# --- Per-effect limits on the sine renders. (min, max); None means no limit on that side.
# Keyed by effect name, then by test signal file name without the .wav.
# Two kinds of number live here:
#   quality targets (alias_dbc, other_dbc): what you want, whatever the code does today
#   change detectors (thd_percent, level_db): bands around today's values, to catch breakage
LIMITS = {
	'distortion': {
		'test_sine_647Hz_-8dBFS_32bit': {
			'thd_percent': (15.0, 30.0),            # today 22.8%. The floor catches a bypassed effect
			'level_db':    (-0.2, 2.8),             # today +1.3 dB, so +/- 1.5 dB
		},
		'test_sine_4987.0Hz_-8dBFS_32bit': {
			'alias_dbc':   (None, -68.0),           # today -70.7 dBc; without oversampling it's -66, so this catches that
			'other_dbc':   (None, -60.0),           # today -67 dBc
		},
	},
}

UNITS = {'thd_percent': '%', 'level_db': ' dB', 'alias_dbc': ' dBc', 'other_dbc': ' dBc'}

def main():

	# Check 1: the folder to measure must be given on the command line
	if len(sys.argv) != 3:
		print("usage: python measure_effects_modules.py <renders folder> <test signals folder>", file=sys.stderr)
		return 2
	renders = Path(sys.argv[1])
	signals = Path(sys.argv[2])

	# Check 2: the folder must exist
	for folder in (renders, signals):
		if not folder.is_dir():
			print(f"error: '{folder}' is not a folder", file=sys.stderr)
			return 2

	# Check 3: finding no files is a failure, not a pass
	effect_folders = sorted(path for path in renders.iterdir() if path.is_dir())
	files = [file for folder in effect_folders for file in sorted(folder.glob("*.wav"))]
	if len(files) == 0:
		print(f"error: no .wav files found in '{folder}'", file=sys.stderr)
		return 1

	failures = 0

	for effect_folder in effect_folders:

		effect = effect_folder.name
		effect_limits = LIMITS.get(effect)
		if effect_limits is None:
			print(f"warning: no limits for '{effect}', so only the safety checks apply", file=sys.stderr)
			effect_limits = {}

		for file in sorted(effect_folder.glob("*.wav")):

			problems = check_file(file, signals / file.name, effect_limits.get(file.stem, {}))

			if problems:
				failures += 1
				for problem in problems:
					print(f"FAIL {effect}/{file.name}: {problem}", file=sys.stderr)

	if failures > 0:
		print(f"{failures} of {len(files)} files failed", file=sys.stderr)
		return 1

	print(f"all {len(files)} files PASSED")
	return 0

def check_file(file, source, limits):
	"""Measures one render. Prints what it measured, and returns a list of problems; empty means it passed."""

	problems = []
	data, rate = soundfile.read(file)

	# NaN or Inf makes every other measurement meaningless, so stop here
	if not numpy.all(numpy.isfinite(data)):
		nan_count = numpy.count_nonzero(numpy.isnan(data))
		inf_count = numpy.count_nonzero(numpy.isinf(data))
		return [f"contains {nan_count} NaN and {inf_count} infinite samples"]

	peak = numpy.max(numpy.abs(data))
	if peak < SILENCE_THRESHOLD:
		return ["output is silent (peak below -120 dBFS)"]

	# The renderer promises the output is as long as its input
	if not source.is_file():
		problems.append(f"no test signal named '{source.name}' in '{source.parent}' to compare the length with")
	else:
		expected_frames = soundfile.info(source).frames
		if len(data) != expected_frames:
			problems.append(f"length is {len(data)} frames, but the test signal has {expected_frames}")

	peak_dbfs = to_db(peak)
	if peak_dbfs > PEAK_CEILING_DBFS:
		problems.append(f"peak is {peak_dbfs:+.1f} dBFS, above the {PEAK_CEILING_DBFS:+.1f} dBFS ceiling")

	dc_dbfs = to_db(abs(numpy.mean(data)))
	if dc_dbfs > DC_CEILING_DBFS:
		problems.append(f"DC offset is {dc_dbfs:.1f} dBFS, above the {DC_CEILING_DBFS:.1f} dBFS limit")

	# The tone measurements. Noise and guitar have no clear tone; that's only a problem if limits expect one
	power = spectrum.measured_power(data, FFT_SIZE)          # samples: a 1D array, 1.0 = full scale
	result = spectrum.measure(power, FFT_SIZE, rate)

	summary = f"{file.parent.name}/{file.name}: peak {peak_dbfs:+.1f} dBFS, DC {dc_dbfs:.1f} dBFS"
	if result is None:
		print(f"{summary}, no clear test tone")
		if limits:
			problems.append("expected a test tone to measure against its limits, but found none")
		return problems

	print(f"{summary}, tone {result['freq_hz']:.1f} Hz at {result['level_db']:+.2f} dB, "
	      f"THD {show(result['thd_percent'], '%')}, aliasing {show(result['alias_dbc'], ' dBc')}, "
	      f"other {show(result['other_dbc'], ' dBc')}")

	for key, (low, high) in limits.items():
		value = result.get(key)
		unit = UNITS.get(key, '')
		if value is None:
			problems.append(f"{key} could not be measured, but it has a limit")         # e.g. aliases hidden under harmonics
		elif low is not None and value < low:
			problems.append(f"{key} is {value:.2f}{unit}, below the minimum of {low}{unit}")
		elif high is not None and value > high:
			problems.append(f"{key} is {value:.2f}{unit}, above the maximum of {high}{unit}")

	return problems

def to_db(amplitude):
	"""Amplitude to dB, where 1.0 is 0 dB. Exactly 0 gives -inf rather than a divide-by-zero warning."""
	if amplitude <= 0:
		return float('-inf')
	return 20 * numpy.log10(amplitude)


def show(value, unit):
	"""Formats a measurement that may be None, which spectrum.measure uses for 'not applicable'."""
	if value is None:
		return "n/a"
	return f"{value:.2f}{unit}"

if __name__ == "__main__":
	sys.exit(main())

