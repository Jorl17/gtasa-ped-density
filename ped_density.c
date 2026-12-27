/* AppRecipes.PedDensity.asi 1.2.0: lets Proper Ped Density 0.2 decide how many pedestrians there are in GTA San Andreas
 * 1.0 US, keeps its crowd out of cutscenes, keeps it from creating people close by in front of the camera, and spreads the people
 * that the game itself creates outside the cities.
 *
 * The switch. OurSettings in AppRecipes.PedDensity.ini chooses between our own pedestrian settings and the ones of the
 * game and of the mod authors. They are in Urbanize.ini and data\popcycle.dat. When the switch differs from
 * the settings in use (Applied in the same file), we change those files before Mod Loader loads the mods that read
 * them. For this reason the .asi is in the game folder and not in modloader.
 *
 * The scenes. The game sets CPopulation::PedDensityMultiplier to 0 in a cutscene, and mission scripts do the same with
 * SET_PED_DENSITY_MULTIPLIER in scenes of their own. Proper Ped Density creates its crowd whatever that value is, and
 * writes 0 there itself in places where only its own crowd should walk, so the request of the game is lost. Every
 * instruction in the game that writes the value, and the one that saves it before a cutscene, uses our variable
 * g_asked instead. Once per frame, before the game updates its pedestrians, we copy a changed value to the variable of
 * the game. While the game asks for 0 or a cutscene runs, we set the Enabled setting of Proper Ped Density in memory to
 * 0, and it removes its crowd. Afterwards we put the setting back.
 *
 * The view. Proper Ped Density creates real pedestrians in view of the camera from MinSpawnRadius on. We add a check to
 * the place where it accepts a position in view: the position must be at least ProxyMinRadius away, where the crowd
 * drawn by the graphics card starts. Positions out of view keep MinSpawnRadius. In the first moments after a loading
 * screen, Proper Ped Density fills the streets without looking at the camera, and that stays as it is.
 *
 * Outside the cities. Only the people of the game itself walk there. CPopulation::AddToPopulation runs in every frame and
 * creates people until the limit from popcycle.dat is reached. The path points in reach of a player who drives towards a
 * village are all on the first street, so without a check the whole limit appears there within a second. In the part of
 * the map that belongs to none of the three cities, we therefore check before the game chooses a person: the time since
 * the last one must be long enough, and there must be fewer people than PeopleShare and the hour allow. The hours are the
 * RESIDENTIAL tables of Proper Ped Density. We also refuse a position that is close to somebody on foot. Out of view, the
 * game creates people only 15 to 25 m away and removes them beyond 25 m, which collects them around a player who stands
 * still, so we use larger distances there. People at seats and counters (ped attractors) only have to keep the time
 * between two people, because the rooms of other mods get their guests that way. We do not change people created by
 * scripts, police that comes for a wanted player, interiors, or the cities.
 *
 * AppRecipes.PedDensity.log, next to the .asi, says what was done. */

#include <windows.h>
#include "plugin_log.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* GTA SA 1.0 US */
#define PED_DENSITY 0x8D2530u     /* CPopulation::PedDensityMultiplier (float) */
#define CUTSCENE_RUNNING 0xB5F851u /* CCutsceneMgr::ms_running (bool) */
#define UPDATE_PEDS 0x616650u     /* CPopulation::Update(bool), cdecl */
static const uint32_t kUpdateCalls[] = {0x53C030, 0x53C054}; /* its two calls, in CGame::Process */

/* The operands with the address of PED_DENSITY, and the opcode in front of each. */
static const struct {
    uint32_t at;
    uint8_t opcode[2];
} kOperands[] = {
    {0x4685C5, {0xC7, 0x05}}, /* scripts are reset: 1.0 */
    {0x485527, {0x89, 0x0D}}, /* SET_PED_DENSITY_MULTIPLIER */
    {0x5AFBD6, {0xC7, 0x05}}, /* a cutscene starts: 0 */
    {0x5AFD84, {0x00, 0xA3}}, /* a cutscene ends: the saved value */
    {0x5B0655, {0x8B, 0x15}}, /* the value is saved before a cutscene */
    {0x610E66, {0xC7, 0x05}}, /* CPopulation::Initialise: 1.0 */
};

