# Object Physics

A Geode mod for Geometry Dash 2.209 (2.2091, Geode v6.1.0 or newer v6).

## Turn this folder into a .geode file

### Way 1: let GitHub build it (nothing to install)

1. Unzip this download. Make a free account on github.com and create a new empty repository.
2. On the repository page choose **uploading an existing file**, then drag in everything that is *inside* the `object-physics` folder, including the `.github` folder. Press **Commit changes**.
   - If `.github` doesn't get uploaded (it's hidden on Mac): press **Add file > Create new file**, name it `.github/workflows/build.yml`, and paste in the contents of that file.
3. Open the **Actions** tab. A run called **Build Geode Mod** starts by itself. Wait for the green check.
4. Click the run, scroll to **Artifacts**, and download **Build Output**. Unzip it: inside is `local.object-physics.geode`. It works on every platform that built.

### Way 2: build it on your Windows PC

1. Install Git, CMake 3.29 or newer, and **Build Tools for Visual Studio** (2022 or newer) with **Desktop development with C++** ticked.
2. Install LLVM and Ninja: `scoop install llvm ninja`
3. Install the Geode CLI: `winget install GeodeSDK.GeodeCLI`
4. In a new terminal, run these one at a time:
   ```
   geode config setup
   geode sdk install
   geode sdk install-binaries
   ```
5. Restart the terminal, go to this folder, and run `geode build` (or `geode build --ninja` if that fails).

The `.geode` file ends up in the `build` folder. If you set up a profile, it's also installed into the game.

Official guide: https://docs.geode-sdk.org/getting-started/

## Install it

In the game, open the Geode menu and use the button for installing a mod from a file, or put the `.geode` file in the `geode/mods` folder inside the Geometry Dash folder. Restart the game.

## Use it

**Try it on a copy of your level first.**

1. Select the objects in the editor (not triggers).
2. In the **Edit** tab, press the button with the bouncing block. It is after the normal move buttons, possibly on the last page.
3. Choose the settings and press **Add physics**. Playtest it.

| Setting | Meaning |
|---|---|
| Starts when | The player gets near, the level starts, the player jumps on it, the player touches it, or a group is spawned |
| Falls towards | Direction of gravity |
| When stood on | Nothing, sinks and springs back, or bounces the player (small, medium, big) |
| Gravity | Blocks per second squared. 30 is a normal fall, 0 floats |
| Bounce % | Speed kept after hitting something |
| Friction % | How fast it stops sliding |
| Speed X / Y | Starting push, in blocks per second. Negative is left / down |
| Delay | Seconds before it starts moving |
| Max time | Longest motion, in seconds |
| Return after | Seconds until it goes back and can be used again. 0 = stays there |
| Near dist. | Blocks before the object, for "Player gets near" |
| Spawn group | The group, for "Group is spawned" |
| Each object separately | On: every object moves by itself. Off: they move as one piece |

Some recipes:
- **Crumbling platform:** starts when *Player jumps on it*, delay 0.3, bounce 0, return after 2.
- **Trampoline:** when stood on *Big bounce*. If it's in the air and shouldn't fall, set gravity 0.
- **Springy platform:** when stood on *Sinks, springs back*, gravity 0.
- **Falling rocks:** starts when *Player gets near*, bounce 40, speed X -3.

## Good to know

- The path is **worked out when you press the button** and saved as Move triggers. Objects land on the ground and on solid blocks that were there, but don't react to things you add or move later. To redo it, undo and add it again.
- Undo removes the new triggers. The objects keep an unused group number, which does no harm.
- Slopes count as full boxes, objects don't rotate, and moving objects don't hit each other in mid-air. They do stack where they land.
- Jumping on and touching are detected for player 1 only.
- Up to 50 separate objects at a time. Each one uses several group IDs.

## Sharing

Most of this code was written by an AI. Geode allows that for your own use, but doesn't accept such mods on its public mod index: https://docs.geode-sdk.org/mods/guidelines/#rejection-rules

`tests/test.cpp` checks the physics without the game.
