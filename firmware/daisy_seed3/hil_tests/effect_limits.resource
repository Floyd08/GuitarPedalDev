*** Settings ***
Documentation     The most each effect may cost on the Seed, as a percentage of the 2.67 ms budget for
...               one 128-sample buffer. "Effects Profile On The Seed" fails if any effect goes over
...               its limit, or if an effect has no limit here, so a slowdown can't slip through.
...
...               Each limit is the median measured on 2026-12-30, plus 10% and 0.1 points, so normal
...               run-to-run variation passes. After making an effect faster, lower its limit to
...               the new measurement plus the same margin, in the same commit.

*** Variables ***
&{EFFECT_LIMITS}    compressor=5.6            # measured 4.956%
...                 EQ=1.4                    # measured 1.119%
...                 distortion=51.6           # measured 46.741%
...                 bitcrusher=2.1            # measured 1.741%
...                 tube_amp_head=73.4        # measured 66.552%
...                 chorus=4.0                # measured 3.505%
...                 flanger=4.4               # measured 3.859%
...                 phaser=62.3              # measured 51.240%
...                 delay=1.4                 # measured 1.174%
...                 series_ap_reverb=9.5      # measured 8.476%
...                 freeverb_reverb=22.5      # measured 20.318%
...                 tremolo=2.7               # measured 2.297%
...                 harmonic_tremolo=3.5      # measured 3.061%
...                 tube_amp_cab=4.0          # measured 3.510%
...                 amp_model=77.5            # measured 70.282%
...                 master_effects=0.2        # measured 0.062%