/* The people that the game creates */
#define PED_POOL 0xB74490u         /* pointer to the pool: people, one flag byte for each (0x80 = free), count */
#define PED_SIZE 0x7C4u
#define PED_MATRIX 0x14u           /* pointer, the position is at +0x30. Without a matrix the position is at +4 */
#define PED_IN_CAR 0x46Du          /* bit 0 */
#define PED_CREATED_BY 0x484u      /* 1 the game, 2 a script */
#define PED_TYPE 0x598u            /* below 4: players */
#define GAME_TIME_MS 0xB7CB84u      /* CTimer::m_snTimeInMilliseconds */
#define CURRENT_AREA 0xB72914u     /* 0 = outside, else the number of the interior */
#define CURRENT_CITY 0xBA6718u     /* CTheZones::m_CurrLevel: 0 = none, 1 to 3 = Los Santos, San Fierro, Las Venturas */
#define GAME_DAY 0xB7014Eu         /* 1 = Sunday */
#define GAME_MINUTE 0xB70152u
#define GAME_HOUR 0xB70153u
#define FRAMES_TO_FILL 0xC0EC23u   /* at 1, the next update fills the streets at once, behind a loading screen */
#define MOST_PEOPLE 0x8D2538u      /* CPopulation::MaxNumberOfPedsInUse (int) */
#define PLACE_ON_PATHS 0x44E790u   /* CPathFind::GeneratePedCreationCoors, thiscall */
#define CHOOSE_PERSON 0x60FBD0u    /* CPopCycle::FindNewPedType, cdecl */
#define FILL_SEATS 0x615970u       /* CPopulation::GeneratePedsAtAttractors, cdecl */
#define FEWER_PEOPLE 0x72DD90u     /* returns whether the game reduces the limit to FEWER_SHARE */
#define FEWER_SHARE 0.6f
static const uint32_t kPeopleOfPlace[] = {0xC0BC40, 0xC0BC44, 0xC0BC48, 0xC0E978}; /* people for the place and the hour (float) */

/* Proper Ped Density 0.2 */
#define PPD_TIME_STAMP 0x6B2D5CAD
#define PPD_ENABLED 0xFF000 /* the Enabled setting (bool) */

#define PPD_IN_VIEW 0x466DC   /* a position in view is accepted: x at [esp+0x10], y at [esp+0x24], FPU stack clean */
#define PPD_ACCEPT 0x466E6    /* the code after the instructions we replace */
#define PPD_REJECT 0x46578    /* try another position */
#define PPD_PLAYER_X 0x105C80 /* the centre of the crowd (float x, float y) */
#define PPD_PLAYER_Y 0x105C84
#define PPD_PROXY_MIN_RADIUS 0xFF4E0 /* the ProxyMinRadius setting (float) */
static const uint8_t kInView[] = {0xD9, 0x44, 0x24, 0x10, 0xD9, 0x44, 0x24, 0x24, 0xD9, 0xCA};

#define VERSION "1.2.0"
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

static char g_game[MAX_PATH]; /* the game folder, with a backslash at the end */
static char g_log_path[MAX_PATH];
static float g_asked = 1.0f; /* the pedestrian density that the game asks for */

static void log_line(const char *format, ...) {
    va_list args;
    va_start(args, format);
    plugin_log_v(g_log_path, format, args);
    va_end(args);
}

/* ---- the switch ---- */

typedef struct {
    const char *file, *key, *ours, *original;
} Setting;
static const Setting kSettings[] = {
    {"CLEO\\Urbanize\\Urbanize.ini", "PedPopulationMult", "3.0", "2.3"},
};

static char *read_file(const char *path, DWORD *size) {
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    *size = GetFileSize(f, NULL);
    char *text = *size < 0x1000000 ? malloc(*size + 1) : NULL;
    DWORD got = 0;
    if (text && (!ReadFile(f, text, *size, &got, NULL) || got != *size)) {
        free(text);
        text = NULL;
    }
    CloseHandle(f);
    if (text) text[*size] = 0;
    return text;
}

/* Replace a file through a new file next to it, so that it is never half written and other hard links to the old data
 * keep that data. */
static int write_file(const char *path, const char *text, DWORD size) {
    char temp[MAX_PATH + 8];
    snprintf(temp, sizeof temp, "%s.new", path);
    HANDLE f = CreateFileA(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD done = 0;
    int ok = WriteFile(f, text, size, &done, NULL) && done == size;
    CloseHandle(f);
    if (ok) ok = MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) DeleteFileA(temp);
    return ok;
}

