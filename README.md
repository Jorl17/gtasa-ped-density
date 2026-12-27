# Ped Density

[Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) follows cutscenes and missions, and people outside the cities are spread out.

An add-on for GTA San Andreas. It is part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game. That repository lists all the parts.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). Other versions have other addresses, and Steam and Rockstar copies must be downgraded first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) 0.2.
- [Urbanize](https://www.mixmods.com.br/2026/02/urbanize/) 12-25 Final 1 by Junior_Djjr, for the switch between the two sets of settings.

## Install

1. Install everything under "What you need".
2. Build the add-on, see "Build". There are no ready builds here yet.
3. Close the game and put the `.asi` file and the `.ini` file into the folder of the game, next to `gta_sa.exe`, and not into `modloader`: it must run before Mod Loader reads the other mods.
4. Start the game. The `.log` file next to the add-on says whether it works. To remove the add-on, delete the files again.

I install my own setup with [App Recipes](https://github.com/Jorl17/app-recipes), my personal tool that puts a whole modded game together from a recipe. You do not need it for this add-on.

## How it works

AppRecipes.PedDensity.asi 1.2.0: lets Proper Ped Density 0.2 decide how many pedestrians there are in GTA San Andreas
1.0 US, keeps its crowd out of cutscenes, keeps it from creating people close by in front of the camera, and spreads the people
that the game itself creates outside the cities.

The switch. OurSettings in AppRecipes.PedDensity.ini chooses between our own pedestrian settings and the ones of the
game and of the mod authors. They are in Urbanize.ini and data\popcycle.dat. When the switch differs from
the settings in use (Applied in the same file), we change those files before Mod Loader loads the mods that read
them. For this reason the .asi is in the game folder and not in modloader.

The scenes. The game sets CPopulation::PedDensityMultiplier to 0 in a cutscene, and mission scripts do the same with
SET_PED_DENSITY_MULTIPLIER in scenes of their own. Proper Ped Density creates its crowd whatever that value is, and
writes 0 there itself in places where only its own crowd should walk, so the request of the game is lost. Every
instruction in the game that writes the value, and the one that saves it before a cutscene, uses our variable
g_asked instead. Once per frame, before the game updates its pedestrians, we copy a changed value to the variable of
the game. While the game asks for 0 or a cutscene runs, we set the Enabled setting of Proper Ped Density in memory to
0, and it removes its crowd. Afterwards we put the setting back.

The view. Proper Ped Density creates real pedestrians in view of the camera from MinSpawnRadius on. We add a check to
the place where it accepts a position in view: the position must be at least ProxyMinRadius away, where the crowd
drawn by the graphics card starts. Positions out of view keep MinSpawnRadius. In the first moments after a loading
screen, Proper Ped Density fills the streets without looking at the camera, and that stays as it is.

Outside the cities. Only the people of the game itself walk there. CPopulation::AddToPopulation runs in every frame and
creates people until the limit from popcycle.dat is reached. The path points in reach of a player who drives towards a
village are all on the first street, so without a check the whole limit appears there within a second. In the part of
the map that belongs to none of the three cities, we therefore check before the game chooses a person: the time since
the last one must be long enough, and there must be fewer people than PeopleShare and the hour allow. The hours are the
RESIDENTIAL tables of Proper Ped Density. We also refuse a position that is close to somebody on foot. Out of view, the
game creates people only 15 to 25 m away and removes them beyond 25 m, which collects them around a player who stands
still, so we use larger distances there. People at seats and counters (ped attractors) only have to keep the time
between two people, because the rooms of other mods get their guests that way. We do not change people created by
scripts, police that comes for a wanted player, interiors, or the cities.

AppRecipes.PedDensity.log, next to the .asi, says what was done.

## Addresses

What we read, call or change in `gta_sa.exe` 1.0 US, with the names from the source:

| Address | Name | |
|---|---|---|
| `0x44E790` | `PLACE_ON_PATHS` | CPathFind::GeneratePedCreationCoors, thiscall |
| `0x60FBD0` | `CHOOSE_PERSON` | CPopCycle::FindNewPedType, cdecl |
| `0x612142` | `UNSEEN_OPERAND` | CPopulation::ManagePed: fmul dword ptr [25.0] |
| `0x615970` | `FILL_SEATS` | CPopulation::GeneratePedsAtAttractors, cdecl |
| `0x616650` | `UPDATE_PEDS` | CPopulation::Update(bool), cdecl |
| `0x72DD90` | `FEWER_PEOPLE` | returns whether the game reduces the limit to FEWER_SHARE |
| `0x858FE8` | `UNSEEN_CONSTANT` |  |
| `0x8D2530` | `PED_DENSITY` | CPopulation::PedDensityMultiplier (float) |
| `0x8D2538` | `MOST_PEOPLE` | CPopulation::MaxNumberOfPedsInUse (int) |
| `0xB5F851` | `CUTSCENE_RUNNING` | CCutsceneMgr::ms_running (bool) |
| `0xB7014E` | `GAME_DAY` | 1 = Sunday |
| `0xB70152` | `GAME_MINUTE` |  |
| `0xB70153` | `GAME_HOUR` |  |
| `0xB72914` | `CURRENT_AREA` | 0 = outside, else the number of the interior |
| `0xB74490` | `PED_POOL` | pointer to the pool: people, one flag byte for each (0x80 = free), count |
| `0xB7CB84` | `GAME_TIME_MS` | CTimer::m_snTimeInMilliseconds |
| `0xBA6718` | `CURRENT_CITY` | CTheZones::m_CurrLevel: 0 = none, 1 to 3 = Los Santos, San Fierro, Las Venturas |
| `0xC0EC23` | `FRAMES_TO_FILL` | at 1, the next update fills the streets at once, behind a loading screen |

## Settings

`AppRecipes.PedDensity.ini` has the settings, each with an explanation.

## Build

`sh build.sh`, with the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (i686) in `PATH`.

Tests: `test_ped_density.c`. The comment at the top of each one says how to run it.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods to their authors. This project has no connection to them.
