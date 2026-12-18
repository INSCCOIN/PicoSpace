# PicoSpace

A procedural universe explorer for the ClockworkPi **PicoCalc** (Raspberry Pi Pico 2 / Pico 2 W, RP2350).

Fly freely through a spiral galaxy of billions of stars, and on to other galaxies. Every star,
planet, cluster, nebula and orbit is generated on the fly from a single seed, using real
astrophysics. The same seed always gives the same universe. Your bookmarks, the names you give to
stars and planets, and your discovery log are kept on the SD card.

| Free flight | Close-up | Superclusters |
|---|---|---|
| ![Free flight past an open cluster](docs/screens/cluster.png) | ![A ringed gas giant and its data sheet](docs/screens/planet.png) | ![The supercluster map](docs/screens/map_superclusters.png) |

More screenshots of every view are in **[Demo.md](Demo.md)**.

## What is simulated

**Galaxy**
- An exponential disc with 2 to 4 logarithmic spiral arms, a central bulge and a sparse halo.
- Arm count, pitch, rotation and names come from the seed.
- Star density near the Sun's distance from the core is about 0.004 stars/ly³, close to the real value.
- Space is divided into 16-light-year sectors. Each sector's stars come from a hash of the seed and
  the sector's coordinates. When you cross into a new sector only the new face of the cube of
  nearby sectors is generated, a few milliseconds' worth each frame, so flight stays smooth even in
  the dense core.

**Universe**
- A universe seed places 48 galaxies (up to 2048 in the F10 settings) at random through a cube about
  19 million light-years across. Each sits in its own 1.15 Mly cell of a shuffled grid, so they are
  spread evenly with no clumping, and no two are closer than about 230,000 ly. Each galaxy has its
  own seed, so its own arms, names and stars.
- The universe is full of superclusters scattered at random, about 50 million ly apart on average, with
  voids between them, and it goes on without end. Each supercluster has its own seed and its own
  galaxies; the one you start in is the original universe. Only the supercluster you are in is
  held in memory, so there is no limit on how many there are.
- Galaxies and superclusters get names made from their seeds (nothing stored), and you can rename
  any of them (N). Your names are saved on the SD card.
- Other superclusters are faint glowing clouds in the sky; fly far enough (up to 20 million ly/s)
  and you cross into the next one. On the map, zoom out past about 40 Mly to see them.
- Other galaxies are faint smudges in the sky. Target one and the autopilot crosses to it; at about
  80,000 ly from its centre you are inside it.

**Deep-sky objects**
- Open clusters (young, blue-white) in the arms, emission nebulae (hydrogen-alpha pink, or oxygen
  teal) along the arms, planetary nebulae, and about 150 globular clusters in the halo.
- All can be targeted and flown to. Up close, clusters become hundreds of separate stars, and
  nebulae fill the sky around you.

**Stars**
- Masses are drawn from the Kroupa initial mass function. Ages are young in the arms and old in
  the bulge and halo.
- Each star evolves according to its mass and age: main sequence, red giant, supergiant, white
  dwarf, neutron star or black hole.
- Luminosity, radius, temperature, spectral class (for example `G2 V` or `DA4`) and black-body colour
  follow from that.
- Binary companions are common, and more so for heavier stars.
- Variable stars: Cepheids, RR Lyrae, Mira variables, eclipsing binaries, flare stars and pulsars.
  They blink in free flight with their periods compressed to a few seconds; the data sheet gives the
  real period. Pulsars shine steadily unless "Pulsar flashes" is turned on in F10.

**Planets**
- Planet spacing is set from the star's mass, and the snow line decides whether rocky planets or
  giants form.
- Hot Jupiters, mini-Neptunes, ice giants and gas giants each appear at realistic rates.
- Equilibrium temperature, atmosphere retention, greenhouse warming and liquid-water conditions
  decide the planet type: lava, greenhouse, desert, terran, ocean, ice, barren or dwarf.
- Also generated: tidal locking, day length, axial tilt, moons and rings. Rare biospheres can appear,
  and only on stable, old enough worlds.
- Each planet gets an Earth Similarity Index (ESI).
- Orbits are full Keplerian ellipses, solved in real time, with time control from real time up to
  10 years per second.

**Close-ups**
- Planet surfaces are baked from 3D noise for their type: continents, ice caps and clouds; craters;
  dunes; glowing lava cracks; banded gas giants with storms; rings.