/* Set the value of `key = value ; comment` and leave the rest of the file as it is. */
static int set_value(const Setting *s, int ours) {
    char path[MAX_PATH * 2];
    DWORD size;
    snprintf(path, sizeof path, "%s%s", g_game, s->file);
    char *text = read_file(path, &size);
    if (!text) return 0;
    size_t key = strlen(s->key);
    const char *value = ours ? s->ours : s->original;
    int ok = 0;
    for (char *line = text; line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        if (strncmp(line, s->key, key)) continue;
        char *from = line + key + strspn(line + key, " \t");
        if (*from != '=') continue;
        from++;
        from += strspn(from, " \t");
        char *to = from + strcspn(from, " \t\r\n;#");
        DWORD before = (DWORD)(from - text), after = size - (DWORD)(to - text), length = (DWORD)strlen(value);
        char *changed = malloc(before + length + after);
        if (!changed) break;
        memcpy(changed, text, before);
        memcpy(changed + before, value, length);
        memcpy(changed + before + length, to, after);
        ok = write_file(path, changed, before + length + after);
        free(changed);
        break;
    }
    free(text);
    return ok;
}

static void apply_switch(void) {
    char ini[MAX_PATH * 2], path[MAX_PATH * 2];
    snprintf(ini, sizeof ini, "%sAppRecipes.PedDensity.ini", g_game);
    int ours = GetPrivateProfileIntA("PedDensity", "OurSettings", 0, ini) != 0;
    if (ours == (int)GetPrivateProfileIntA("PedDensity", "Applied", -1, ini)) return;
    int ok = 1;
    for (int i = 0; i < COUNT(kSettings); i++) {
        if (set_value(&kSettings[i], ours)) continue;
        ok = 0;
        log_line("%s in %s was not changed.", kSettings[i].key, kSettings[i].file);
    }
    DWORD size;
    snprintf(path, sizeof path, "%sdata\\popcycle.%s.dat", g_game, ours ? "ours" : "original");
    char *table = read_file(path, &size);
    snprintf(path, sizeof path, "%sdata\\popcycle.dat", g_game);
    if (!table || !size || !write_file(path, table, size)) {
        ok = 0;
        log_line("data\\popcycle.dat was not changed.");
    }
    free(table);
    if (ok) ok = WritePrivateProfileStringA("PedDensity", "Applied", ours ? "1" : "0", ini);
    log_line("Our pedestrian settings are now %s%s.", ours ? "on" : "off", ok ? "" : ", but not all of them");
}

/* ---- the view ---- */

/* The addresses in the loaded mod that the check below uses. */
static float *g_player_x, *g_player_y, *g_radius;
static uint8_t *g_accept, *g_reject;

/* The mod jumps here. eax is free at this point. */
__attribute__((naked)) static void check_in_view(void) {
    __asm__ volatile(
        "movl %0, %%eax\n flds 0x10(%%esp)\n fsubs (%%eax)\n fmul %%st(0), %%st\n"
        "movl %1, %%eax\n flds 0x24(%%esp)\n fsubs (%%eax)\n fmul %%st(0), %%st\n"
        "faddp\n"
        "movl %2, %%eax\n flds (%%eax)\n fmul %%st(0), %%st\n"
        "fucomip %%st(1), %%st\n fstp %%st(0)\n"
        "ja 1f\n"
        "flds 0x10(%%esp)\n flds 0x24(%%esp)\n fxch %%st(2)\n"
        "jmp *%3\n"
        "1: jmp *%4\n"
        :: "m"(g_player_x), "m"(g_player_y), "m"(g_radius), "m"(g_accept), "m"(g_reject));
}

