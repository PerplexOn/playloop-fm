# USB line test 2 (test build, not a release)

For FM-1s where Setup always says "nothing on port" with a Launchpad connected. This is PlayLoop FM 2.8.1 with a small
measuring tool for the USB port. It shows up as version **2.8.1V**. It only watches a new device for 3 seconds before it
talks to it, so a working Launchpad takes about 3 seconds longer to light up than usual.

**Download:** [playloop-usb-test-2.fwsc](https://github.com/PerplexOn/playloop-fm/raw/usb-line-test/usb-test/playloop-usb-test-2.fwsc)

1. Back up your songs on the [mirror page](https://perplexon.github.io/playloop-fm/), then install the file like any other PlayLoop FM version.
2. Unplug everything from the FM-1. In Setup, set USB OUT to GRID.
3. Connect the charger and the Launchpad to the adapter first. When the Launchpad is lit, plug the adapter into the FM-1.
4. Wait 10 seconds, then take a photo of the two lines at the bottom of Setup. Do the Launchpad's lights go off or flicker at any point?
5. If you can, repeat steps 2 to 4 without the charger.

Example: `Launchpad: 00 N1 W3100` and `TEST2 A420 s1 r-3 c0`

- first two digits: the two data lines right now
- N: how often something showed up
- W: how long it stayed while the FM-1 only watched (ms)
- A: how long it stayed after the FM-1 started talking to it (ms), `-` if it never got that far
- s, r, c: which step failed and how

Afterwards you can go back to the normal [2.8.1](https://github.com/PerplexOn/playloop-fm/releases/tag/v2.8.1).
