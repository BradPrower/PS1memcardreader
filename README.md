# PS1 Memcard Reader for Linux

Qt6 PS1 memory card manager inspired by MemcardRex.

## Build
    sudo apt install qt6-base-dev libusb-1.0-0-dev cmake g++     # Debian/Ubuntu
    cmake -B build && cmake --build build -j
    ./build/ps1memcardreader [card files...]

## Right-click menu on a save
Edit save header (region/product code/identifier), Edit save comment (stored in .gme files),
Edit icon (pixel editor + palette), Compare with temp buffer, Delete / Restore / Remove (format) save,
Copy to / Paste from temp buffer, Import (.mcs), Export (.mcs), Export RAW (blocks only), Information.
Paste and Import work on a selected free slot.

## PS3 memory card adapter
    sudo cp 70-ps3mca.rules /etc/udev/rules.d/ && sudo udevadm control --reload && sudo udevadm trigger
Re-plug the adapter, insert a PS1 card, then Hardware > Adapter diagnostics.
The adapter code discovers endpoints, tries several framings and logs every transfer.
If it fails, a log is written to ~/memcardrex-adapter.log.

## Formats
Open: .bin .ddf .gme .mc .mcd .mci .mcr .mem .ps .psm .srm .vgs .vm1 .vmp .vmc
Save: raw, GME, VGS, VMP (VMP signature is not regenerated).

## PS2 virtual memory cards (experimental, read-only, added for no reason Xd)
Opening a PS2 card image (8 MB raw, or 8,650,752 bytes with ECC as used by PCSX2; .ps2 .mc2 .bin .vmc ...)
is detected automatically by its "Sony PS2 Memory Card Format" signature and shown in its own tab:
title (from icon.sys), folder, size, files, date. The "PS2 (experimental)" menu / right-click menu can
show save information, extract a save to a folder, or export it as .psu. Nothing is ever written to PS2 cards.
