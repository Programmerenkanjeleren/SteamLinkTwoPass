# SteamLinkTwoPass

A small SteamVR driver for Windows that turns on NVENC **two-pass encoding** for Steam Link's stream to the Steam
Frame. The encoder looks at each picture once at quarter resolution and then spends its bits better. That is all it
does: the picture, its size, the bitrate and everything on the headset stay Steam Link's own, and nothing is
installed on the headset.

> ## Credits
>
> **This is the two-pass switch of [RuBi](https://github.com/Minty245/RuBi) by Minty245, taken out on its own.**
> The method is RuBi's, and all credit for it goes there.
>
> RuBi is "full colour for Steam Link": it sends the Steam Frame colour at full resolution (4:4:4 or 4:2:2 instead
> of the usual 4:2:0), so red text and fine coloured detail stay sharp. It comes with a settings app, a part for
> the headset, and optional encoder settings. Two-pass is one of those settings, and the only thing this driver
> takes from it. If you want full colour or the other options, use RuBi itself.
>
> Details in [CREDITS.md](CREDITS.md). RuBi is MIT licensed; so is this.

## Requirements and limits

- Windows 10 or 11, SteamVR with Steam Link, a Steam Frame.
- **NVIDIA GPU only.** It hooks NVENC. On an AMD or Intel GPU Steam Link uses another encoder and this driver does
  nothing.
- HEVC streams only. Other codecs pass through untouched.
- **Not supported by Valve.** It changes how Steam Link's encoder is called, in the memory of the running SteamVR
  only. No file of Steam or SteamVR is changed, and closing SteamVR undoes it. A Steam Link update can stop it from
  working; the log then says what it found and Steam Link runs as it is.
- Use one encoder hook at a time: while RuBi or Steam Link Pyrowave is loaded in SteamVR this driver stays out.
- No ready-made download: you build it yourself from this source (one file, a few seconds).

## Build

With CMake, Ninja and MinGW-w64 GCC (for example WinLibs) on the PATH, in this folder:

```
cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Install

Close SteamVR, then double-click `Install.cmd`. It shows where the driver comes from, copies it to
`%LOCALAPPDATA%\Programs\SteamLinkTwoPass`, registers it with SteamVR and writes the setting file if it is missing.
No administrator rights. `Uninstall.cmd` (SteamVR closed) takes it out again; the setting and the log are kept.

## Using it

| What | Where |
|---|---|
| Setting | `%LOCALAPPDATA%\SteamLinkTwoPass\twopass.txt`: `two_pass=1` (on, also when the file is missing) or `two_pass=0` |
| When it applies | From the next stream start (reconnect the Frame or restart SteamVR) |
| Off switch | An empty file `%TEMP%\steamlink_twopass_off`, checked when SteamVR starts: the driver hooks nothing |
| Log | `%LOCALAPPDATA%\SteamLinkTwoPass\logs\twopass.log` |

A stream with two-pass on logs `two-pass (quarter resolution) is on for this stream`. If NVENC refuses two-pass, at
the start or at a later reconfigure, the stream goes on with Steam Link's own settings and the log says so.

## What it costs

Measured on one PC (RTX 5080, Ryzen 7 9800X3D) on 2026-12-11, from Steam Link's own timing captures
(`vrlink_aftm_*.csv` in Steam's `logs` folder):

| | Encode time, median (95 %) |
|---|---|
| Steam Link's own | 1.8-2.0 ms (2.1 ms) |
| With this driver, in iRacing | 2.1 ms (2.3 ms) |

In 7.5 minutes of iRacing at 96 Hz with this driver the stream delivered the full 96 frames per second, and Steam
Link's log put 9 held-back frames of about 43 000 down to the encoder (3674 to the GPU's rendering). The picture
was judged a very large improvement there. Not measured: the same stretch of track with two-pass on and off at the
same refresh rate. Your results depend on the PC, the game and the bitrate.

## How it works

`src/twopass.cpp`, one file. When `driver_vrlink.dll` (Steam Link) is loaded in `vrserver`, its imports of
`GetProcAddress` / `NvEncodeAPICreateInstance` are pointed at the driver, so the NVENC function list Steam Link
receives has the driver's `nvEncInitializeEncoder` and `nvEncReconfigureEncoder`. Both pass Steam Link's parameters
on as a copy with `rcParams.multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION`. Steam Link reconfigures the encoder on
nearly every frame, so the switch is put on each reconfigure of the stream it was accepted for.

## AI disclosure

Written with substantial help from Anthropic's Claude, directed and tested on the hardware by the owner.

## Licence

MIT, see [LICENSE](LICENSE). Derived from RuBi (MIT, `third_party/RUBI_LICENSE.txt`); third-party headers are listed
in [CREDITS.md](CREDITS.md). Not affiliated with Valve, NVIDIA or the author of RuBi.
