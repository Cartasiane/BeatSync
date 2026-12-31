"""Render the 85 BPM cursor-wrap test case. Requires numpy. No audio output."""
# SPDX-License-Identifier: AGPL-3.0-or-later
import sys
import numpy as np


def main(dest):
    # Each 6 kHz sample spans eight frames of the external input fixture.
    t = np.arange(6000 * 120) / 6000
    age = (t * 85 / 60 + 1e-9) % 1 * 60 / 85
    phase = 2 * np.pi * (55 * age + 3 * (1 - np.exp(-60 * age)))
    y = 18000 * np.sin(phase) * np.exp(-14 * age)
    y += np.random.default_rng(11).uniform(-4500, 4500, len(t)) * np.exp(-90 * age)
    stereo = np.repeat(y.astype("<i2")[:, None], 2, axis=1)
    with open(dest, "xb") as out:
        stereo.repeat(8, axis=0).tofile(out)


if __name__ == "__main__":
    main(sys.argv[1])
