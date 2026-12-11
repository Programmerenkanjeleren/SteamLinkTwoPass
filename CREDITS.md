# Credits

## RuBi, by Minty245

**https://github.com/Minty245/RuBi** (MIT licence)

SteamLinkTwoPass is the two-pass switch of RuBi, taken out on its own. The method, hooking Steam Link's NVENC
encoder from a SteamVR driver and setting two-pass on it, is RuBi's. All credit for it goes to RuBi's author.

What RuBi is: "full colour for Steam Link". Steam Link normally sends the Steam Frame its picture with the colour at
quarter resolution (4:2:0). RuBi sends the colour at full or half resolution (4:4:4 or 4:2:2), so red text, coloured
interface elements and fine saturated detail stay sharp instead of bleeding. It packs the extra colour into a taller
picture on the PC, and a small part on the headset rebuilds it. RuBi comes with a settings app and a set of
optional encoder settings: a bitrate multiplier, its own adaptive quantisation, NVENC presets, pacing switches, and
NVENC two-pass.

What was taken from RuBi (`pc/driver/rubi.cpp` at commit `6bc3b40`), reworked into `src/twopass.cpp`:

- the log,
- the patching of `driver_vrlink.dll`'s imports and of the NVENC function list,
- the two-pass switch on `nvEncInitializeEncoder` and `nvEncReconfigureEncoder`.

What was left out: everything else. If you want full colour or any of the other options, use RuBi itself.

RuBi's licence text is in `third_party/RUBI_LICENSE.txt`.

## Other third-party files

| File | From | Licence |
|---|---|---|
| `third_party/nvenc/nvEncodeAPI.h` | NVIDIA's NVENC API header, from FFmpeg's nv-codec-headers (n11.1.5.3) | MIT-style, in the header |
| `third_party/openvr/openvr_driver.h` | Valve's OpenVR driver header | BSD-3-Clause, `third_party/openvr/OPENVR_LICENSE.txt` |

Not affiliated with Valve, NVIDIA or the author of RuBi.