static int install_view(uint8_t *mod) {
    uint8_t *at = mod + PPD_IN_VIEW;
    DWORD old;
    if (memcmp(at, kInView, sizeof kInView)) return 0;
    g_player_x = (float *)(mod + PPD_PLAYER_X);
    g_player_y = (float *)(mod + PPD_PLAYER_Y);
    g_radius = (float *)(mod + PPD_PROXY_MIN_RADIUS);
    g_accept = mod + PPD_ACCEPT;
    g_reject = mod + PPD_REJECT;
    if (!VirtualProtect(at, sizeof kInView, PAGE_EXECUTE_READWRITE, &old)) return 0;
    uint32_t distance = (uint32_t)(uintptr_t)check_in_view - (uint32_t)(uintptr_t)at - 5;
    at[0] = 0xE9;
    memcpy(at + 1, &distance, 4);
    memset(at + 5, 0x90, sizeof kInView - 5);
    VirtualProtect(at, sizeof kInView, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof kInView);
    return 1;
}

/* ---- outside the cities ---- */

static int g_spread;                  /* whether the checks are installed */
static float g_share = 0.65f;         /* PeopleShare */
static float g_metres = 15;           /* MetresBetween */
static uint32_t g_interval = 700;     /* MillisecondsBetween */
static float g_hours[2][24];          /* how many people are out, 0 to 1: a working day and the weekend */
static int g_have_hours;

#define UNSEEN_NEAR 25.0f             /* the distance at which the game starts to remove people out of view */
#define UNSEEN_FAR 90.0f              /* the same outside the cities */
static float g_unseen = UNSEEN_NEAR;  /* the value in use, read by the code of the game */

static int g_outside;                 /* the player is outside the three cities and not in an interior */
static int g_filling;                 /* this update fills the streets behind a loading screen */
static int g_check_place;             /* the person that the game places next was chosen under our rules */
static int g_placed, g_before;        /* a position was accepted, and the number of people before it */
static uint32_t g_placed_at, g_last_person, g_last_seat;

#define BATCH 10                      /* this many missing people would appear as a batch */
#define BATCH_CAME 3                  /* with fewer people than this in BATCH_MS, there was no batch to hold back */
#define BATCH_LINES 20                /* log lines in a run */
#define BATCH_MS 10000                /* we count the people for this time */
#define BATCH_PAUSE_MS 60000          /* the time between the starts of two of them */
static struct {
    int running, lines, missing, created;
    uint32_t start;
    float x, y;
} g_batch;

#define AT(type, address) (*(volatile type *)(uintptr_t)(address))

typedef struct {
    int game, scripts;
} People;

typedef void (*VisitPerson)(const uint8_t *ped, const float *position, void *data);

/* Call `visit` for everybody who is on foot, except players. */
static void visit_people(VisitPerson visit, void *data) {
    const uint32_t *pool = (const uint32_t *)(uintptr_t)AT(uint32_t, PED_POOL);
    if (!pool) return;
    const uint8_t *ped = (const uint8_t *)(uintptr_t)pool[0], *flags = (const uint8_t *)(uintptr_t)pool[1];
    for (uint32_t i = 0; i < pool[2]; i++, ped += PED_SIZE) {
        if (flags[i] & 0x80 || *(const int32_t *)(ped + PED_TYPE) < 4 || ped[PED_IN_CAR] & 1) continue;
        const uint8_t *matrix = *(const uint8_t *const *)(ped + PED_MATRIX);
        visit(ped, (const float *)(matrix ? matrix + 0x30 : ped + 4), data);
    }
}

static void count_person(const uint8_t *ped, const float *position, void *data) {
    People *people = data;
    (void)position;
    if (ped[PED_CREATED_BY] == 1) people->game++;
    else people->scripts++;
}

static People count_people(void) {
    People people = {0, 0};
    visit_people(count_person, &people);
    return people;
}

typedef struct {
    float x, y;
    int close;
} Place;

static void check_distance(const uint8_t *ped, const float *position, void *data) {
    Place *place = data;
    float dx = position[0] - place->x, dy = position[1] - place->y;
    (void)ped;
    if (dx * dx + dy * dy < g_metres * g_metres) place->close = 1;
}

/* From Friday 20:00 to Sunday 20:00. */
static int is_weekend(int day, int hour) {
    return day == 7 || (day == 6 && hour >= 20) || (day == 1 && hour < 20);
}

/* The share of the people who are out at this time. The values change evenly within the hour. */
static float share_of_hour(int day, int hour, int minute) {
    if (!g_have_hours || hour < 0 || hour > 23) return 1;
    const float *hours = g_hours[is_weekend(day, hour)];
    return hours[hour] + (hours[(hour + 1) % 24] - hours[hour]) * (float)minute / 60;
}

