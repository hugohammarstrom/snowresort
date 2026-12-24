# Snow Groom

Open-world snow grooming sandbox for Unreal Engine 5.9. Drive a snowcat, cut and fill real snow, lay corduroy, and open your own trails.

    ./play.sh                # build and play (add -fullscreen if you like)

## Playing

Machines are driven from the keyboard or a controller; the mouse builds. The panel shows the keys, for whichever you touched last.

| | Keyboard | Controller |
| --- | --- | --- |
| Drive | `W` `A` `S` `D` | triggers, left stick |
| Change machine | `Enter`, `Shift`+`Enter` for skis | Y |
| Get out and walk, get into the machine beside you | `F` | hold Y, Y |
| On foot: walk, run, jump | `W` `A` `S` `D`, `Shift`, `Space` | stick, X, A |
| Build mode: fly, rise and sink, faster | `B`, then `W` `A` `S` `D`, `E`/`Q`, `Shift` | left stick, triggers, LB |
| Blade up/down, angle, tilt | `R`/`V`, `Q`/`E`, `Shift`+`Q`/`E` | RB/LB, d-pad, B + d-pad |
| Level blade, tiller, speed | `X`, `T`, `Z` | X, A, d-pad up/down |
| Hitch cannon, winch, lights | `G`, `H`, `L` | lights: L3 |
| On skis: carve, pole or tuck, hockey stop | `A`/`D`, `W`, `S` | stick, triggers |
| Jump on skis | `Space` | A |
| Skijoring: take or let go of the rope | `G` on skis or the snowmobile | X |
| Camera, map, menu | `C`, `M`, `Esc` | R3, Back, Start |

- **Skijoring**: on skis, `G` brings a horse and rider with a rope to hold on to. `W` and `S` ask for more or less speed, `A` and `D` carve out to the sides, and `Space` still jumps. The horse follows a trail if there is one, and otherwise bends the way you carve, around the trees. Fall and you lose the rope; `G` takes it up again. On the snowmobile, `G` puts a friend on skis behind you.
- **Ice rinks**: the Rink tool (`9`) plans one of three sizes; flat ground like the base suits it best. The outline is the height of the finished ice, and the height map shows where snow is too high or low. Drive over it with the blade down, which follows the plan by itself. At 90% level, click the rink and flood it: the water evens out the rest and freezes. Snow that lands on the ice is cleared with the blade, or by resurfacing from the same menu, which also takes away the skate marks.
- **Lifts**: the Lifts tool (`0`) builds drag lifts, chairlifts and gondolas. Click where one station goes, then the other; the towers are worked out from the ground, and the line shows red with the reason if it cannot be built. The trees along it are felled. Click a station or a tower to ski from the top, stop the lift or remove it, including the chairlift the mountain comes with.
- **Skating**: from the rink's menu, the Skates button, or `F` on foot on the ice. `W` strides, `A` and `D` carve, `S` stops and then goes backwards, `Space` jumps and `A`/`D` spin in the air. Land across your blades and you fall. `F` takes the skates off.
- **Right-drag** looks around and **scroll** zooms.
- **Tool strip**, or keys `1`-`9` and `0`: hand, jump, stakes, trail, lamp, cannon, snow, remove, rink, lifts. Point and click to place, scroll to turn, right-click when done.
- **Trails** can be 6 to 60 m wide: scroll while drawing, or use the buttons. Turns are rounded to suit the width. **Edit** on a trail's card shows its points: drag one to move it, click to add one or to carry the run on past its end, right-click one to remove it. A finished trail also has Narrower, Wider and Clear the trees on its card; poles and the groomed percentage follow the planned width.
- **Build mode** (`B`, or by itself with the trail, lamp, rink and lift tools) flies the view over the hill while the machine waits. Every tool works from the air. Put the tool away, or press `B`, to land.
- **Click things** in the world for their own menu: cannons, lamps, stakes, jump outlines, parked machines, lifts.
- **Top right**: every lamp or cannon at once, time of day, snowfall, camera, map.

Between grade stakes the snow is coloured by height: red is too high, blue too low, green on grade (within 8 cm), with a curve every 10 cm. The lines are the planned surface. **Heights**, top right, turns it off.

Over a jump outline or a line of stakes, a lowered blade follows the planned shape by itself: push snow in and it is laid where it is missing. Trails are rated by their real gradient, and measured from the snow.

The start screen lists your mountains; each new one is generated from its own seed. Hover over a button to see its shortcut, if it has one.

A gamepad works for driving. Progress saves on quit and from the menu, to `Saved/SaveGames`.

## Together

