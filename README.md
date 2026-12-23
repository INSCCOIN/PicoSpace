# PicoSpace

A procedural universe explorer for **Windows** (and Linux): the X86 edition of PicoSpace, which
started on the ClockworkPi PicoCalc. This branch drops the PicoCalc's 320×320 screen, SD card and
memory limits: it runs in a window of any size or fullscreen, with mouse controls and more detail.

Fly freely through a spiral galaxy of billions of stars, and on to other galaxies. Every star,
planet, cluster, nebula and orbit is generated on the fly from a single seed, using real
astrophysics. The same seed always gives the same universe. Your bookmarks, the names you give to
stars and planets, and your discovery log are saved in a `data` folder beside the program.

**Download:** [`dist/PicoSpace.exe`](dist/PicoSpace.exe) is a single 64-bit Windows program (SDL2
is built in). Put it in a folder of its own and run it.

| Free flight | Close-up | Superclusters |
|---|---|---|
| ![Free flight past an open cluster](docs/screens/cluster.png) | ![A ringed gas giant and its data sheet](docs/screens/planet.png) | ![The supercluster map](docs/screens/map_superclusters.png) |

More screenshots of every view are in **[Demo.md](Demo.md)**.

## Planets in free flight

Fly up to any star and its planets appear around it on their orbits, with their names, moving in real time (`,` / `.` set the clock from paused to 100 days a second). TAB picks the star and each planet in turn, or click one. F or ENTER flies to the target: the autopilot stops just outside a star's outermost planet, or a few radii from a planet, then follows it as it orbits. While following, turning (arrows or right-drag) circles the planet, W/S or the wheel move in and out, and ENTER opens the full close-up; ESC from the close-up returns to flight. Planets are drawn as lit, turning globes with their own surfaces, atmospheres and rings. Coming within 0.003 ly of a star logs it as a discovery. "Enter system on arrival" is now off by default.

## Variety

- Galaxies come in six shapes: spiral, barred spiral, elliptical, lenticular, irregular and ring. Your home galaxy is always a spiral.
- Superclusters are clouds, walls, filaments or knots. Their shape shows best with fewer galaxies; at 4096 every cell of the grid is full.
- Nebulae: emission nebulae in six colours (shaped as clouds, pillars or bubbles), planetary nebulae (round, ring or bipolar), reflection nebulae, supernova remnants and dark clouds.
- Planets: carbon, iron and volcanic worlds join the others. Gas giants, ice giants, oceans, deserts and alien plant life each come in several colour schemes.
- Flying between galaxies and superclusters is seamless: a galaxy's stars give way to its distant glow between 60 and 110 kly from its core, and a supercluster's galaxies give way to one cloud between 12 and 30 Mly, so crossing from one to the next shows no jump.
- The journal's Places tab lists every galaxy and supercluster you have passed, with its type; ENTER flies you back.
- On the galaxy map, the range rings reach the edges of the screen at every zoom.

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
- A universe seed places 48 galaxies (up to 4096 in the F10 settings) at random through a cube about
  19 million light-years across. Each sits in its own 1.15 Mly cell of a shuffled grid, so they are
  spread evenly with no clumping, and no two are closer than about 230,000 ly. Each galaxy has its
  own seed, so its own arms, names and stars.
- The universe is full of superclusters scattered at random, about 50 million ly apart on average, with
  voids between them, and it goes on without end. Each supercluster has its own seed and its own
  galaxies; the one you start in is the original universe. Only the supercluster you are in is
  held in memory, so there is no limit on how many there are.
- Galaxies and superclusters get names made from their seeds (nothing stored), and you can rename
  any of them (N). Your names are saved in the data folder.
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

Press **H** in any view for help. The full list is in [CONTROLS.md](CONTROLS.md). Every key except W A S D, the mouse, ENTER and ESC can be changed in Settings (F10) > Controls.