/* Read the RESIDENTIAL tables of Proper Ped Density. Return whether both are complete. */
static int read_hours(const char *ini) {
    static const char *const keys[] = {"Hours_RESIDENTIAL", "HoursWeekend_RESIDENTIAL"};
    for (int weekend = 0; weekend < 2; weekend++) {
        char line[400], *at = line;
        GetPrivateProfileStringA("proper_ped_density", keys[weekend], "", line, sizeof line, ini);
        for (int hour = 0; hour < 24; hour++) {
            char *end;
            float value = strtof(at, &end);
            if (end == at || !(value >= 0 && value <= 1)) return 0;
            g_hours[weekend][hour] = value;
            at = end + (*end == ',');
        }
    }
    return 1;
}

/* The number of people on foot up to which the game creates more, as in CPopulation::AddToPopulation. */
static float limit_of_game(void) {
    float limit = 0, most = (float)AT(int32_t, MOST_PEOPLE);
    for (int i = 0; i < COUNT(kPeopleOfPlace); i++) limit += AT(float, kPeopleOfPlace[i]);
    if (limit > most) limit = most;
    if (((uint8_t(__cdecl *)(void))FEWER_PEOPLE)()) limit *= FEWER_SHARE;
    return limit * AT(float, PED_DENSITY);
}

/* Start to count a batch that we hold back, when the game has found a position for its first person. */
static void note_batch(People people, const Place *place, uint32_t now) {
    float limit = limit_of_game();
    int total = people.game + people.scripts, missing = (int)limit - total;
    if (g_batch.running || g_batch.lines >= BATCH_LINES || missing < BATCH || (float)total > limit / 2) return;
    if (g_batch.start && now - g_batch.start < BATCH_PAUSE_MS) return;
    g_batch.running = 1;
    g_batch.x = place->x;
    g_batch.y = place->y;
    g_batch.missing = missing;
    g_batch.created = 0;
    g_batch.start = now;
}

static void log_batch(uint32_t now) {
    if (!g_batch.running || now - g_batch.start < BATCH_MS) return;
    People people = count_people();
    g_batch.running = 0;
    if (g_batch.created < BATCH_CAME) return;
    g_batch.lines++;
    log_line("Held back a batch near %.0f, %.0f at %02d:%02d: %d people were missing, and %d came in %d seconds. "
             "On foot after that: %d of the game, %d of scripts.",
             (double)g_batch.x, (double)g_batch.y, AT(uint8_t, GAME_HOUR), AT(uint8_t, GAME_MINUTE), g_batch.missing,
             g_batch.created, BATCH_MS / 1000, people.game, people.scripts);
}

/* The game is below its limit and chooses the next person here. When we return 0, it creates nobody in this frame. */
static uint8_t __cdecl choose_person(int *type, int *model, int no_cops, int no_dealers) {
    if (g_outside) {
        uint32_t now = AT(uint32_t, GAME_TIME_MS);
        People people = count_people();
        if (g_placed && people.game > g_before) {
            g_last_person = g_placed_at;
            g_batch.created += people.game - g_before;
        }
        g_placed = 0;
        float limit = limit_of_game();
        float share = g_share * share_of_hour(AT(uint8_t, GAME_DAY), AT(uint8_t, GAME_HOUR), AT(uint8_t, GAME_MINUTE));
        if ((float)people.game >= (limit - (float)people.scripts) * share) return 0;
        if (!g_filling && now - g_last_person < g_interval) return 0;
        g_check_place = 1;
    }
    return ((uint8_t(__cdecl *)(int *, int *, int, int))CHOOSE_PERSON)(type, model, no_cops, no_dealers);
}

typedef uint8_t(__thiscall *PlaceOnPaths)(void *paths, float x, float y, float seen_from, float seen_to, float unseen_from,
                                          float unseen_to, float *position, void *node, void *next, float *between,
                                          int any_path, void *camera);