- Stars show limb darkening and granulation. Black holes show a lensed accretion disc.

Run `picospace --stats` on the desktop build to print the star and planet statistics for a region.

## Controls

Press **H** in any view for help. The full list is in [CONTROLS.md](CONTROLS.md).

| View | Keys |
|---|---|
| Free flight | Arrows: turn · Q/E: roll · =/-: faster/slower · Shift +/_: ×10/÷10 · Space: stop · TAB: target nearest stars · ENTER: autopilot to target / enter system · ESC: clear target · B: bookmark · N: name star or galaxy · J: journal · G: galaxy map |
| Star system | ←/→: select star or planet · ↑/↓: zoom · F: fit selection · Q/E: rotate · W/S: tilt · -/+: time slower/faster · Space: pause · ENTER: close-up · N: name · B: bookmark · ESC: leave |
| Close-up | ↑/↓: previous/next body · ←/→: spin speed · ESC: back |
| Galaxy map | Arrows: move cursor · Z/X: zoom · Q/E: rotate · W/S: tilt · R: reset view · C: centre on you · ENTER: jump (on a supercluster: go there) · N: name the galaxy or supercluster · ESC: back |
| Everywhere | F5: screenshot · F10: settings · H: help · P: frame timing |

## SD card

PicoSpace keeps its files in a `PicoSpace` folder at the root of the SD card (FAT32), created on
first use:

| File | Contents |
|---|---|
| `settings.txt` | F10 settings, as `key=value` lines |
| `bookmarks.txt` | One bookmark a line: `S x y z` (supercluster), universe seed, galaxy, position, name |
| `names.txt` | Your names for stars, planets, galaxies and superclusters |
| `log.txt` | Every system you have entered, with its star, planets and any life found (lines from outside the home supercluster start with `S x y z`) |
| `shot_NNN.bmp` | F5 screenshots, 320×320 24-bit BMP |

All are plain text and can be edited on a computer. Without a card PicoSpace runs as before and
says when something could not be saved.

## Building for the PicoCalc

```bash
git clone https://github.com/raspberrypi/pico-sdk --branch 2.1.1 --depth 1
mkdir build && cd build
cmake .. -DPICO_SDK_PATH=/path/to/pico-sdk        # PICO_BOARD defaults to pico2_w
make -j
```

Hold BOOTSEL while plugging the Pico in, then copy `build/picospace.uf2` (or the prebuilt
`dist/picospace.uf2`) onto the drive that appears.

The firmware runs the CPU at 300 MHz (1.30 V) with the peripheral clock at 150 MHz, so the LCD's SPI bus
runs at 37.5 MHz. Frames go to the LCD by
DMA. While a frame is being sent, the next one is already being prepared: movement, star generation
and the Milky Way glow are computed, and the glow is redrawn into rows the DMA has already sent. Close-ups redraw
only the turning globe. Press **P** in any view to show frame and work times. The LCD and keyboard code follows PicoMarket and
CalcIDE.

### Memory budget (RP2350, 520 KB SRAM)

| Use | Size |
|---|---|
| Framebuffer, 320×320 RGB565 | 200 KB |
| Galaxy sample points | 78 KB |
| Shared arena: star caches, Milky Way glow, planet texture and lookup tables | 164 KB |
| Deep-sky lists, galaxies (2048 max, 6 bytes each), bookmarks, names, discovery log, FatFs | ~36 KB |
| Heap left | ~7.6 KB |

## Desktop build

The desktop build runs the same code in an SDL2 window at 2× scale.

```bash
cd platform/desktop && make
./picospace --seed 1
```

For scripted screenshots:

```bash
./picospace --script "wait:500 key:tab key:enter wait:9000 shot:system.png"
```

`--bench` times each view (desktop microseconds, useful for comparing changes).

The desktop's SD card is the folder `sdcard/PicoSpace/` under the current directory (`--nosd` runs
without one). `--pos X Y Z` starts at a position in ly; `--near TYPE DIST` starts in front of the
nearest deep-sky object of a type (0 open cluster, 1 globular, 2 emission nebula, 3 planetary
nebula), DIST of its radii away.

To start inside a given system, use `--goto SX SY SZ IDX`. `--stats` prints the coordinates of some
interesting systems.

## Licence

MIT. The Spleen 6×12 font is BSD-2-Clause; see `FONT_LICENSE`.
