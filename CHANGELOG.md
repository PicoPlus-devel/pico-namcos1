# pico-namcos1

**v0.3** adds a graphical menu, with a new look for the game list, settings that open over the running game, three color themes and a splash screen with a tune.

An emulator of six games of Namco's System 1 arcade board, Galaga '88, Pac-Mania, Splatterhouse, Dragon Spirit, Shadowland and Dangerous Seed (Namco, 1987-1989), for RP2350 boards with HDMI output. Besides HDMI, LCD screens are supported, starting with the Fruit Jam Touch Deck.

# General Info

[Binaries for each configuration are at the end of this page](#downloads___).

[See the readme for the supported boards, the game data and the controls](https://github.com/PicoPlus-devel/pico-namcos1#readme)

> [!IMPORTANT]
> An **RP2350** board with HSTX video output **and PSRAM** is required: the Adafruit Fruit Jam, a Pimoroni Pico Plus 2, the Murmulator M2, the Adafruit Feather RP2350 with HSTX port and PSRAM, the Olimex RP2040-PICO-PC with a Pico Plus 2, the Pico Computer 3 or the PCB for the Waveshare RP2350-PiZero. The original RP2040 (Pico 1) and boards without PSRAM, such as the Raspberry Pi Pico 2, are not supported.

# Changelog

## v0.3

<img src="https://github.com/PicoPlus-devel/pico-namcos1/raw/main/docs/screenshots/menu.png" alt="The splash screen, the game list, the settings over a running game and the list with another game selected">

- **Game list.** The list of games has a new look, with larger titles, a frame around the selected game and the number of games. A or Start starts a game, and Select now opens the settings, as in the other emulators. During a game, Select+Start still opens them. The screen shows the buttons with the names on your controller, such as O on a DualShock 4.
- **Settings.** The settings open in a panel, and the game stays visible behind it. The DIP switches and other options of the game have a group of their own. The controller test and USB drive mode have a new look as well, and *System info* shows the version, the board and the free space. Changes are saved when the settings are closed, and the menu asks first when a change restarts the game.
- **Themes.** Choose Dark, Light or NES grey with *Theme* in the settings menu.
- **Compact game list.** Turn off *Pictures in list* in the settings menu to see only the names.
- **Splash screen.** A new splash screen, with a game playing on the arcade cabinet, a short 8-bit tune and a small firework. *Startup tune* in the settings menu turns it off.
- **Button clicks.** With *Button clicks* in the settings menu, a short click is heard when a button is pressed in the menu. It is off by default.
- **Loading.** The screen shown while a game loads has a new look.
- **SD card.** When the board was reset while it read the SD card, the card was sometimes not found until the next reset.

See [Graphical menu](https://github.com/PicoPlus-devel/pico-namcos1#graphical-menu).

## v0.2

- **Faster startup.** Unzipped ROM files on the SD card, as updateAll installs them, are no longer read in full at startup, so the list of games appears sooner.
- **Adafruit Fruit Jam Touch Deck.** The games now run on an Adafruit Fruit Jam with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display instead of a monitor, with sound from the speaker or the headphone jack of the Fruit Jam. *Tate mode* works with the Fruit Jam turned on its side. See [Fruit Jam Touch Deck](https://github.com/PicoPlus-devel/pico-namcos1#fruit-jam-touch-deck) in the readme.
- **USB controllers.** A USB controller that briefly stopped responding stayed unresponsive until it was plugged in again. It now recovers by itself.
- **Button layout.** A NES controller now plays button 1 with B and button 2 with A. Controllers with four face buttons follow the new *Button Layout* setting, as in pico-infonesPlus. NES, the default, plays button 1 with the bottom button and button 2 with the right one. SNES plays button 1 with Y and button 2 with B. Rapid fire follows button 1 and is now called *Rapid Fire on B*.
- **Game list.** Holding UP or DOWN for 1.5 seconds scrolls fast through the games until the button is released; LEFT and RIGHT do the same three games at a time. The game played last no longer starts by itself after ten seconds: the list waits until you choose a game.
- **Volume.** *Fruit Jam Volume Control* in the settings menu is now called *Volume* and also sets the level of the Feather RP2350 with the TLV320DAC3100 and the audio jack of the Olimex RP2040-PICO-PC. A short tune plays while it is selected, so you can hear the level.

## previous changes

See [HISTORY.md](https://github.com/PicoPlus-devel/pico-namcos1/blob/main/HISTORY.md)

<a name="downloads___"></a>
## Downloads by configuration

The ROM set installer for Windows: [updateAll.exe](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/updateAll.exe)

Binaries for each configuration are listed below. Only RP2350-based boards with HSTX video output and PSRAM are supported.

Wiring and assembly are the same as for the NES emulator; see the [pico-infonesPlus documentation](https://github.com/PicoPlus-devel/pico-infonesPlus#setup) for the RP2350 boards listed below.

### Standalone boards

| Board | Binary |
|:--|:--|
| Adafruit Fruit Jam | [picoNamcoS1_AdafruitFruitJam_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_AdafruitFruitJam_arm_piousb.uf2) |
| Adafruit Fruit Jam with the Fruit Jam Touch Deck | [picoNamcoS1_AdafruitFruitJamTouchDeck_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_AdafruitFruitJamTouchDeck_arm_piousb.uf2) |
| Adafruit Feather RP2350 with TLV320DAC3100 | [picoNamcoS1_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2) |

### Breadboard

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 (a Raspberry Pi Pico 2 has no PSRAM) | [picoNamcoS1_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_AdafruitDVISD_pico2_arm.uf2) |

### PicoNES PCB (PCB required)

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 (a Raspberry Pi Pico 2 has no PSRAM) | [picoNamcoS1_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_AdafruitDVISD_pico2_arm.uf2) |

PCB: [pico_nesPCB_v2.6.zip](https://github.com/PicoPlus-devel/pico-infonesPlus/releases/latest/download/pico_nesPCB_v2.6.zip). [Readme](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-raspberry-pi-pico-or-pico-2-and-pimoroni-pico-plus-2)

3D-printed case: [thingiverse.com/thing:6689537](https://www.thingiverse.com/thing:6689537). When the board is fitted on male headers, use the latest top cover; the older covers assume a Pico soldered flat and leave no room for the USB cable.

### Murmulator M2

| Board | Binary |
|:--|:--|
| Murmulator M2 | [picoNamcoS1_MurmulatorM2_arm.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_MurmulatorM2_arm.uf2) |

### Olimex RP2040-PICO-PC

| Board | Binary |
|:--|:--|
| Olimex RP2040-PICO-PC with a Pimoroni Pico Plus 2 | [picoNamcoS1_OlimexPicoPC_arm.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_OlimexPicoPC_arm.uf2) |

### Pico Computer 3

For more info about the Pico Computer 3 see https://github.com/UKTailwind/Pico-Computer-3

| Board | Binary |
|:--|:--|
| Pico Computer 3 (PC3) | [picoNamcoS1_PicoComputer3_arm.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_PicoComputer3_arm.uf2) |

### PCB Waveshare RP2350-PiZero

For more info about this PCB, designed by Liu Szuping, see [PCB with Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero). The PCB design is not yet available.

| Board | Binary |
|:--|:--|
| Waveshare RP2350-PiZero (*) | [picoNamcoS1_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-namcos1/releases/latest/download/picoNamcoS1_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2) |

This binary is only for the RP2350-PiZero on this PCB.

(*) If you fitted this board with PSRAM and it has a non-Winbond flash chip, apply the [flash_config fix](https://github.com/PicoPlus-devel/pico-infonesPlus#psram-with-a-non-winbond-flash-chip) before flashing the emulator.