/* The game looks for a position on the paths around the player at x, y. When we return 0, it creates nobody. */
static uint8_t __thiscall place_on_paths(void *paths, float x, float y, float seen_from, float seen_to, float unseen_from,
                                         float unseen_to, float *position, void *node, void *next, float *between,
                                         int any_path, void *camera) {
    int check = g_check_place;
    g_check_place = 0;
    if (check && !g_filling) {
        unseen_from = seen_from * 0.55f;
        unseen_to = seen_to * 0.9f;
    }
    if (!((PlaceOnPaths)PLACE_ON_PATHS)(paths, x, y, seen_from, seen_to, unseen_from, unseen_to, position, node, next, between,
                                        any_path, camera))
        return 0;
    if (!check) return 1;
    Place place = {position[0], position[1], 0};
    visit_people(check_distance, &place);
    if (place.close) return 0;
    People people = count_people();
    g_placed = 1;
    g_placed_at = AT(uint32_t, GAME_TIME_MS);
    g_before = people.game;
    if (!g_filling) note_batch(people, &place, g_placed_at);
    return 1;
}

static int __cdecl fill_seats(float x, float y, float z, float seen_from, float seen_to, float unseen_from, float unseen_to,
                              int decision_maker, int count) {
    uint32_t now = AT(uint32_t, GAME_TIME_MS);
    if (g_outside && now - g_last_seat < g_interval) return 0;
    int created = ((int(__cdecl *)(float, float, float, float, float, float, float, int, int))FILL_SEATS)(
        x, y, z, seen_from, seen_to, unseen_from, unseen_to, decision_maker, count);
    if (created > 0) g_last_seat = now;
    return created;
}

static void before_people_outside(void) {
    if (!g_spread) return;
    g_outside = !AT(int32_t, CURRENT_CITY) && !AT(int32_t, CURRENT_AREA);
    g_filling = AT(uint8_t, FRAMES_TO_FILL) == 1;
    g_unseen = g_outside ? UNSEEN_FAR : UNSEEN_NEAR;
    g_check_place = 0;
    log_batch(AT(uint32_t, GAME_TIME_MS));
}

/* ---- the scenes ---- */

static uint8_t *g_enabled; /* the Enabled setting of Proper Ped Density, or NULL */

static void find_ped_density_mod(void) {
    static int looked;
    if (looked) return;
    uint8_t *mod = (uint8_t *)GetModuleHandleA("proper_ped_density.asi");
    looked = 1; /* the game runs, so every mod is loaded */
    if (g_spread) {
        char ini[MAX_PATH + 32];
        DWORD length = mod ? GetModuleFileNameA((HMODULE)mod, ini, MAX_PATH) : 0;
        char *name = length && length < MAX_PATH ? strrchr(ini, '\\') : NULL;
        if (name) strcpy(name + 1, "proper_ped_density.ini");
        g_have_hours = name && read_hours(ini);
        log_line(VERSION ": outside the cities, the people of the game come one by one%s.",
                 g_have_hours ? " and follow the hours of Proper Ped Density" : ". The tables with the hours were not found");
    }
    if (!mod) {
        log_line(VERSION ": Proper Ped Density is not loaded.");
        return;
    }
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(mod + ((const IMAGE_DOS_HEADER *)mod)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != PPD_TIME_STAMP) {
        log_line(VERSION ": this is not Proper Ped Density 0.2, so its crowd is not removed in cutscenes.");
        return;
    }
    g_enabled = mod + PPD_ENABLED;
    log_line(VERSION ": the crowd of Proper Ped Density is removed in cutscenes and mission scenes.");
    log_line(install_view(mod) ? VERSION ": in view of the camera, new people appear only where the distant crowd starts."
                               : VERSION ": the check for people in view was not added.");
}

static void before_ped_update(void) {
    static float last_asked = 1.0f;
    static int in_scene;
    static uint8_t enabled;
    float asked = g_asked;
    int scene = asked == 0.0f || *(volatile uint8_t *)CUTSCENE_RUNNING;
    find_ped_density_mod();
    before_people_outside();
    /* When we switch the crowd off, Proper Ped Density puts back the density from before, so in a scene we write the
     * value in every frame. */
    if (asked != last_asked || scene || in_scene) *(volatile float *)PED_DENSITY = asked;
    last_asked = asked;
    if (g_enabled) {
        if (scene) {
            if (!in_scene) enabled = *g_enabled;
            else if (*g_enabled) enabled = 1; /* its settings were loaded again during the scene */
            *g_enabled = 0;
        } else if (in_scene) {
            *g_enabled = enabled;
        }
    }
    in_scene = scene;
}

