# PicoSpace controls

Press **H** (or F1) in any view to show that view's keys on screen. Press **P** in any view to show frame timing, broken down by stage (in milliseconds).

In every view:

| Key | Action |
|---|---|
| F5 | Screenshot, saved as `data/shot_NNN.bmp` beside the program |
| F10 | Settings (universe seed, field of view, star brightness, glow, HUD, frame rate, deep-sky objects, blinking, auto-enter, galaxies per supercluster (48–4096), pulsar flashes (off by default), galaxy names on the map, mouse sensitivity, invert mouse Y, interface scale (auto or 1–4×), fullscreen, crosshair); click a row to step it up, right-click to step it down; saved to `data/settings.txt` |
| F11 | Fullscreen on / off |

The window can be resized to any shape. Text and panels scale with the window height.

Arrow keys are gentle when tapped and speed up over about half a second when held, so small
corrections (turning, panning the map, zooming a system) are easy.

## Mouse

| View | Mouse |
|---|---|
| Free flight | Hold the **right button** and move to look around · **wheel** faster / slower · **left click** targets what is under the pointer (then ENTER flies there) |
| Galaxy map | **Left drag** pans · **wheel** zooms · **right drag** rotates and tilts · **click** centres that point · **double-click** jumps there |
| Star system | **Click** a star or planet to select it, **double-click** for its close-up · **wheel** zooms · **right drag** rotates and tilts |
| Journal | **Click** a tab or a row · **double-click** a row to go there |

## Free flight

| Key | Action |
|---|---|
| Arrows | Turn (yaw and pitch) |
| Q / E | Roll left / right |
| W / S | Faster / slower: a tap doubles or halves; hold to keep changing |
| A / D | Strafe left / right |
| + / _ (Shift) | Coarse steps: ×10 / ÷10 |
| Space | Stop |
| TAB | Target the nearest stars (press again for the next one) |
| ENTER | Fly to what is under the reticle (a star, cluster, nebula or another galaxy) or to the target (autopilot); enter a star's system when close |
| X / BACKSPACE | Clear the target and cancel the autopilot (and stop following a planet) |
| TAB (near a star) | Target the star, then each of its planets in turn |
| - / = | Slow down / speed up time for the planets (paused, 1 hour/s, 1 day/s, 10 days/s, 100 days/s) |
| ENTER (at a planet) | Open the planet's close-up; ESC returns to flight |
| Following a planet | Arrows / right-drag circle it · W/S or the wheel: in / out |
| ESC | Game menu (pauses): Resume, Settings, Journal, Galaxy map, Save and main menu, Save and quit |
| B | Bookmark this place (you can edit the name) |
| N | Name the targeted star or galaxy; with nothing targeted, the galaxy you are in |
| J | Journal: bookmarks, discoveries and places passed |
| G | Galaxy map |
| H | Help |

The bottom line shows your speed and the time to reach the target (ETA).

## Star system

| Key | Action |
|---|---|
| Left / Right | Select the star or a planet |
| Up / Down | Zoom in / out |
| F | Fit the selection on screen |
| Q / E | Rotate the view |
| W / S | Tilt the view |
| - / + | Time slower / faster (real time up to 10 years per second) |
| Space | Pause or resume time |
| ENTER | Close-up of the selection |
| N | Name the selected star or planet |
| B | Bookmark this system |
| J | Journal |
| ESC | Back to free flight |
| G | Galaxy map |

## Close-up

| Key | Action |
|---|---|
| Up / Down | Previous / next body in the system |
| Left / Right | Spin slower / faster |
| ESC | Back to the system |
| G | Galaxy map |

## Galaxy map

| Key | Action |
|---|---|
| Arrows | Move the cursor |
| Z / X (or = / -) | Zoom in / out; hold to keep zooming. Zooms out to 1.6 billion ly across: past about 40 Mly the superclusters show |
| + / _ (Shift) | Zoom ×5 / ÷5 |
| Q / E | Rotate the map (yaw) |
| W / S | Tilt the map, down to nearly edge-on |
| R | Reset rotation and tilt |
| C | Centre on your position |
| ENTER | Jump to the cursor (on another galaxy: you arrive inside it; on another supercluster: you go to its central galaxy) |
| N | Name the galaxy or supercluster under the cursor (else the galaxy you are in) |
| ESC / G | Back to free flight |

## Journal

| Key | Action |
|---|---|
| Left / Right (or TAB) | Bookmarks / Discoveries / Places (every galaxy and supercluster you have passed) |
| Up / Down | Choose |
| ENTER | Go there |
| D | Delete the selected bookmark, discovery or place (it can then be logged again) |
| ESC / J | Back to free flight |

## Typing a name

Type the name (Shift for capitals), BACKSPACE to delete, ENTER to save, ESC to cancel. Saving an
empty name puts the generated name back.
