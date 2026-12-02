# Anthill

An ant colony sim for the Flipper Zero. You are one black ant. Find food, carry it home, grow the colony, and lead an army into the red nest to kill their queen.

![Anthill on the Flipper Zero](docs/screens.png)

## Play

- **Arrows** walk. Hold to keep walking. In the nest, walking into soil digs a tunnel, and digging up through the ceiling opens a new entrance to the yard.
- **OK** does whatever the hint in the bottom-right corner says, like grabbing food, dropping it or eating.
- **Hold OK** to recruit 5 or 10 nearby ants. They follow you into fights.
- **Back** opens the menu with the map, colony jobs and castes, status and save.
- Walk into a red ant to fight it. Fighters lock together in a dust cloud for a couple of seconds before one of them dies.

Black ants are solid, red ants are hollow, and you are the ant inside the blinking corners. The filled ring is your nest entrance and the hollow ring is theirs.

There are eight places to start a colony. Each has its own hazard, such as a hunting spider, rain that washes scent trails away, a cat's paw, bicycles, scarce food, stomping feet or a bigger red colony.

## How the colony works

Foragers that carry food lay a scent trail, and idle foragers follow fresh trails away from home, so one ant finding a pile soon brings a column of them. Food feeds the queen and pays for eggs. Eggs only hatch while nurses tend them, and the queen only lays while the nest has room, so diggers matter once the colony grows. The jobs panel splits workers between foraging, digging and nursing. The castes panel sets what new eggs become.

The rules for scent trails, gradient pathfinding, predators, marriage flights and the default job and caste splits follow a reverse-engineered 1990s ant colony game. Hunger, egg timing and food spawning were not recoverable from it, so they are tuned here (see the `P:` comments in `game.c`).

## Build

```sh
pipx install ufbt
ufbt          # builds dist/anthill.fap
ufbt launch   # installs to /ext/apps/Games and starts it
```

## Host preview and tests

`host/` builds the same game and renderer on macOS against the firmware's own u8g2 and fonts, so its PNGs match the device pixel for pixel. It needs a [flipperzero-firmware](https://github.com/flipperdevices/flipperzero-firmware) checkout.

```sh
git clone --depth 1 https://github.com/flipperdevices/flipperzero-firmware
make -C host shots   # renders every screen to host/out/*.png
make -C host test    # soak test across all eight places, then a colony timeline
```

`tools/flip.py` drives a connected Flipper over USB and saves screenshots, which is how the device screens were checked.

```sh
python3 tools/flip.py launch:/ext/apps/Games/anthill.fap wait:1000 ok ok shot:yard.png
```
