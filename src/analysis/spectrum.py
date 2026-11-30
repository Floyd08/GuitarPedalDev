"""Measuring a test tone from its spectrum. Pure maths: numpy only.

oscilloscope.py uses this on the live stream from the effect program, and a
measurement script can use it on a recording. Nothing in here knows about Qt,
sockets or the panel, so both get exactly the same numbers.

The spectra
    Every spectrum here is a POWER spectrum (the squared size of each FFT
    point), made with the measurement window (measure_window()), and scaled so
    a sine wave that peaks at 1.0 reads 1.0, which is 0 dB. Make one from a
    recording with measured_power(), or one block at a time with block_power().

    A place in a spectrum is given in points (FFT bins). Point k is
    k * sample_rate / size Hz, where size is the FFT size (the number of
    samples per block). Places between two points are fractional: 170.67 is
    two thirds of the way from point 170 to point 171.

Typical use from a script:

    import spectrum

    power = spectrum.measured_power(samples, 8192)          # samples: a 1D array, 1.0 = full scale
    result = spectrum.measure(power, 8192, 48000)
    if result is None:
        print("no clear test tone")
    elif result["alias_dbc"] is not None and result["alias_dbc"] > -80:
        print(f"too much aliasing: {result['alias_dbc']:.1f} dBc")

For a test tone, use a frequency that the sample rate isn't a whole number of
times (1234 Hz at 48 kHz, not 1000 Hz). Otherwise every alias lands on a real
harmonic, and they can't be told apart (see harmonic_positions()).
"""
import functools
import math

import numpy as np


# The harmonics measure() looks for, from the 2nd up to this one. Those below
# half the sample rate are real harmonics. Those above it can't exist in the
# output, so wherever they would fold back to is where aliasing shows up.
MAX_HARMONIC = 50

# The measurements don't use an ordinary window. They use a Kaiser window,
# which keeps a tone's leakage below about -150 dB everywhere outside its lobe.
# Every ordinary window leaks more than that somewhere (Hann close to the tone,
# Blackman-Harris far from it), and the leakage would be counted as distortion.
# MEASURE_SPREAD is how many points either side of a tone's peak its lobe covers
# with this window.
MEASURE_KAISER_BETA = 20
MEASURE_SPREAD = 8

# Anything below this frequency (and DC) is ignored when looking for a tone,
# and left out of "other".
LOWEST_HZ = 20

# dB results are never reported lower than this. (A spectrum with nothing at
# all in it would otherwise give about -3000 dB.)
DB_FLOOR = -200.0

# The windows make_window() knows, for displaying a spectrum.
WINDOW_NAMES = ("Hann", "Blackman-Harris", "Flat top", "Rectangular")


# ---------------------------------------------------------------------------
# Windows and power spectra
# ---------------------------------------------------------------------------
def make_window(name, n):
    """A window for DISPLAYING a spectrum (the measurements use
    measure_window()). A block cut out of a signal starts and stops abruptly,
    which smears every tone across the whole spectrum. A window fades the block
    in and out to stop that. Each one trades sharpness of the peaks against how
    far down the smearing is pushed. name is one of WINDOW_NAMES."""
    k = 2 * np.pi * np.arange(n) / n
    if name == "Hann":
        return 0.5 - 0.5 * np.cos(k)
    if name == "Blackman-Harris":
        return 0.35875 - 0.48829 * np.cos(k) + 0.14128 * np.cos(2 * k) - 0.01168 * np.cos(3 * k)
    if name == "Flat top":
        return (0.21557895 - 0.41663158 * np.cos(k) + 0.277263158 * np.cos(2 * k)
                - 0.083578947 * np.cos(3 * k) + 0.006947368 * np.cos(4 * k))
    return np.ones(n)                   # "Rectangular": no window at all


@functools.lru_cache(maxsize=8)
def measure_window(size):
    """The Kaiser window the measurements use, for blocks of size samples.
    Made once per size and then remembered. It is read-only, because every
    caller shares the same array."""
    window = np.kaiser(size, MEASURE_KAISER_BETA)
    window.flags.writeable = False
    return window


def block_power(blocks, window):
    """The power spectrum of one block of samples (a 1D array), or of each
    block in a 2D array (one block per row), through the given window. Scaled
    so a sine that peaks at 1.0 reads 1.0 (0 dB), whatever the window."""
    spectrum = np.fft.rfft(blocks * window, axis=-1) * (2 / window.sum())
    return spectrum.real ** 2 + spectrum.imag ** 2


