# Split Quick Settings

A [Windhawk](https://windhawk.net) mod for Windows 11. It splits the Quick Settings button in the
tray (network, sound, battery) into separate buttons, one per icon, on every taskbar.

| Without the mod | With the mod | All buttons added |
| --- | --- | --- |
| ![One Quick Settings button](docs/before.png) | ![Separate network, sound and battery buttons](docs/after.png) | ![Network, sound, battery, Bluetooth, Quick Settings, Project and Cast buttons](docs/all-buttons.png) |

- Network, sound and battery buttons show the system's own icons, so they look and change exactly
  like the original ones.
- You can add Bluetooth, Quick Settings, Project and Cast buttons, and set their order.
- Click opens the matching panel. Right click shows the icon's system menu; the sound menu also
  opens the classic Sound window, and "Perform speed test" opens speedtest.net (can be changed).
- The mouse wheel over the sound button changes the volume, and a middle click mutes it. A middle
  click on Bluetooth turns it on or off. Each of these can be turned off.
- Icon size (for all buttons or each one) and button width, which sets the gap between the icons,
  can be changed.
- Works on all monitors, at the top or bottom of the screen, with small or normal taskbar icons and
  at any display scale. Secondary monitors need the
  [Taskbar multi-tray](https://windhawk.net/mods/taskbar-multi-tray) mod, because Windows shows no
  tray there.

When the mod is disabled, the original button comes back.

## Order and gap

- The buttons stand where the original button was, in the order of the **Buttons** list, left to
  right. To change the order, pick another button in a row of the list; add a row to add a button,
  remove a row to hide one. A button listed twice is shown once, at its first place.
- Network, sound and battery buttons appear only where Windows shows those icons: there is no
  battery button on a computer without a battery.
- There is no separate gap setting: the gap between the icons comes from **Button width**.
  - 0 (automatic): each button is as wide as its icon plus the usual room on both sides, the same
    as other tray icons have. The battery icon is wider, so its button is wider too.
  - Any other value: all buttons get this width, with the icon centred. Smaller values bring the
    icons closer together, larger ones spread them apart. The value is in pixels at 100% display
    scale (up to 200) and grows with the scale.
  - The sound button with the volume percent shown grows when the text needs more room.

## Install

1. Install [Windhawk](https://windhawk.net).
2. Open [`split-quick-settings.wh.cpp`](split-quick-settings.wh.cpp) in this repository and copy its
   contents.
3. In Windhawk, click **Create a new mod**, replace the code with the copied contents, then click
   **Compile Mod** and **Exit editing mode**.

## Settings

| Setting | Default |
| --- | --- |
| Buttons, in order | Network, Sound, Battery |
| Icon size | 115% of the original |
| Icon size of each button | Battery 100%, others as Icon size |
| Button width | Automatic |
| Taskbars | All taskbars |
| Network click opens | Network list |
| Speed test opens | https://www.speedtest.net/run |
| Sound click opens | Quick Settings |
| Mouse wheel changes the volume | On, 2% per notch |
| Middle click mutes | On |
| Show volume percent | Off |
| Middle click turns Bluetooth on or off | On |

## Requirements

Windows 11, 64-bit. Tested on build 26300.

## License

[GPL-3.0](LICENSE)