Up to four players can share a mountain. One opens the pause menu and picks **Invite friends**; the others type the address shown there under **Ride along** on the start screen. Everyone gets a groomer, a snowmobile, skis, skates and feet of their own, and sees the same snow, trails, rinks, lifts, lamps, cannons and weather. You hear your friends' engines, and see the loose snow tumble in front of their blades. The host's computer keeps the mountain and saves it.

- **Each other's machines**: walk up to a friend's empty groomer or snowmobile and press `F`. You swap: theirs becomes yours, and yours, where you left it, becomes theirs.
- **Skijoring together**: on skis within 13 m of a friend's snowmobile, `G` takes the rope. From the snowmobile, `G` throws it to a friend on skis. Either end can let go with `G`. Several friends can hang on to the same snowmobile. With nobody near, `G` on skis brings the horse as usual.
- **Ice rinks and lifts** belong to everyone: any player can level, flood, clear or resurface a rink, and build, stop or remove a lift. All can skate on the same ice.

On the same network that is all. Over the internet, the host's router has to forward UDP port 7777 to their computer, or everyone can join the same VPN. There is no password: anyone who can reach the port can join while the mountain is open.

## Code

| Where | What |
| --- | --- |
| `SnowField` | Mountain generation and the 25 cm snow surface: cutting, ruts and packing, tilling, collapse |
| `SnowGameState`, `SnowShare` | The mountain and everything on it, on every player's machine; saving; telling the others what changed |
| `SnowPlayerController`, `GroomerNet` | The ordered message stream to the host; showing other players' machines |
| `SnowGameMode` | Who may join. Only exists on the host |
| `SnowGrains` | Loose snow as colliding grains; cut from the surface, laid back into it at rest |
| `SnowPark` | Blueprints for jumps and berms, and grade stakes |
| `SnowGear` | Snow cannons and slope lamps |
| `SnowRink` | Ice rinks: planning, levelling, flooding, skate marks. The ice itself is part of `SnowField` |
| `SnowLift` | Drag lifts, chairlifts and gondolas: where the towers go, ropes and carriers |
| `SnowTerrain` | Streams and meshes the snow field as a quadtree |
| `Groomer`, `GroomerTools` | Vehicle physics, implements, camera; mouse tools and picking |
| `Snowmobile`, `Skier`, `Horse`, `Walker`, `Skater` | The sled, the skis, the horse and the player on foot and on skates: handling, jumps, marks in the snow |
| `Skijoring` | The rope from the horse or the sled to the skis, and whoever is at the other end of it |
| `TrailNetwork` | Trail layout, rating, poles |
| `SnowScenery` | Forest, rocks, base |
| `SnowSky`, `SnowHud` | Light and weather, interface |
| `Content/Sounds/*.bin` | The engines: CC0 recordings of a bulldozer (groomer) and a snowmobile (`Tools/sound/rec/SOURCES.txt`) with engine speed and effort marked, made by `Tools/sound/make_recording.py` (needs ffmpeg and numpy). `FPlayer` in `EngineDsp.h` plays the stretch that fits the current rpm and load |
| `EngineIr` | Recorded exhaust and steel responses from [engine-sim](https://github.com/ange-yaghi/engine-sim) (MIT, see `Tools/sound/ir/LICENSE.txt`), generated by `Tools/sound/make_ir.py` |
| `EngineDsp`, `EngineSynth` | Engine synthesis (diesel, two-stroke), hydraulics and the sound mix. `AGroomer::Listen` works out the engine's load in kW from tracks, blade, tiller and oil. `Tools/demo.sh -Work -SoundTape=work` records a run and `Tools/sounds.sh Saved/Sounds/work.txt work` renders it |
| `MeshKit` | Builds every model in code |

Materials are generated by `Tools/build_content.py`; edit it and run `Tools/build_content.sh`, since hand edits to those assets get overwritten.

`Tools/nettest.sh` runs two games against each other and compares their snow and placed things afterwards; `-PktLag=80 -PktLoss=2` makes the connection worse, `Tools/nettest.sh ride` checks swapping machines, the rope and the sound between two players (`ride3` between two guests of a third), `Tools/nettest.sh rink` a rink they share, skates and a horse, and `Tools/nettest.sh title` checks a visit that fails.

`Tools/test.sh` presses real keys and checks the result, including save/load. `Tools/demo.sh` drives a scripted run and leaves screenshots in `Saved/Shots`; add `-Ruts`, `-Plow`, `-Jump`, `-Stakes`, `-Gear`, `-Sled`, `-Ski`, `-Skijor`, `-Rink`, `-Skate`, `-Lifts` or `-Ui` for close-ups of those.
