## v0.15.0

### Note
A full flash (`idf.py flash`) is required once: the "savestate" partition grows
to 768 KB. Settings and an existing save state (it becomes slot 1) are kept.

### Changed
- Three save state slots. Press SELECT on the SAVE STATE / LOAD STATE pages to choose the slot; save, load and the hotkeys use it. A new cartridge starts on its most recently saved slot, else an empty one, else the least recently saved. Saving over another game's state asks for a second A press.
- The save state pages show the slot and title (`SLOT 2: TETRIS`).
- `ss_info` lists every slot; `ss_erase <n|all>`.

## v0.14.0

### Note
The FPGA must be updated to v18.15 or newer for save states. A full flash
(`idf.py flash`) is required once, because the partition table gains a
"savestate" partition. Existing settings are kept.

### Added
- Save state: SAVE STATE and LOAD STATE entries in the System tab (loading asks for confirmation since it also rewrites the cartridge save), hotkeys (MENU + SELECT to save, MENU + START to load) and their help pages in the Controls tab.
- FORCE DMG MODE toggle in the System tab: games start as on an original Game Boy, so dual-mode carts run in monochrome with the GB palettes (needs FPGA v18.15; applies at the next game start or reset).
- One save state slot in internal flash, protected by CRC-32 and tied to the cartridge (a state from another game is refused with WRONG GAME).
- Console commands `ss_save`, `ss_load`, `ss_info`, `ss_peek`, `ss_erase`.

## v0.13.8

### Changed
- Updated FPGA version number

## v0.13.7

### Changed
- Change default value for usbcolorcorrection from 1->0.

## v0.13.5

### Note 
The FPGA must be updated to v18.9 or newer for PCB-aware battery voltage estimate

### Changed 
- Uses most significant bit of 16-bit ADC packet sent from FPGA to determine which
battery voltage calculation to execute.

## v0.13.4

### Note
The FPGA must be updated to v18.7 or newer for fixed sprite palette behavior

### Changed
- Fixed bug where sprite palettes are not set correctly when using palette
selection tab.

## v0.13.3

### Note
The FPGA must be updated to v18.6 or newer for palette selection and updated
frame blending behavior.

### Added
- The ability to change the color palette for non-GBC titles through a Palette tab.

### Changed
- Renamed the frame blending toggle button text to "1:1" from "3:1" to clarify
the updated FPGA approach.
- Added redundancy to two-option menu widgets. Press B to toggle previous choice.
- Added up/down roll over to bottom/top for OSD navigation.

## v0.13.2

### Added
- The ability to mock button to the FPGA.

### Changed
- Simplified the firmware version reported the system tab. Press A to see details.

## v0.13.0

### Added
- Option to ignore diagonal inputs from the D-Pad
- Option to use the background palette 0 color (prevents screen transition flashing)
- Option to set low battery icon display behavior
- Added message to brightness to indicate low power mode is active
- Added hot keys to the Controls tab

### Changed
- Tuned battery voltage thresholds for 1.2V NiMH AA's
- Prevent backlight adjustments when in low power mode
- Renamed 'USB Color Correction' menu option to 'Streaming'
- Redesigned Controls tab, toggle option text

## v0.12.3

### Note
The FPGA must be updated to v17.0 or newer as the underlying communication protocol changed.

## Added
- Sleep the MCU on power up to reduce power consumption.
- Support LiPo battery thresholds and charging indication in the battery menu.

## Fixed
- Highest brightness setting is not properly restored on power up.
- Hot key brightness adjustments are saved between power cycles

### Changed
- Supports updated UART protocol.

## Removed
- The Frame Blending text hint on the Display screen.

## v0.11.2
This is the first production release.
