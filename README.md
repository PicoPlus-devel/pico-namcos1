# pico-namcos1

**pico-namcos1** is an emulator of six arcade games of Namco's System 1 board, **Galaga '88** (1987), **Pac-Mania** (1987), **Dragon Spirit** (1987), **Shadowland** (Youkai Douchuuki, 1987), **Splatterhouse** (1988) and **Dangerous Seed** (1989), for RP2350-based microcontroller boards with PSRAM, with video and audio over HDMI. Besides HDMI, LCD screens are supported, starting with the [Fruit Jam Touch Deck](#fruit-jam-touch-deck). One binary holds all six: the board offers those found on the SD card in a carousel. It emulates the board the games share: three Motorola 6809 CPUs (main, sub and sound) and a Hitachi HD63701 MCU, each at 1.536 MHz and working on shared memory; the C117 memory management unit; the key chips that protect the games; the C123 tile chip with six layers and the sprites with their priorities and shadows; the C116 palette; and the sound, a Yamaha YM2151, Namco's CUS30 waveform chip and the two DACs the MCU plays the voices through. The emulation is based on the namcos1 driver of [MAME](https://www.mamedev.org/) with MAME's Namco devices, MAME's 6809 and 6801 cores and MAME's YM2151.

It runs on the [Adafruit Fruit Jam](https://www.adafruit.com/product/6200), the [Pimoroni Pico Plus 2](https://shop.pimoroni.com/products/pimoroni-pico-plus-2?variant=42092668289107) with the Adafruit DVI breakout, the [Murmulator M2](https://murmulator.ru), the [Adafruit Feather RP2350 with HSTX Port](https://www.adafruit.com/product/6130) with PSRAM, the [Olimex RP2040-PICO-PC](https://www.olimex.com/Products/MicroPython/PICO/RP2040-PICO-PC/) with a Pimoroni Pico Plus 2, the [Pico Computer 3](https://github.com/UKTailwind/Pico-Computer-3), and the [PCB for the Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero) with PSRAM; see [Supported hardware](#supported-hardware).

The Adafruit Fruit Jam can also be used with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display instead of a monitor; see [Fruit Jam Touch Deck](#fruit-jam-touch-deck).

It uses the same menu, display, audio and controller framework as this family of emulators:

- NES: [pico-infonesPlus](https://github.com/PicoPlus-devel/pico-infonesPlus)
- Super Nintendo: [pico-snesPlus](https://github.com/PicoPlus-devel/pico-snesPlus)
- Sega Master System / Game Gear: [pico-smsplus](https://github.com/PicoPlus-devel/pico-smsplus)
- Game Boy / Game Boy Color: [pico-peanutGB](https://github.com/PicoPlus-devel/pico-peanutGB)
- Sega Mega Drive / Genesis: [pico-genesisPlus](https://github.com/PicoPlus-devel/pico-genesisPlus)
- OutRun: [pico-outrun](https://github.com/PicoPlus-devel/pico-outrun)
- 1943 and 1943 Kai: [pico-1943](https://github.com/PicoPlus-devel/pico-1943)
- Salamander and Lifeforce: [pico-salamander](https://github.com/PicoPlus-devel/pico-salamander)
- Double Dragon and Double Dragon II: [pico-ddragon](https://github.com/PicoPlus-devel/pico-ddragon)
- Contra: [pico-contra](https://github.com/PicoPlus-devel/pico-contra)
- Rastan: [pico-rastan](https://github.com/PicoPlus-devel/pico-rastan)
- Teenage Mutant Ninja Turtles and M.I.A.: [pico-tmnt](https://github.com/PicoPlus-devel/pico-tmnt)
- Golden Axe, Altered Beast and other System 16 games: [pico-system16](https://github.com/PicoPlus-devel/pico-system16)
- RoboCop: [pico-robocop](https://github.com/PicoPlus-devel/pico-robocop)
- RoboCop 2: [pico-robocop2](https://github.com/PicoPlus-devel/pico-robocop2)
- Bubble Bobble and Tokio: [pico-bublbobl](https://github.com/PicoPlus-devel/pico-bublbobl)
- Zero Wing, Hellfire, Out Zone and Truxton: [pico-toaplan](https://github.com/PicoPlus-devel/pico-toaplan)
- Ghouls'n Ghosts, Final Fight, Street Fighter II and other CPS1 games: [pico-cps1](https://github.com/PicoPlus-devel/pico-cps1)
- Phoenix: [pico-phoenix](https://github.com/PicoPlus-devel/pico-phoenix)
- Moon Cresta: [pico-mooncresta](https://github.com/PicoPlus-devel/pico-mooncresta)
- Pac-Man, Galaga, 1942 and other games: [pico-galagino](https://github.com/PicoPlus-devel/pico-galagino)

**The ROM sets are not included and must be supplied by the user.** They are copyright Namco and are not distributed with this project.

**updateAll can download the ROM sets.** updateAll, the ROM set installer included in every release as `updateAll.exe` (Windows; a Python version for Linux and macOS is available in pico-bootLoader), downloads the six sets from a third-party database when they are not at hand and installs them on the SD card. The user remains responsible for holding the rights to the sets. See [Game data](#game-data).

The emulator can also be started from [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader), where it appears in the Arcade category as *Namco System 1*.

> [!WARNING]
> **Dragon Spirit flashes the whole screen in its opening scene.** After a game is started, a storm scene shows lightning: the whole sky switches between dark and bright several times a second for about five seconds, followed by a lightning strike. Flashing of this kind can trigger seizures in people with photosensitive epilepsy. This emulator leaves the flashes out by default: the sky keeps the storm's dark colours, and the game itself runs unchanged. The *Lightning* setting in Dragon Spirit's settings menu turns the flashes back on; see [DIP switches](#dip-switches). Keep it off when people with photosensitive epilepsy may play or watch.

***

## Getting started

1. **Flash the emulator.** Download the `.uf2` for your board from the [Releases](https://github.com/PicoPlus-devel/pico-namcos1/releases) page; the possible configurations are listed under [Supported hardware](#supported-hardware), with the file name for each board and a link to the wiring instructions. Hold BOOTSEL, connect the board over USB, and copy the `.uf2` onto the `RP2350` drive that appears.
2. **Prepare the SD card.** Format a microSD card as FAT32 (recommended) or exFAT. The board creates the folders `/roms/arcade/GALAGA88`, `/roms/arcade/PACMANIA`, `/roms/arcade/SPLATTER`, `/roms/arcade/DSPIRIT`, `/roms/arcade/SHADOWLD` and `/roms/arcade/DANGSEED` the first time it starts with the card inserted, and shows which files are missing.
3. **Copy the ROM sets.** Copy MAME's `galaga88.zip`, `pacmania.zip`, `splatter.zip`, `dspirit.zip`, `shadowld.zip` and `dangseed.zip` into the folder of the same name, with a card reader or through [USB drive mode](#usb-drive-mode) from the screen that reports the missing files. One game is enough. The ROM sets are not part of this project, and holding the rights to them is the user's responsibility; [Game data](#game-data) describes which versions are accepted and how the files are recognised, and how `updateAll`, included in every release, installs the sets from a Windows computer.
4. **Play.** Insert the card and power on the board. When more than one game is on the card, a carousel shows them in alphabetical order, the title screen of each with its name and version to the right of it and the selected game in colour in the middle: **UP** and **DOWN** move one game, **LEFT** and **RIGHT** three, and **A** or **START** starts the selected one, and **SELECT** opens the settings menu. The bottom line shows the buttons with the names they have on the connected controller, such as O on a DualShock 4. With **Pictures in list** turned off in the settings menu, the carousel is a list of names only. The carousel opens at the game played last and waits until a game is chosen. When pico-bootLoader's attract mode starts the emulator, the carousel runs on to a randomly chosen game, which blinks and then starts; any button stops it. While a game loads, a screen shows its name and a bar that fills as its files are read; the board then runs the game's own power-on test. Press **SELECT** to insert a coin and **START** to start a game. Quitting a game from the settings menu returns to the carousel.

***

## Screenshots

The [graphical menu](#graphical-menu) of the program:

<table>
  <tr>
    <td><img width="250" alt="The splash screen, with an arcade cabinet and the credits" src="docs/screenshots/menu-splash.png" /></td>
    <td><img width="250" alt="The game list, with the title screens of the games" src="docs/screenshots/menu-list.png" /></td>
    <td><img width="250" alt="The settings menu over a running game" src="docs/screenshots/menu-settings.png" /></td>
  </tr>
  <tr>
    <td align="center">Splash screen</td>
    <td align="center">Game list</td>
    <td align="center">Settings over the running game</td>
  </tr>
</table>

The games as the emulator draws them. The pictures were captured with the [host test harness](#host-test-harness), which runs the same emulation as the firmware: Splatterhouse's and Shadowland's 288 x 224 picture, and the vertical games upright, as the board shows them with *Tate mode* off. `tools/screenshots.sh` makes them again from your own ROM sets.

<table>
  <tr>
    <td><img width="210" alt="Galaga '88: the title screen, the gold Galaga '88 logo above a space station and the Earth" src="docs/screenshots/galaga88-title.png" /></td>
    <td><img width="210" alt="Galaga '88: the player's fighter below a formation of alien insects flying in around a ringed space station" src="docs/screenshots/galaga88-play1.png" /></td>
    <td><img width="210" alt="Galaga '88: a full formation of alien insects over the space station" src="docs/screenshots/galaga88-play2.png" /></td>
  </tr>
  <tr>
    <td><img width="210" alt="Pac-Mania: the title screen, the Pac-Mania logo with Pac-Man and two ghosts above a maze shown on a film strip" src="docs/screenshots/pacmania-title.png" /></td>
    <td><img width="210" alt="Pac-Mania: Pac-Man in Block Town, a maze of red and blue blocks seen from above at an angle" src="docs/screenshots/pacmania-play1.png" /></td>
    <td><img width="210" alt="Pac-Mania: Pac-Man and the ghosts in a maze of brown blocks" src="docs/screenshots/pacmania-play2.png" /></td>
  </tr>
  <tr>
    <td><img width="280" alt="Splatterhouse: the title screen, the dripping red Splatterhouse logo" src="docs/screenshots/splatter-title.png" /></td>
    <td><img width="280" alt="Splatterhouse: Rick in his hockey mask in a cellar full of remains" src="docs/screenshots/splatter-play1.png" /></td>
    <td><img width="280" alt="Splatterhouse: Rick fighting creatures in the cellar" src="docs/screenshots/splatter-play2.png" /></td>
  </tr>
  <tr>
    <td><img width="210" alt="Dragon Spirit: the title screen, a blue dragon above the Dragon Spirit logo" src="docs/screenshots/dspirit-title.png" /></td>
    <td><img width="210" alt="Dragon Spirit: the blue dragon flying over a river in a snowy forest" src="docs/screenshots/dspirit-play1.png" /></td>
    <td><img width="210" alt="Dragon Spirit: the dragon over the river among enemy creatures" src="docs/screenshots/dspirit-play2.png" /></td>
  </tr>
  <tr>
    <td><img width="280" alt="Shadowland: the title screen, the Youkai Douchuuki logo in red brush characters on a wooden board" src="docs/screenshots/shadowld-title.png" /></td>
    <td><img width="280" alt="Shadowland: the boy Tarosuke on a mountain path below a stone gate, among spirits" src="docs/screenshots/shadowld-play1.png" /></td>
    <td><img width="280" alt="Shadowland: Tarosuke on a mountain path at dusk" src="docs/screenshots/shadowld-play2.png" /></td>
  </tr>
  <tr>
    <td><img width="210" alt="Dangerous Seed: the title screen, the Dangerous Seed logo on a winged emblem above the Namco logo" src="docs/screenshots/dangseed-title.png" /></td>
    <td><img width="210" alt="Dangerous Seed: the player's fighter between two blue rings, an orange fireball beside it" src="docs/screenshots/dangseed-play1.png" /></td>
    <td><img width="210" alt="Dangerous Seed: the fighter above a mechanical landscape among many enemies" src="docs/screenshots/dangseed-play2.png" /></td>
  </tr>
</table>

***

## Status and limitations

> [!NOTE]
> This is work in progress. The six games run with sound on the Adafruit Fruit Jam; the other boards need more testing.

Worth knowing before you start:

- **PSRAM is required.** A game's data, 3.3 to 3.6 MB, is built in PSRAM each time it starts. A board without PSRAM shows a screen that says so.
- **The games run at 60 Hz**, the refresh rate of the HDMI output, one frame of the arcade board per frame of the display. The arcade board runs at 60.61 Hz, so the games run about 1% slower than in the arcade. The sound chips keep their pitch: they are rendered in real time.
- **Every picture is drawn.** On the Fruit Jam the six games run at their full speed and draw a picture for every frame. In the busiest moments, notably one stretch of Dangerous Seed's attract mode, a picture can take longer to draw than the display takes to show it; a few of its lines then show the frame before, for that frame.
- **Galaga '88, Pac-Mania, Dragon Spirit and Dangerous Seed are vertical games.** With *Tate mode* off they are shown upright, between black borders; *Tate mode* shows them full screen for a monitor turned on its side. See [Tate mode](#tate-mode).
- **Two players**, each with a controller.
- **High scores and the games' own settings are kept.** The board's EEPROM, in which the games keep them, is saved to the SD card; see [SD card setup](#sd-card-setup). There are no save states.
- **The DIP switches start at MAME's defaults.** Most of the games' settings are in their own test menu rather than in DIP switches; the settings menu opens it. See [DIP switches](#dip-switches). Dragon Spirit's lightning is off by default; see the warning above.
- Development and testing take place on the host test harness and on the Adafruit Fruit Jam. The other supported boards are built by the release workflow but need more testing.

***

## Game data

Six MAME sets are supported, most of them in several versions:

| Game | MAME set | SD card folder |
| --- | --- | --- |
| Galaga '88 | `galaga88` (World), or its clones `galaga88a` (World, 02-03-88) and `galaga88j` (Japan) | `/roms/arcade/GALAGA88` |
| Pac-Mania | `pacmania` (World), or its clones `pacmaniao` (World, 111187 sound program) and `pacmaniaj` (Japan) | `/roms/arcade/PACMANIA` |
| Splatterhouse | `splatter` (World, SH3), or its clones `splatter2` (World, SH2) and `splatterj` (Japan, SH1) | `/roms/arcade/SPLATTER` |
| Dragon Spirit | `dspirit` (DS3), or its clones `dspirit2` (DS2) and `dspirit1` (DS1) | `/roms/arcade/DSPIRIT` |
| Shadowland | `shadowld` (YD3), or its clones `youkaidk2` (Youkai Douchuuki, Japan, YD2) and `youkaidk1` (Youkai Douchuuki, Japan, YD1) | `/roms/arcade/SHADOWLD` |
| Dangerous Seed | `dangseed` (Japan) | `/roms/arcade/DANGSEED` |

The versions of a game differ in their program and sound ROMs. The first complete one is used, in the order of the table. Galaga '88's World version shows the picture turned the other way round on its board; the emulator shows every version upright. MAME's zips take 0.4 to 1.3 MB each on the card.

Copy a set to its folder in either form:

- **The zip as it is**: `galaga88.zip`, `pacmania.zip`, `splatter.zip`, `dspirit.zip`, `shadowld.zip`, `dangseed.zip`. Merged, split and non-merged sets all work. In MAME's merged zips the clones are in subfolders of the archive; they are found there. A split clone set, such as `splatterj.zip`, needs its parent's zip, `splatter.zip`, in the same folder.
- **The files, unzipped.** Subfolders named after the set or its clones (`galaga88`, `galaga88j`, ...), which unzipping commonly produces, are searched as well.

Files are recognised by their size and CRC32, so a corrupt or different file is never loaded, and their names do not matter. Unzipped files under their MAME names, as updateAll installs them, are found faster: their CRC32 is checked when the game is started rather than when the board starts. The PROMs in the zips are not needed. The board creates the six folders on first start.

**updateAll installs the sets.** `updateAll.exe`, a program for Windows 10 and 11, is included in every release of pico-namcos1, among the files at the end of the release page. It runs on a computer with the SD card inserted: it takes `galaga88.zip`, `pacmania.zip`, `splatter.zip`, `dspirit.zip`, `shadowld.zip` and `dangseed.zip` from a folder of your choice, or downloads them when they are not there, and writes the sets, unzipped, into `/roms/arcade/GALAGA88`, `PACMANIA`, `SPLATTER`, `DSPIRIT`, `SHADOWLD` and `DANGSEED`. It installs the first version of each game, MAME's parent set: Galaga '88 (World), Pac-Mania (World), Splatterhouse (World, SH3), Dragon Spirit (DS3), Shadowland (YD3) and Dangerous Seed (Japan). It is a single file and needs no installation. The program is not signed, so Windows may show "Windows protected your PC" the first time it is started; select **More info**, then **Run anyway**.

1. Start `updateAll.exe`. It selects a removable drive by itself; under **SD card**, check that it is the card, or choose another.
2. Under **Zip folder**, choose the folder with the MAME zips you already have, if any.
3. Under **Sets to install**, untick the sets that are not wanted. updateAll also installs the sets of other applications of this family, such as pico-galagino and pico-outrun; pico-namcos1 needs only the sets **Galaga '88**, **Pac-Mania**, **Splatterhouse**, **Dragon Spirit**, **Shadowland** and **Dangerous Seed**, or some of them. The **Status** column shows which sets are already complete on the card.
4. Select **Install**.

By default, zips that are not in the zip folder are downloaded from [ArcadeROMsDB_MiSTer](https://github.com/zakk4223/ArcadeROMsDB_MiSTer), a third-party database that is not part of this project. The user is responsible for holding the rights to the ROM sets, whether they are supplied as zips or downloaded. To use only your own zips, untick **Download missing files**.

updateAll is maintained in [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader), whose SD-card archive carries it as well. The same installer is also available there as a Python script, `updateAll.py`, for Linux and macOS, and as a PowerShell script, `updateAll.ps1`. The [updateAll README](https://github.com/PicoPlus-devel/pico-bootLoader/blob/main/updateAll/README.md) describes all three and their options.

When no version of any game is complete, the board shows a screen that names the missing files. **SELECT** opens the settings menu from that screen; its *USB drive mode* shows the SD card on a computer, so the ROM sets can be copied to it without removing the card. After leaving the menu, the board restarts and looks for the sets again.

***

## Supported hardware

An RP2350 board with PSRAM is required, and video must run over HSTX or go to the display of the [Fruit Jam Touch Deck](#fruit-jam-touch-deck). Only the eight hardware configurations below are built; the build stops with an error for RP2040 boards and for the configurations that use the bit-banged PicoDVI driver.

| HW_CONFIG | Hardware | Binary |
| --- | --- | --- |
| 2 | [Pimoroni Pico Plus 2](https://shop.pimoroni.com/products/pimoroni-pico-plus-2?variant=42092668289107) with the [Adafruit DVI Breakout](https://www.adafruit.com/product/4984) and a microSD breakout, on a breadboard or on the [PicoNES PCB](https://github.com/PicoPlus-devel/pico_shared/blob/main/PCB/README.md). A Raspberry Pi Pico 2 has no PSRAM and cannot run the games. | `picoNamcoS1_AdafruitDVISD_pico2_arm.uf2` |
| 8 | [Adafruit Fruit Jam](https://www.adafruit.com/product/6200) | `picoNamcoS1_AdafruitFruitJam_arm_piousb.uf2` |
| 13 | [Murmulator M2](https://murmulator.ru) | `picoNamcoS1_MurmulatorM2_arm.uf2` |
| 14 | [Adafruit Feather RP2350 with HSTX Port](https://www.adafruit.com/product/6130) with 8 MB PSRAM, TLV320DAC3100 I2S DAC and microSD breakout | `picoNamcoS1_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2` |
| 15 | [Olimex RP2040-PICO-PC](https://www.olimex.com/Products/MicroPython/PICO/RP2040-PICO-PC/) with a Pimoroni Pico Plus 2 | `picoNamcoS1_OlimexPicoPC_arm.uf2` |
| 17 | [Pico Computer 3](https://github.com/UKTailwind/Pico-Computer-3) | `picoNamcoS1_PicoComputer3_arm.uf2` |
| 18 | [PCB for the Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero), with PSRAM fitted | `picoNamcoS1_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2` |
| 19 | [Adafruit Fruit Jam](https://www.adafruit.com/product/6200) with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) | `picoNamcoS1_AdafruitFruitJamTouchDeck_arm_piousb.uf2` |

Notes per configuration:

- **HW_CONFIG 8**: no additional hardware is required apart from one or two USB game controllers. Button 2 switches the NeoPixel VU meter on and off.
- **HW_CONFIG 14**: the Feather RP2350 is sold [with 8 MB PSRAM onboard](https://www.adafruit.com/product/6130) and [without PSRAM](https://www.adafruit.com/product/6000); only the variant with PSRAM, or one with a PSRAM chip soldered on, runs the games.
- **HW_CONFIG 15**: a board with PSRAM is required, with its chip select on GPIO 8 or GPIO 47. A NES or SNES controller can be connected to the UEXT connector: clock on GPIO 5, latch on GPIO 9 and data on GPIO 20.
- **HW_CONFIG 17**: the Pico Computer 3 has 8 MB of PSRAM on the board. Up to two NES or SNES controllers and a Wii Classic controller connect to its I/O header H4; see [Pico Computer 3](https://github.com/PicoPlus-devel/pico-infonesPlus#pico-computer-3) in the pico-infonesPlus readme.
- **HW_CONFIG 18**: a PCB for the [Waveshare RP2350-PiZero](https://www.waveshare.com/rp2350-pizero.htm), designed by Liu Szuping ([szuping](https://github.com/szuping)). A PSRAM chip has to be soldered onto the RP2350-PiZero; a board that combines it with a non-Winbond flash chip needs the [flash_config fix](https://github.com/PicoPlus-devel/pico-infonesPlus#psram-with-a-non-winbond-flash-chip) first. During play, some TVs and monitors lose the picture for a few seconds at a time, while others show it without interruption. This is a limitation of the RP2350-PiZero at 384 MHz. See [PCB with Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero) in the pico-infonesPlus readme.
- **HW_CONFIG 19**: the Adafruit Fruit Jam with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display in place of a monitor; see [Fruit Jam Touch Deck](#fruit-jam-touch-deck).
- **Audio** is sent over HDMI by default. Configurations 8, 13, 14, 17 and 18 also have an I2S audio output, selected with *External Audio* in the settings menu; on the Fruit Jam, plugging in headphones selects it automatically. Configuration 2 has HDMI audio only. Configuration 15 plays the sound through HDMI and the board's audio jack at the same time. Configuration 19 has no HDMI output and always plays the sound through the speaker or the headphone jack of the Fruit Jam.

For wiring and assembly instructions, see the setup sections of the [pico-infonesPlus README](https://github.com/PicoPlus-devel/pico-infonesPlus#setup). Flashing works the same for every board: hold BOOTSEL while connecting the board over USB, then copy the `.uf2` file onto the USB drive that appears.

***

## Overclocking

All eight configurations run at **384 MHz at 1.35 V**, as the other arcade emulators of this family do. The clock is fixed, and the *Overclock* entry of the settings menu is not shown. The first core runs the four CPUs of the board, kept in step every 32 of their cycles as MAME keeps them; the second core feeds the display and, in between, draws each picture while the first core runs the next frame, and renders the sound a frame behind.

Use this software at your own risk. I am not responsible in any way for damage to your board and/or connected peripherals caused by using this software or by incorrect wiring or voltages.

***

## Fruit Jam Touch Deck

<img src="docs/images/TouchDeck.jpg" width="400" alt="The Fruit Jam Touch Deck 2.8-inch display (Rev A) on a Fruit Jam">

The [Adafruit Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) is a 320 x 240 display that plugs onto the Fruit Jam and is used instead of a monitor. There is no HDMI output. Flash `picoNamcoS1_AdafruitFruitJamTouchDeck_arm_piousb.uf2` instead of the Fruit Jam binary.

- Splatterhouse and Shadowland are shown as on a monitor, one pixel of the game to one pixel of the display.
- Galaga '88, Pac-Mania, Dragon Spirit and Dangerous Seed, with *Tate mode* off, are shown upright, and all lines of their picture are scaled to the 240 lines of the display; a line of the display that falls between two lines of the picture shows a mix of both. *Bottom left* and *Bottom right* show them one pixel of the game to one pixel of the display, for the Fruit Jam turned on its side as described for a monitor; see [Tate mode](#tate-mode).
- The settings menu does not offer the screen mode, the scanline type, *External Audio* or the overscan fix for the menus: the display has no scanlines and no overscan, and the sound always comes from the speaker or the headphone jack of the Fruit Jam.
- The touch screen and the buttons of the Touch Deck are not used.
- The USB-C port of the Fruit Jam appears on a computer as a serial port that carries the emulator's log messages, and in [USB drive mode](#usb-drive-mode) also as a drive.

***

## SD card setup

The SD card holds the ROM sets, the settings and the games' saved data, and is required.

1. **The ROM sets.** Format the card as FAT32 (recommended) or exFAT and copy the sets into `/roms/arcade/GALAGA88`, `/roms/arcade/PACMANIA`, `/roms/arcade/SPLATTER`, `/roms/arcade/DSPIRIT`, `/roms/arcade/SHADOWLD` and `/roms/arcade/DANGSEED`; see [Game data](#game-data). The folders are created automatically on first start.
2. **Settings.** Screen mode, audio output, *Tate mode* and the other options of the settings menu are stored in `/settings_ARC.dat` in the root of the card. The file is shared by all arcade games of this family. The DIP switches are kept per game in `/SAVES/NAMCOS1` (for example `/SAVES/NAMCOS1/SPLATTER.DIP`), and the game chosen last in `/SAVES/NAMCOS1/LASTSET.TXT`.
3. **The games' saved data.** The board keeps the high scores and the games' own settings in an EEPROM. It is saved per version of a game in `/SAVES/NAMCOS1/<version>.NV`, for example `/SAVES/NAMCOS1/galaga88.NV`, two seconds after a game changes it and before the settings menu opens, and read when the game starts. Deleting the file returns the game to its factory settings.

***

### Graphical menu

<img src="docs/screenshots/menu.png" alt="The splash screen, the game list, the settings over a running game and the list with another game selected">

- The game list, the settings and the messages have the same look, with the colors selected with **Theme** in the settings menu: *Dark*, *Light* or *NES grey*. The settings open in a panel; during a game, the game remains visible around and through it.
- Changed settings are saved when the settings are closed, also when that is done with an entry such as *Reset Game*. **UNDO** takes back the changes made since the settings were opened, and **DEFAULT** restores the default values; SELECT goes to these two buttons. A change that restarts the board or the game asks for confirmation first.
- The monitor of the cabinet on the splash screen shows a title screen and a few seconds of the game, repeated for as long as the splash screen is shown.
- A short tune is played with the splash screen, and the line under the title ends in a firework on its last chord. The game list then opens as a circle from the firework. The tune starts 4 seconds after the video signal, because a monitor needs a few seconds before it shows a picture. Any button closes the splash screen and ends the tune. The tune can be turned off with **Startup tune** in the settings menu. The splash screen is not shown when the emulator is started from pico-bootLoader.
- With **Pictures in list** in the settings menu, opened from the game list, the title screens in the list are turned on or off.
- With **Button clicks** in the settings menu, a short click is heard when a button is pressed in the game list or the settings. It is off by default.
- **System info** in the settings menu shows the version, the board the program was built for, a QR code that links to this repository, and the available space and size of the SD card, the flash memory, the internal SRAM and PSRAM.

***

## USB drive mode

The SD card can be handed to a computer as an ordinary USB mass storage device, so the ROM sets can be copied onto it without moving the card to a card reader.

Open the settings menu (**SELECT** in the carousel, **SELECT + START** during a game), select **USB drive mode**, and connect the board's USB port to a computer. The card is unmounted and appears on the computer as a removable drive. Copy or delete files, then eject the drive on the computer: the card is remounted and the game resumes.

**B** also leaves the screen. If no computer has claimed the drive within twenty seconds, it closes by itself. The entry is also available on the screen that reports missing game data; after leaving the menu from that screen, the board restarts and looks for the sets again.

On the Fruit Jam with the [Touch Deck](#fruit-jam-touch-deck) (HW_CONFIG 19), the USB-C port is also the serial port for log messages. Entering and leaving USB drive mode disconnects and reconnects the port for about a second, as the drive is added to it and removed again.

***

## Controllers

| Controller | What works |
| --- | --- |
| USB gamepad (XInput, DualShock 4 / DualSense, generic HID, 8BitDo) | Everything. The *Button Layout* setting chooses the buttons; see [In-game controls](#in-game-controls). |
| USB keyboard | Everything: the arrow keys move, **Z** or **V** is button 1, **X** or **C** is button 2, **S** is Start and **A** is Coin. In the menus, Enter selects and Esc goes back. |
| SNES controller on the GPIO port | Everything; button 3 needs the shoulder buttons. |
| NES controller (USB or GPIO port) | Everything: **B** is button 1 and **A** is button 2. |
| Wii Classic / SNES-Classic-mini pad (I2C port) | Everything, with the same button labels as the SNES controller. Player 1 only. |

The first USB controller or keyboard, the controller on the first GPIO port and the Wii Classic controller are combined into player 1; the second USB controller and the controller on the second GPIO port into player 2.

***

## In-game controls

The board has an eight-way joystick and three buttons for each player; the games use one or two of them. Galaga '88 fires with button 1, Pac-Mania jumps with it, and Dangerous Seed fires with it. Splatterhouse attacks with button 1 and jumps with button 2, Shadowland shoots with button 1 and jumps with button 2, and Dragon Spirit breathes fire at the enemies in the air with button 1 and bombs those on the ground with button 2. Button 3 is on the shoulder buttons.

On a NES controller, **B** is button 1 and **A** is button 2. On a controller with four face buttons (SNES, Xbox, PlayStation, Wii Classic), the *Button Layout* setting in the settings menu chooses the buttons, as in pico-infonesPlus. **NES**, the default, uses them as a NES controller: the bottom button is button 1 and the right one button 2; the left button is also button 1 and the top one also button 2. **SNES** uses them as SNES games do: the left button is button 1 and the bottom one button 2; the right button is also button 1 and the top one also button 2. All arcade games share the setting.

| Action | NES controller | Button Layout SNES | Button Layout NES | Keyboard |
| --- | --- | --- | --- | --- |
| Button 1 | B | Y or A | B or Y | Z or V |
| Button 2 | A | B or X | A or X | X or C |

The two layout columns name the buttons as on a SNES controller. On an Xbox pad, SNES Y, B, A and X are X, A, B and Y; on a PlayStation pad they are Square, Cross, Circle and Triangle.

| Action | SNES / Wii Classic | Xbox pad | PlayStation pad | Keyboard |
| --- | --- | --- | --- | --- |
| Move | D-pad | D-pad | D-pad | Arrow keys |
| Button 3 | L or R | LB or RB | L1 or R1 | - |
| 1 player start | Start | Menu | Options | S |
| 2 player start | Start on the second controller | Menu on the second controller | Options on the second controller | - |
| Insert a coin | Select (on release) | View | Share | A |
| Frame rate display on/off | Start + A | Menu + B | Options + Circle | S + X |
| Settings menu | Select + Start | View + Menu | Share + Options | A + S |

A coin is inserted when SELECT is released, and only when no other button was pressed while it was held, so opening the settings menu does not insert a coin. Each controller's SELECT feeds its own coin slot. While START is held, A switches the frame rate display (in the top left corner of the screen) on or off. Button 1 has a rapid fire setting, *Rapid Fire on B*, named after the NES controller's button.

**SELECT + START** opens the settings menu while the game keeps its state; in the carousel, **SELECT** alone does. The menu offers the screen mode (with or without scanlines) and the scanline type, *Tate mode* (the vertical games only), the frame rate display, audio on/off, the button layout, rapid fire on B, the external audio output on boards that have one, the volume of the speaker or audio jack on the Fruit Jam, the Feather RP2350 with the TLV320DAC3100 and the Olimex RP2040-PICO-PC (a short tune plays while it is selected), the NeoPixel VU meter on the Fruit Jam, *Reset Game*, *Quit game* (back to the carousel, when more than one game is on the card), the controller test screen, [USB drive mode](#usb-drive-mode), BOOTSEL mode, the [theme, startup tune and button clicks](#graphical-menu) of the menu, *System info*, the overscan fix for the menus, the [DIP switches](#dip-switches) of the game and its *Test menu*. When started from pico-bootLoader, it also offers *Return to boot loader*. Changes are saved when the menu is closed, see [Graphical menu](#graphical-menu).

### Tate mode

The monitors of Galaga '88, Pac-Mania, Dragon Spirit and Dangerous Seed were turned on their side. With *Tate mode* off, the picture is shown upright in the middle of the screen. *Bottom left* and *Bottom right* show it full screen, for a monitor turned on its side: *Bottom left* for one turned clockwise, *Bottom right* for one turned the other way. Splatterhouse and Shadowland are horizontal; the setting is not shown for them.

### DIP switches

While a game is running, the settings menu also lists the DIP switches that change it, under a heading of their own. A changed switch restarts the game; the menu asks for confirmation first. **DEFAULT** selects MAME's defaults. The choices are kept per game and version, in `/SAVES/NAMCOS1` on the SD card.

| Game | Setting | Choices |
| --- | --- | --- |
| Splatterhouse (World, SH3) | Stage select: choose the stage at the start | Off, On |
| Shadowland | Alternate sound effects | Off, On |
| Dragon Spirit | Lives at the start | 2, 3 |
| Dragon Spirit | Lightning | Off, On (default Off) |

*Lightning* is not a switch of the arcade board but a setting of this emulator. It decides whether the flashing lightning of the opening scene is drawn; see the warning at the top of this README. It applies at once, without restarting the game. *Lives* sets the seven switches with which MAME opens Dragon Spirit's third life.

The other settings of the games, such as coinage, difficulty and lives, are not DIP switches on this board: each game keeps them in its EEPROM and changes them in its own test menu. The row **Test menu**, under the same heading, is the board's service switch. Set it to *On* and close the settings, and the game shows its test menu, as with the test switch of the arcade cabinet, worked with the joystick and buttons as its screen describes. Set it to *Off* again and the game restarts with the new settings, which are kept on the SD card. The freeze switch, the switches that make a CPU kick the watchdog in its interrupt, and the automatic data sampling of the location tests are not offered.

***

## Building from source

Requirements: the Raspberry Pi Pico SDK (`PICO_SDK_PATH`), Pico-PIO-USB (`PICO_PIO_USB_PATH`) for the configurations that use it, the `arm-none-eabi` toolchain and `picotool`.

```sh
git clone --recursive https://github.com/PicoPlus-devel/pico-namcos1.git
cd pico-namcos1
./bld.sh -c 8 -2        # one configuration: HW_CONFIG 8 (Fruit Jam)
./bld.sh -b -c 8 -2     # the same, built for pico-bootLoader (releases_bl/)
./buildAll.sh           # every supported configuration (releases/)
./bld.sh -h             # all options
```

Every configuration must be built with `-2` (RP2350). `EXTRA_CMAKE_ARGS=-DNS1_FRAME_STATS=1` prints over the serial console, every five seconds, the frame rate, the pictures drawn, the time a frame takes per part (each CPU, keeping them in step, the sound on the second core, drawing the layers and the sprites), the cycles each CPU ran, the time left before the display needs the next frame and the HDMI audio queue. Added to it, `-DNS1_FORCE_SET=DSPIRIT` starts that game (its folder) after ten seconds in the carousel, and `-DNS1_TOUR=75` runs each game found for 75 seconds before the next. The printout itself holds the first core for about two frames, which is heard as a short gap in the sound every five seconds; the normal build has none.

Generated files are checked in, so the build does not need Python. `namcos1/ns1_gen.h`, the files of the games' versions, is generated by `tools/mkns1.py` from MAME's `namcos1.cpp`. The 6809's instructions, `namcos1/cpu/m6809_fast.hxx`, are generated by `tools/m6809fast.py` from MAME's instruction lists `namcos1/cpu/m6809.lst` and `base6x09.lst`; built with `NS1_M6809_FAST=0`, the core uses MAME's own state machine, `m6809.hxx`, generated from the same lists by MAME's `tools/m6809make.py`:

```sh
tools/mkns1.py /path/to/mame/src/mame/namco/namcos1.cpp namcos1/ns1_gen.h
tools/m6809fast.py namcos1/cpu/m6809.lst namcos1/cpu
```

The built-in screensaver image (`DefaultSS444.c`, `DefaultSS555.c`) is made from Galaga '88's title screen by `tools/mkdefaultss.py`, the screenshots of this README by `tools/screenshots.sh`, and the menu artwork of pico-bootLoader by `tools/mkartwork.py` from the pictures of `tools/capture_footage.sh`; all take the pictures from your own ROM sets through the host harness. The pictures of the game carousel (`carousel_art.c`) are made from each game's title screen by `tools/carousel_frames.sh` with pico_shared's `tools/mkcarousel.py`, also from your own ROM sets. The picture of the splash screen (`splash_picture.h`) is made from `assets/SplashPicture.png` with pico_shared's `tools/mkpicture8.py`; its cabinet shows the picture of Galaga '88 from the carousel. The moving picture on the cabinet's monitor is made by the same tool from frames of Galaga '88, captured with the host harness. `tools/mkupdateall.py` writes the sets into pico-bootLoader's `updateAll/updateAll.json` from `namcos1/ns1_gen.h`.

### Host test harness

The emulated board in `namcos1/` is plain C and C++ without Pico dependencies, and also builds for Linux. `hosttest/build.sh` builds `hosttest/ns1_host`, which runs a game on a PC and writes frames as PPM (also turned for a monitor on its side, `--view`), the sound as WAV, a checksum of the RAM the CPUs share per frame (`--hash`), the mean brightness of every frame (`--lum`, to find full-screen flashes) and the CPUs' cycles. Its scripted input inserts a coin, starts a game and plays it (`--coin`, `--start`, `--play`), holds the test switch (`--test`) and sets the DIP switches and the emulator's options (`--dsw`, `--opts`). Built with `DEFS=-DNS1_NO_SPIN=1`, it runs every cycle of every CPU, without the skip of their waiting loops: the frames, the RAM and the sound are the same as with it. Run it without arguments for its usage; the options are described at the top of `hosttest/ns1_host.c`.

```sh
hosttest/build.sh
./hosttest/ns1_host ~/roms/arcade galaga88 1200 200 out --wav out/galaga88.wav
./hosttest/ns1_host ~/roms/arcade splatter 6000 0 out --hash out/splatter.hash --coin 2000 --start 2100 --play 2200
```

***

## Credits and licence

- pico-namcos1, and the [pico_shared](https://github.com/PicoPlus-devel/pico_shared) framework it is built on: [Frank Hoedemakers](https://github.com/fhoedemakers), who also maintains the sister projects listed at the top of this README.
- namcos1 driver: the MAME project, by Ernesto Corvi. C117 memory management unit and C116 palette: Alex W. Jackson. C123 tile chip: David Haywood and Phil Stroffolino. Namco System 1 sprites: Manuel Abadia, Nicola Salmoria and Ernesto Corvi. CUS30 waveform sound: Nicola Salmoria and Aaron Giles. 6809 CPU core: Nathan Woods, with Olivier Galibert's generator. 6800/6801 CPU core: Aaron Giles. These parts are under the BSD-3-Clause licence.
- YM2151 emulation: MAME's ym2151.cpp as of MAME 0.229, by Jarek Burczynski and Ernesto Corvi; GPL-2.0-or-later. By way of pico-cps1, pico-system16, pico-contra, pico-ddragon and pico-salamander.
- See [namcos1/LICENSE](namcos1/LICENSE) for which file comes from where.
- The menu, HDMI driver, PSRAM allocator, SD card and controller code in pico_shared are shared with the sister projects. HSTX video driver and I2S audio: [@fliperama86](https://github.com/fliperama86) and [@frenskefrens](https://github.com/fhoedemakers). (S)NES and Wii controller support: [@PaintYourDragon](https://github.com/PaintYourDragon) and [Adafruit](https://www.adafruit.com). Olimex RP2040-PICO-PC support: [DnCraptor](https://github.com/DnCraptor). Pico Computer 3 support: [javavi](https://github.com/javavi).
- The ROM loader, the carousel, the sound on the second core, the tall canvas of the vertical games, the 6809 and HD63701 cores and the host harness follow pico-toaplan, pico-cps1, pico-bublbobl, pico-robocop2, pico-contra, pico-ddragon, pico-salamander, pico-1943 and pico-galagino.
- miniz (inflate and CRC32): Rich Geldreich and others; see the licence text in [third_party/miniz/miniz.c](third_party/miniz/miniz.c).
- updateAll, the ROM set installer included in the releases as `updateAll.exe`: [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader/tree/main/updateAll), under the GNU General Public License v3.0, built with miniz and cJSON (MIT licence). Its source is in that repository.

### Use of AI

The emulation core (the board's memory maps and key chips, the CPU glue and the skip of the CPUs' waiting loops, the video chips, the sound and the ROM layouts), the drawing on the second core, the board glue and the host harness were developed by Frank Hoedemakers with the help of [Anthropic Claude](https://www.anthropic.com/claude) (Opus 5.5).

### Licence

The project is distributed under the GNU General Public License v3.0; see [LICENSE](LICENSE).

Galaga '88, Pac-Mania, Splatterhouse, Dragon Spirit, Shadowland and Dangerous Seed are copyright 1987-1989 Namco. This project is not affiliated with their rights holders or with the MAME project.
