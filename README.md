# Ped Density

Improves how people appear on the streets when you use [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324). The crowd of that mod stays out of cutscenes and mission scenes, people no longer appear right in front of you, and in villages and in the countryside they come one by one instead of all at once.

This is one part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). If you have the Steam or the Rockstar version, downgrade it to 1.0 US first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) 0.2.
- Optional: [Urbanize](https://www.mixmods.com.br/2026/02/urbanize/) 12-25 Final 1 by Junior_Djjr. It is only needed for the setting `OurSettings`, see [Settings](#settings).
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), to build the add-on. There is no finished file to download yet.

## Install

1. Install everything under "What you need" that is not optional.
2. Download this repository and build the add-on, see [Build and tests](#build-and-tests). You get the file `AppRecipes.PedDensity.asi`.
3. Close the game. Copy `AppRecipes.PedDensity.asi` and `AppRecipes.PedDensity.ini` into the folder of the game, next to `gta_sa.exe`. Do not put them into `modloader`, because the add-on has to run before [Mod Loader](https://github.com/thelink2012/modloader) reads the other mods.
4. Start the game and load a save. Then open `AppRecipes.PedDensity.log`, which is in the same folder. The line `1.2.0: the crowd of Proper Ped Density is removed in cutscenes and mission scenes.` means that the add-on works.

To remove the add-on, delete the two files and the log.

I normally install my whole game with [App Recipes](https://github.com/Jorl17/app-recipes), my personal installer. You do not need it here.

## Settings

The settings are in `AppRecipes.PedDensity.ini`. A change applies the next time you start the game.

For villages and the countryside, under `[OutsideCities]`:

- `Enabled`: 0 leaves the people there as the game creates them.
- `PeopleShare`: how many people there are, compared with the game, from 0 to 1. The hour of the day lowers the number further.
- `MillisecondsBetween`: the shortest time between two new people.
- `MetresBetween`: nobody appears closer than this to somebody on foot.

For the whole map, under `[PedDensity]`:

- `OurSettings`: 0 uses the numbers of the game and of the mod authors. 1 uses my own numbers, with more people by day and fewer at night. **For 1 you need files that are not in this repository:** `data\popcycle.ours.dat` with your own table of people, and `data\popcycle.original.dat`, a copy of the table that you have now. We copy one of them to `data\popcycle.dat`, and also change `PedPopulationMult` in `CLEO\Urbanize\Urbanize.ini`.
- `Applied`: which of the two is in use at the moment. The add-on writes this value.

## How it works

**Cutscenes and missions.** The game sets the number `CPopulation::PedDensityMultiplier` to 0 in a cutscene, and mission scripts do the same for their scenes. [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) creates its crowd whatever this number is, and also writes 0 there itself in places where only its own crowd should walk. So the wish of the game is lost. We let the six instructions of the game that write or save the number use a variable of ours, and copy a changed value to the original place once per frame. While the game asks for 0 or a cutscene runs, we turn off the `Enabled` setting of [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) in memory, and its crowd disappears. Afterwards we turn it on again.

**In front of the camera.** [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324) creates people in view from the distance `MinSpawnRadius` on. We add a check: a place in view must be at least `ProxyMinRadius` away, where the distant crowd starts that is only drawn. Places out of view stay as they are, and so do the first moments after a loading screen, when the streets are filled all at once.

**Villages and the countryside.** Outside the three cities, only the people of the game itself walk around. The game creates people in every frame until a limit is reached. When you drive towards a village, all paths in reach are on the first street, so the whole limit appears there within a second. Before the game chooses a person, we therefore check how long ago the last one came and how many there are for this hour. The hours are from the `RESIDENTIAL` tables of [Proper Ped Density](https://www.patreon.com/jessica_natalia/posts/proper-ped-179264324). We also refuse a place that is close to somebody on foot.

Out of view, the game creates people only 15 to 25 m away and removes them beyond 25 m, so they collect around a player who stands still. We use larger distances there. For people at seats and counters we check only the time between two people, because rooms of other mods get their guests in this way.

We do not change people from scripts, police that looks for you, interiors or the cities.

### Addresses in gta_sa.exe 1.0 US

We read, call or change these addresses:

| Address | Name in the source | What it is |
|---|---|---|
| `0x44E790` | `PLACE_ON_PATHS` | CPathFind::GeneratePedCreationCoors, thiscall |
| `0x4685C5` | `kOperands` | the scripts are reset: writes 1.0 to PED_DENSITY |
| `0x485527` | `kOperands` | SET_PED_DENSITY_MULTIPLIER |
| `0x5AFBD6` | `kOperands` | a cutscene starts: writes 0 |
| `0x5AFD84` | `kOperands` | a cutscene ends: writes the saved value |
| `0x5B0655` | `kOperands` | the value is saved before a cutscene |
| `0x60FBD0` | `CHOOSE_PERSON` | CPopCycle::FindNewPedType, cdecl |
| `0x610E66` | `kOperands` | CPopulation::Initialise: writes 1.0 |
| `0x612142` | `UNSEEN_OPERAND` | CPopulation::ManagePed: fmul dword ptr [25.0] |
| `0x615970` | `FILL_SEATS` | CPopulation::GeneratePedsAtAttractors, cdecl |
| `0x616650` | `UPDATE_PEDS` | CPopulation::Update(bool), cdecl |
| `0x72DD90` | `FEWER_PEOPLE` | returns whether the game reduces the limit to FEWER_SHARE |
| `0x858FE8` | `UNSEEN_CONSTANT` | the constant 25.0 that UNSEEN_OPERAND uses |
| `0x8D2530` | `PED_DENSITY` | CPopulation::PedDensityMultiplier (float) |
| `0x8D2538` | `MOST_PEOPLE` | CPopulation::MaxNumberOfPedsInUse (int) |
| `0xB5F851` | `CUTSCENE_RUNNING` | CCutsceneMgr::ms_running (bool) |
| `0xB7014E` | `GAME_DAY` | 1 = Sunday |
| `0xB70152` | `GAME_MINUTE` | the minute of the clock in the game |
| `0xB70153` | `GAME_HOUR` | the hour of the clock in the game |
| `0xB72914` | `CURRENT_AREA` | 0 = outside, else the number of the interior |
| `0xB74490` | `PED_POOL` | pointer to the pool: people, one flag byte for each (0x80 = free), count |
| `0xB7CB84` | `GAME_TIME_MS` | CTimer::m_snTimeInMilliseconds |
| `0xBA6718` | `CURRENT_CITY` | CTheZones::m_CurrLevel: 0 = none, 1 to 3 = Los Santos, San Fierro, Las Venturas |
| `0xC0EC23` | `FRAMES_TO_FILL` | at 1, the next update fills the streets at once, behind a loading screen |

### Offsets in proper_ped_density.asi 0.2

The offsets count from the start of the loaded file:

| Address | Name in the source | What it is |
|---|---|---|
| `0x466DC` | `PPD_IN_VIEW` | where a position in view is accepted |
| `0xFF000` | `PPD_ENABLED` | the Enabled setting |
| `0xFF4E0` | `PPD_PROXY_MIN_RADIUS` | the ProxyMinRadius setting |


## Build and tests

Put the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in `PATH` and run this in a shell such as [Git Bash](https://git-scm.com/downloads):

    sh build.sh

The test runs our changes with the code of your own `gta_sa.exe` and `proper_ped_density.asi`. It does not start the game:

    test_ped_density.exe <folder\> <gta_sa.exe> <proper_ped_density.asi> <proper_ped_density.ini>

The first argument is a folder that looks like the folder of the game, with a backslash at the end. **We change files in it, so do not use your own game.** It needs copies of `AppRecipes.PedDensity.ini` and `CLEO\Urbanize\Urbanize.ini`, and the files `data\popcycle.dat`, `data\popcycle.ours.dat` and `data\popcycle.original.dat`, which are not in this repository.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods belong to their authors. This project has no connection to them.