def measured_power(samples, size):
    """The averaged power spectrum of a whole recording, ready for measure().

    The recording is cut into blocks of size samples, each starting half a
    block after the last (the same as the panel does with the live stream),
    and the power spectra of all the blocks are averaged. Samples left over at
    the end, too few for another block, are not used.

    samples is a 1D array of samples (1.0 = full scale). size is the FFT size:
    any whole number, though a power of 2 is fastest. Bigger gives finer
    frequency detail. Raises ValueError if the recording is shorter than one
    block, or contains NaN or infinite samples (which would spoil every
    measurement, and usually mean a filter has blown up)."""
    samples = np.asarray(samples, dtype=np.float64)
    if samples.ndim != 1:
        raise ValueError(f"samples must be a 1D array, not {samples.ndim}D (for stereo, pass one channel)")
    if len(samples) < size:
        raise ValueError(f"the recording has {len(samples)} samples, fewer than one block of {size}")
    bad = np.flatnonzero(~np.isfinite(samples))
    if len(bad):
        raise ValueError(f"the recording has {len(bad)} NaN or infinite samples (the first at sample {bad[0]})")

    hop = size // 2
    window = measure_window(size)
    # A view of the recording as overlapping blocks, one per row. No copying.
    blocks = np.lib.stride_tricks.sliding_window_view(samples, size)[::hop]
    # Transformed a batch at a time, to keep memory use down on long recordings.
    total = np.zeros(size // 2 + 1)
    for first in range(0, len(blocks), 32):
        total += block_power(blocks[first:first + 32], window).sum(axis=0)
    return total / len(blocks)


def noise_bandwidth(size):
    """How many points of the spectrum a tone's power is counted over, when
    its lobe is summed: the measurement window's "noise bandwidth". Dividing a
    lobe's sum by this gives the tone's true power."""
    window = measure_window(size)
    return size * float((window ** 2).sum()) / float(window.sum()) ** 2


# ---------------------------------------------------------------------------
# Finding a tone
# ---------------------------------------------------------------------------
# A windowed tone doesn't land on one point of the spectrum. It is spread over
# a few points either side, its "lobe". So a tone is measured over its whole
# lobe: its power is the sum of the points, and its frequency is their centre
# of gravity. That reads true wherever the tone falls between two points.
def lobe(power, place):
    """The first and last point of the lobe around a place (a fractional
    point number). Never includes point 0 (DC) or the last point."""
    centre = int(round(place))
    return max(centre - MEASURE_SPREAD, 1), min(centre + MEASURE_SPREAD, len(power) - 2)


def stands_clear(power, k):
    """Whether point k is the top of a tone. A tone stands well clear of the
    spectrum either side of it. Noise doesn't: its highest point is only a
    little above its neighbours, and "measuring" that would give numbers that
    mean nothing. So compare the top with the typical level just outside the
    tone's lobe: it must be at least 15 dB clear (and above -160 dB)."""
    spread = MEASURE_SPREAD
    beside = np.concatenate((power[max(k - spread - 10, 1):max(k - spread - 1, 1)],
                             power[k + spread + 2:k + spread + 11]))
    return len(beside) > 0 and power[k] >= 1e-16 and power[k] >= 30 * float(np.median(beside))


def centre_of(power, k):
    """The centre of gravity of the lobe around point k, as a fractional point number."""
    first, last = lobe(power, k)
    points = power[first:last + 1].astype(np.float64)
    return float((np.arange(first, last + 1) * points).sum()) / max(float(points.sum()), 1e-300)


def find_tone(power, size, sample_rate):
    """The strongest tone in a spectrum, as a fractional point number, or None
    if there is no clear tone."""
    lowest = max(1, math.ceil(LOWEST_HZ * size / sample_rate))
    k = lowest + int(np.argmax(power[lowest:len(power) - 1]))
    if not stands_clear(power, k):
        return None
    return centre_of(power, k)


def reference_tone(powers, size, sample_rate):
    """The test tone that harmonics and aliases are worked out from, when
    there are several spectra of the same moment (the panel's channels A and
    B, or a recording of an effect's input and output). It is the tone in the
    first spectrum that has one, so put the clean input first. Spectra that
    are None are skipped. Returns a fractional point number, or None."""
    for power in powers:
        if power is not None:
            centre = find_tone(power, size, sample_rate)
            if centre is not None:
                return centre
    return None


def harmonic_positions(centre, size):
    """Where each harmonic of a tone at point centre (the 2nd to the
    MAX_HARMONIC-th) shows up in a spectrum of FFT size size. Returns a list
    of dicts:
        n       which harmonic
        true    where it really is (a fractional point number). This can be
                far above the top of the spectrum
        place   where it shows up. For a harmonic below half the sample rate
                that is where it really is. For one above, it is where it
                folds back to (aliases), as if reflected back and forth
                between 0 and half the sample rate
        folded  True if it is above half the sample rate, so anything at its
                place is aliasing
        hidden  True if it folds onto the tone or a real harmonic, where it
                can't be told apart from them. This happens when the sample
                rate is a whole number of times the tone's frequency. (Also if
                it folds onto 0 Hz or half the sample rate.)
    Everything is in points (multiply by sample_rate / size for Hz)."""
    half = size / 2
    positions = []
    for n in range(2, MAX_HARMONIC + 1):
        true = n * centre
        place = true
        if true >= half:
            place = true % size
            if place > half:
                place = size - place
        positions.append({"n": n, "true": true, "place": place, "folded": true >= half})

    # The places an alias can't be seen at: on the tone, on a real harmonic,
    # or on 0 Hz or half the sample rate (the two ends, which the measurements
    # leave out).
    unseen = np.array([0.0, half, centre] + [p["place"] for p in positions if not p["folded"]])
    for p in positions:
        p["hidden"] = p["folded"] and float(np.abs(unseen - p["place"]).min()) < MEASURE_SPREAD
    return positions


# ---------------------------------------------------------------------------
# Measuring a tone
# ---------------------------------------------------------------------------
def measure(power, size, sample_rate, reference=None):
    """Measure the test tone in a spectrum (made by measured_power() or
    block_power() with measure_window()).

    reference is where the tone is (a fractional point number), from
    reference_tone(). Leave it out to use the strongest tone in this spectrum.
    Pass it when measuring an effect's output against its input, so the
    output's tone is looked for where the input's is, and its harmonics and
    aliases are worked out from the input's frequency.

    Every point of the spectrum is given to one of four groups, and each
    group's power is compared with the tone's:
        the tone        the lobe around the tone
        harmonics       the lobes around its real harmonics       -> thd_percent
        aliases         the lobes where its harmonics above half
                        the sample rate fold back to              -> alias_dbc
        everything else noise, hum, and any other unwanted tones
                        (for example from images left by poor
                        oversampling)                             -> other_dbc

    Returns None if there is no clear tone there. Otherwise a dict of numbers:
        freq_hz         the tone's frequency
        level_db        its level, in dB (0 dB = a sine that peaks at 1.0)
        thd_percent     the power of its real harmonics compared with its own,
                        as a percentage of its amplitude. None if none of its
                        harmonics is below half the sample rate
        alias_dbc       the power at its alias positions, in dB relative to the
                        tone ("dBc"). Lower is better. Noise that falls at those
                        positions counts too, so a noisy signal gives this a
                        floor. None if none of the harmonics folds (a low tone),
                        or if every one that does is hidden (see aliases_hidden)
        aliases_hidden  True if harmonics fold, but every one lands on a real
                        harmonic, so aliasing can't be measured at this
                        frequency (see harmonic_positions())
        other_dbc       everything else, in dB relative to the tone
    dB values are never lower than DB_FLOOR. THD and the dBc values only mean
    something when the input is a single sine.
    """
    bins = len(power)
    if reference is None:
        reference = find_tone(power, size, sample_rate)
        if reference is None:
            return None

    # Find the tone's peak in this spectrum, near the reference.
    first, last = lobe(power, reference)
    k = first + int(np.argmax(power[first:last + 1]))
    if not stands_clear(power, k):
        return None
    centre = centre_of(power, k)
    positions = harmonic_positions(centre, size)

    def lobes(places):
        mask = np.zeros(bins, dtype=bool)
        for place in places:
            first, last = lobe(power, place)
            mask[first:last + 1] = True
        return mask

    # DC (an offset) and its lobe, and anything below LOWEST_HZ, belong to no
    # group. Without this, an asymmetric effect's offset would be counted as
    # aliasing whenever an alias lands near 0 Hz (at small FFT sizes).
    low_end = max(MEASURE_SPREAD + 1, math.ceil(LOWEST_HZ * size / sample_rate))

    tone_mask = lobes([centre])
    harmonic_mask = lobes([p["place"] for p in positions if not p["folded"]]) & ~tone_mask
    alias_mask = lobes([p["place"] for p in positions if p["folded"] and not p["hidden"]]) & ~(tone_mask | harmonic_mask)
    alias_mask[:low_end] = False
    other_mask = ~(tone_mask | harmonic_mask | alias_mask)
    other_mask[:low_end] = False
    other_mask[bins - 1] = False

    power = np.asarray(power, dtype=np.float64)
    tone = float(power[tone_mask].sum())

    def dbc(part):
        """A power as dB relative to the tone ("dB relative to the carrier")."""
        return max(10 * math.log10(max(part, 1e-300) / tone), DB_FLOOR)

    folded = [p for p in positions if p["folded"]]
    hidden = bool(folded) and all(p["hidden"] for p in folded)
    real = any(not p["folded"] for p in positions)
    return {
        "freq_hz": centre * sample_rate / size,
        # The lobe's sum counts the tone's power several times over (once per
        # point it is spread across). The noise bandwidth is how many.
        "level_db": max(10 * math.log10(tone / noise_bandwidth(size)), DB_FLOOR),
        "thd_percent": 100 * math.sqrt(float(power[harmonic_mask].sum()) / tone) if real else None,
        "alias_dbc": dbc(float(power[alias_mask].sum())) if folded and not hidden else None,
        "aliases_hidden": hidden,
        "other_dbc": dbc(float(power[other_mask].sum())),
    }