| View | Keys |
|---|---|
| Free flight | Arrows: turn · Q/E: roll · W/S: faster/slower · A/D: strafe · PgUp/PgDn: ×10/÷10 · Space: stop · TAB: target nearest stars · F or ENTER: autopilot to target / enter system · X: clear target · ESC: game menu · B: bookmark · N: name star or galaxy · J: journal · M: galaxy map |
| Star system | ←/→: select star or planet · ↑/↓: zoom · C: fit selection · Q/E: rotate · W/S: tilt · ,/.: time slower/faster · Space: pause · F or ENTER: close-up · N: name · B: bookmark · ESC: leave |
| Close-up | ↑/↓: previous/next body · ←/→: spin speed · ESC: back |
| Galaxy map | Arrows: move cursor · Z/X: zoom · Q/E: rotate · W/S: tilt · R: reset view · C: centre on you · F or ENTER: jump (on a supercluster: go there) · N: name the galaxy or supercluster · ESC: back |
| Mouse | Flight: right-drag looks, wheel sets speed, click targets · Map: drag pans, wheel zooms, right-drag turns, double-click jumps · System: click selects, double-click opens, wheel zooms |
| Menus | The title menu opens at start: Continue, New journey, Settings, Quit. ESC in flight pauses with Resume, Settings, Journal, Galaxy map, Save and main menu, Save and quit. Arrows or the mouse choose, ENTER or a click selects |
| Everywhere | F12: screenshot · F10: settings · F11: fullscreen · H: help · F3: frame timing |

## Saved files

PicoSpace keeps its files in a `data` folder beside the program, created on first use:

| File | Contents |
|---|---|
| `settings.txt` | F10 settings, as `key=value` lines |
| `controls.txt` | Your keys, as `command=key` lines |
| `resume.txt` | Where you were, for Continue on the title menu (written on Save and quit) |
| `bookmarks.txt` | One bookmark a line: `S x y z` (supercluster), universe seed, galaxy, position, name |
| `names.txt` | Your names for stars, planets, galaxies and superclusters |
| `places.txt` | Every galaxy (passed within 250 kly) and supercluster you have flown through, for the journal's Places tab |
| `log.txt` | Every system you have entered, with its star, planets and any life found (lines from outside the home supercluster start with `S x y z`) |
| `shot_NNN.bmp` | F12 screenshots, at the window's resolution, 24-bit BMP |

All are plain text and can be edited. The files use the same format as the PicoCalc edition, so a
PicoCalc's `PicoSpace` folder can be copied in as `data`.

## Display and detail

- The window can be any size or shape; F11 switches to fullscreen. Stars, the Milky Way glow and
  planet globes are drawn at full resolution. Text, panels and maps are laid out as on the PicoCalc
  and scaled with the window height so they stay readable.
- Compared with the PicoCalc: four times the galaxy sample points and a finer glow, up to 4096
  galaxies per supercluster, larger star caches, 512×256 planet textures, and more neighbouring
  superclusters drawn in the sky.

## Building

**Windows .exe** (cross-compiled from Linux with MinGW-w64; SDL2 is linked in statically):

```bash
sudo apt install gcc-mingw-w64-x86-64
curl -LO https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-devel-2.30.9-mingw.tar.gz
tar xzf SDL2-devel-2.30.9-mingw.tar.gz
cd platform/desktop
make windows SDL2_MINGW=../../SDL2-2.30.9/x86_64-w64-mingw32
```

On Windows itself the same `make windows` works from an MSYS2 MinGW64 shell.

**Linux** (needs the SDL2 development package):

```bash
cd platform/desktop && make
./picospace --seed 1
```

Options: `--size W H` sets the window size, `--seed N` the universe, `--nodata` runs without saving.
For scripted screenshots (headless):

```bash
./picospace --size 1280 720 --script "wait:500 key:tab key:enter wait:9000 shot:system.png"
```

Script steps: `wait:MS`, `key:NAME`, `hold:NAME:MS`, `mouse:X,Y`, `key:click`, `drag:DX,DY`,
`wheel:N`, `shot:FILE.png`. `--bench` times each view. `--pos X Y Z` starts at a position in ly;
`--near TYPE DIST` starts in front of the nearest deep-sky object of a type (0 open cluster,
1 globular, 2 emission nebula, 3 planetary nebula), DIST of its radii away. `--goto SX SY SZ IDX`
starts inside a given system; `--stats` prints the coordinates of some interesting systems.

## Licence

MIT. The Spleen 6×12 font is BSD-2-Clause; see `FONT_LICENSE`.