static void __cdecl update_peds(int generate) {
    before_ped_update();
    ((void(__cdecl *)(int))UPDATE_PEDS)(generate);
}

static void write_code(uint32_t at, uint32_t value) {
    DWORD old;
    if (!VirtualProtect((void *)at, 4, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy((void *)at, &value, 4);
    VirtualProtect((void *)at, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)at, 4);
}

static int install_scenes(void) {
    int known = 1;
    for (int i = 0; i < COUNT(kOperands); i++)
        known &= *(uint32_t *)kOperands[i].at == PED_DENSITY && !memcmp((void *)(kOperands[i].at - 2), kOperands[i].opcode, 2);
    for (int i = 0; i < COUNT(kUpdateCalls); i++)
        known &= *(uint8_t *)kUpdateCalls[i] == 0xE8 && *(uint32_t *)(kUpdateCalls[i] + 1) == UPDATE_PEDS - kUpdateCalls[i] - 5;
    if (!known) {
        log_line(VERSION ": this is not the version of the game we know, so nothing changes in cutscenes.");
        return 0;
    }
    for (int i = 0; i < COUNT(kOperands); i++) write_code(kOperands[i].at, (uint32_t)(uintptr_t)&g_asked);
    for (int i = 0; i < COUNT(kUpdateCalls); i++)
        write_code(kUpdateCalls[i] + 1, (uint32_t)(uintptr_t)update_peds - kUpdateCalls[i] - 5);
    return 1;
}

/* The calls in CPopulation::AddToPopulation and CPopulation::Update that we replace. */
static const struct {
    uint32_t at, target;
    void *ours;
} kPeopleCalls[] = {
    {0x614A2C, CHOOSE_PERSON, choose_person},
    {0x614B1C, PLACE_ON_PATHS, place_on_paths},
    {0x616837, FILL_SEATS, fill_seats},
};
#define UNSEEN_OPERAND 0x612142u /* CPopulation::ManagePed: fmul dword ptr [25.0] */
#define UNSEEN_CONSTANT 0x858FE8u

static float read_number(const char *ini, const char *key, float value, float least, float most) {
    char text[32], *end;
    GetPrivateProfileStringA("OutsideCities", key, "", text, sizeof text, ini);
    float number = strtof(text, &end);
    if (end == text || !(number >= least && number <= most)) return value;
    return number;
}

static int install_people(void) {
    char ini[MAX_PATH * 2];
    snprintf(ini, sizeof ini, "%sAppRecipes.PedDensity.ini", g_game);
    if (!GetPrivateProfileIntA("OutsideCities", "Enabled", 1, ini)) return 0;
    g_share = read_number(ini, "PeopleShare", g_share, 0, 1);
    g_metres = read_number(ini, "MetresBetween", g_metres, 0, 100);
    g_interval = (uint32_t)read_number(ini, "MillisecondsBetween", (float)g_interval, 0, 60000);

    int known = *(uint16_t *)(UNSEEN_OPERAND - 2) == 0x0DD8 && *(uint32_t *)UNSEEN_OPERAND == UNSEEN_CONSTANT;
    for (int i = 0; i < COUNT(kPeopleCalls); i++) {
        uint32_t at = kPeopleCalls[i].at;
        known &= *(uint8_t *)at == 0xE8 && *(uint32_t *)(at + 1) == kPeopleCalls[i].target - at - 5;
    }
    if (!known) {
        log_line(VERSION ": the code that creates people is not the one we know, so nothing changes outside the cities.");
        return 0;
    }
    for (int i = 0; i < COUNT(kPeopleCalls); i++)
        write_code(kPeopleCalls[i].at + 1, (uint32_t)(uintptr_t)kPeopleCalls[i].ours - kPeopleCalls[i].at - 5);
    write_code(UNSEEN_OPERAND, (uint32_t)(uintptr_t)&g_unseen);
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DWORD length = GetModuleFileNameA(module, g_game, sizeof g_game);
        char *name = strrchr(g_game, '\\');
        if (!length || length >= sizeof g_game - 32 || !name) return TRUE;
        name[1] = 0;
        snprintf(g_log_path, sizeof g_log_path, "%sAppRecipes.PedDensity.log", g_game);
        apply_switch();
        /* Outside the cities we need the call before every update, which install_scenes adds. */
        g_spread = install_scenes() && install_people();
    }
    return TRUE;
}
