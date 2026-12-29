# BlackShark Tray for Arch Linux

![BlackShark Tray for Linux](docs/preview.png)

Tray battery monitor and audio controls for the **Razer BlackShark V2 HyperSpeed**.
Supports the **2.4 GHz USB receiver (`1532:0565`)** and **USB-C wired mode (`1532:056e`)**.
It automatically re-detects the headset when switching modes and prefers the USB-C
connection when both answer. Bluetooth battery monitoring and other BlackShark
models are not supported.

## Run the AppImage

1. Keep `dist/BlackShark-Tray-x86_64.AppImage` in a permanent folder. Run it from
   your file manager, or launch `./dist/BlackShark-Tray-x86_64.AppImage`.
2. For battery and EQ access, install the narrowly scoped USB permission rule once:

   ```sh
   sudo install -m 644 dist/71-blackshark-tray.rules /etc/udev/rules.d/71-blackshark-tray.rules
   sudo udevadm control --reload-rules
   ```

   Then unplug/reconnect the receiver or USB-C cable. The app also has a button
   that copies an equivalent setup command, so the AppImage can be used without
   the separate rule file. Do not run the app itself with `sudo`.
3. Under **Settings → Login & tray**, enable **Start at login** and optionally **Start in the tray
   only**. Close the window to keep monitoring; use **Quit** in the tray menu to
   stop it. If the AppImage is moved, toggle **Start at login** off and back on
   from its new location.

The tray icon shows the battery percentage; hover for the connection and charging
status. If Plasma puts the icon in the overflow menu, set **BlackShark Tray** to
**Always shown** in the system tray settings.

This lightweight Arch AppImage uses system Qt (`qt6-base`, plus `qt6-wayland`
for native Wayland and `qt6-svg` for the application icon). A desktop tray host
is required for tray-only operation. For systems without FUSE, run the AppImage
with `APPIMAGE_EXTRACT_AND_RUN=1`.

## Audio

- **Headset EQ:** Game, Movie, Music and Custom are the same onboard slots as
  the headset’s SmartSwitch button. The active preset updates after you press
  the button. Flat (DSP bypass) is also available from the app.
- **Custom EQ:** In **Sound**, pick **Custom** to read the curve currently stored
  on the headset, or start from any displayed curve. Drag a point or edit a
  gain field (31 Hz to 16 kHz, −9 to +6 dB), then click **Save to headset**.
  This selects Custom and writes it to the onboard slot; subsequent
  SmartSwitch cycles use the curve you saved. Factory curves in the editor
  are visual approximations, but the factory presets themselves run on the
  headset unchanged.
- **Spatial audio:** Select **Spatial 7.1** under **Sound → Playback mode**.
  PipeWire keeps the stereo front channels tonally unchanged at the same level
  as Stereo mode, blends center dialogue into both ears, and uses the KEMAR HRTF
  to position discrete side and rear channels. Summed peaks that exceed full
  scale are reduced equally in both ears. It is **not** Razer THX
  Spatial Audio. The toggle requires `pipewire-audio`, `pipewire-pulse`,
  `wireplumber`, `libpulse` and `libmysofa`. It selects **BlackShark Spatial
  (7.1)** as the default audio output while active. If a game uses an explicitly
  selected output, select **BlackShark Spatial (7.1)** in the game and enable
  surround output if available. If a game already has its own headphone
  spatializer or HRTF mode, use that with **Stereo** instead of stacking the
  two effects. Disabling spatial audio or quitting the app removes the virtual
  output.

## Microphone and power

- **Mic → Microphone input:** Change the BlackShark’s Linux input volume or
  mute it, and see the physical mute button status separately. Use the slider
  or click the percentage, type a value from 0 to 150%, and press Enter.
  Software mute does not override the headset’s physical mute switch.
- **Mic → Voice effects:** Check **Use processed microphone**, then click
  **Apply mic effects**. The app creates **BlackShark Mic (Processed)**, a
  PipeWire source with RNNoise cancellation, vocal clarity, optional volume
  normalization and a voice gate, plus mic EQ presets and five editable bands.
  These are Linux effects, not Razer’s proprietary Windows processing.
  Select the processed source manually in apps that don’t follow the system
  default. Applying changes rebuilds the source briefly, so make adjustments
  between calls if your app is sensitive to inputs disappearing.
- **Mic → Mic monitoring:** Set hardware sidetone and its level. It sends the
  raw mic to your headphones without affecting what other people hear.
- **Power:** Set **Turn off after idle** to **Off** or a number of minutes
  (1–255). The headset controls this when idle on battery; it is not a timer
  starting when the app launches. On the 2.4 GHz receiver you can also set the
  dongle LED or block incoming Bluetooth calls.
- **Low-battery notification:** Under **Settings → Low battery notification**,
  enable **Show notification on low battery** and choose the percentage
  threshold (5–95%, default 20%). Sends a desktop notification once when the
  headset is connected, not charging, and at or below the threshold; resets
  when charging or above the threshold.

Mic effects require the Arch packages `pipewire-audio`, `pipewire-pulse`,
`wireplumber`, `libpulse`, `rnnoise` and `speexdsp`. They run locally and are off
by default. Disabling them or quitting restores the previous input if the app
still owns the default. The remaining mic and power controls do not need the
processed source running.

## Diagnostics and building

```sh
./dist/BlackShark-Tray-x86_64.AppImage --status --controls
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
APPIMAGETOOL=/path/to/appimagetool bash packaging/build-appimage.sh
```

Building the mic plugin requires `lv2`, `rnnoise`, `speexdsp` and `pkgconf` in
addition to Qt and the C++ build tools.

The HID implementation follows the independent
[WebHID protocol documentation](https://github.com/justik13/razer-blackshark-v2-hyperspeed-webhid)
and the wired/dongle battery notes in
[blackshark-battery](https://github.com/arkady-emelyanov/blackshark-battery).
