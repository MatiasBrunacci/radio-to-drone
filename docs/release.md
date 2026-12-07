# Release preparation

The planned route is a [Firmware Hub link card](https://thefirmwarehub.com/submit/) leading to the official download page. The card metadata and startup capture are included. Add the public installer or download URL once it exists. Confirm the download links to the corresponding source revision and carries the licensing notices.

## Hardware checks

The release tree selects the `FM-1_81` identity family for Radio To Drone. The Firmware Hub catalog showed the current alpha identity `FM-1_81000152` and the planned 1.0 identity `FM-1_81010000` outside other listed or reserved ranges when checked. Confirm the final package identity and loader before submission.

On real hardware, verify installation from V15 and from a second firmware, plus changing back to a known firmware. Confirm Wi-Fi, sound output and recovery. Record which FM-1 and flash revision were tested. These installation checks are pending for the release candidate.

The existing demo generates sounds from code. If a future build bundles a preset with samples, make sure the samples are cleared for redistribution and update the `sounds` entry in `fmhub.json` before submitting.
