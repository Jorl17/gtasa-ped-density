/* Usage: test_ped_density.exe <folder like the game's, with a backslash> <gta_sa.exe> <proper_ped_density.asi>
 *        <proper_ped_density.ini>
 * Tests the switch on the files in the folder, and the scenes and the people outside the cities with the
 * code of the game and of Proper Ped Density. */
#include "ped_density.c"

static uint8_t g_space[0x1000000]; /* this program starts at 0x400000, so the addresses of the game are in here */
static int g_bad;
static void expect(const char *what, int ok) { printf("%s: %s\n", what, ok ? "ok" : "WRONG"); g_bad |= !ok; }
static LONG WINAPI crashed(EXCEPTION_POINTERS *e) { printf("crash at 0x%X\n", (unsigned)e->ContextRecord->Eip); fflush(stdout); ExitProcess(3); }

static void load(const char *path, uint8_t *to, uint32_t first, uint32_t last) {
    DWORD size;
    char *file = read_file(path, &size);
    if (!file) { printf("cannot read %s\n", path); ExitProcess(2); }
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(file + ((const IMAGE_DOS_HEADER *)file)->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    if (!first) memcpy(to, file, 0x1000);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        for (uint32_t k = 0; k < s[i].SizeOfRawData; k++) {
            uint32_t at = s[i].VirtualAddress + k;
            if (at >= first && at < last) to[at] = (uint8_t)file[s[i].PointerToRawData + k];
        }
    free(file);
}
#define F(at) (*(volatile float *)(uintptr_t)(at))
static uint8_t *g_mod;
static float g_seen; /* the density when the game updates its pedestrians */
static void __cdecl fake_update(int g) { (void)g; g_seen = F(PED_DENSITY); }

/* One frame: the game updates its pedestrians, and then Proper Ped Density runs. In it we run its own function that
 * writes the density, or what it does when it is off. */
static void frame(void) {
    ((void(__cdecl *)(int))(uintptr_t)(kUpdateCalls[1] + 5 + *(uint32_t *)(kUpdateCalls[1] + 1)))(1);
    if (g_mod[PPD_ENABLED]) { ((void (*)(void))(g_mod + 0x29A60))(); return; }
    if (F(g_mod + 0xFF7C4) >= 0 && F(PED_DENSITY) == F(g_mod + 0xFF7C4)) F(PED_DENSITY) = F(g_mod + 0xFF7C8);
    F(g_mod + 0xFF7C4) = -1;
}
static void script_sets(float value) { /* the store in SET_PED_DENSITY_MULTIPLIER, with the address it has now */
    F(*(uint32_t *)0x485527) = value;
}

/* Runs the code of the mod from the place where a position in view is accepted, and reports which way it goes. */
static int g_way;
static uint32_t g_sp, g_from, g_depth;
static float g_x, g_y;
__attribute__((naked)) static void way_accept(void) { __asm__("movl $1, %0\n jmp *%1" : "=m"(g_way) : "m"(g_depth)); }
__attribute__((naked)) static void way_reject(void) { __asm__("movl $2, %0\n jmp *%1" : "=m"(g_way) : "m"(g_depth)); }
static int g_fpu; /* values on the FPU stack afterwards */
static int in_view(float x, float y) {
    uint16_t env[14];
    g_x = x; g_y = y; g_way = 0;
    __asm__ volatile(
        "pushal\n movl %%esp, %0\n movl $1f, %1\n subl $0x100, %%esp\n"
        "movl %2, %%eax\n movl %%eax, 0x10(%%esp)\n movl %3, %%eax\n movl %%eax, 0x24(%%esp)\n"
        "fninit\n fld1\n fldz\n" /* the two values the mod keeps on the FPU stack */
        "jmp *%4\n"
        "1: movl %0, %%esp\n fnstenv %5\n fninit\n popal\n"
        : "+m"(g_sp), "+m"(g_depth) : "m"(g_x), "m"(g_y), "m"(g_from), "m"(env) : "memory", "cc");
    g_fpu = (8 - ((env[2] >> 11) & 7)) & 7;
    return g_way;
}
static void jump_to(uint8_t *at, void *to) {
    at[0] = 0xE9;
    *(uint32_t *)(at + 1) = (uint32_t)(uintptr_t)to - (uint32_t)(uintptr_t)at - 5;
}

/* ---- people outside the cities ----
 * We run AddToPopulation, the function of the game that creates people, in a simple world: one street in x direction
 * with path points from STREET_FROM to STREET_TO. We replace the functions it calls for paths, collisions and models.
 * When it creates somebody, we add an entry to the pool of people and leave the function. */
#define STREET_FROM 600.0f
#define STREET_TO 860.0f
#define CIVILIAN 4
#define PEOPLE 140
static uint8_t g_people[PEOPLE][PED_SIZE], g_people_flags[PEOPLE];
static uint32_t g_people_pool[4], g_exit_sp, g_exit_fs;
static float g_player[3], g_view = 1; /* the player looks towards higher x (1) or lower x (-1) */
static float g_speed_factor = 1, g_args[4];
static unsigned g_seed = 1;
static float random_part(void) { g_seed = g_seed * 1103515245u + 12345u; return (float)(g_seed >> 16 & 0x7FFF) / 32768.0f; }

static int add_person(float x, float y, int by) {
    for (int i = 0; i < PEOPLE; i++) {
        if (!(g_people_flags[i] & 0x80)) continue;
        memset(g_people[i], 0, PED_SIZE);
        g_people_flags[i] = 1;
        *(int32_t *)(g_people[i] + PED_TYPE) = CIVILIAN;
        g_people[i][PED_CREATED_BY] = (uint8_t)by;
        *(float *)(g_people[i] + 4) = x;
        *(float *)(g_people[i] + 8) = y;
        return 1;
    }
    return 0;
}
static float person_x(int i) { return *(float *)(g_people[i] + 4); }
static int people_by(int by) {
    int n = 0;
    for (int i = 0; i < PEOPLE; i++) n += !(g_people_flags[i] & 0x80) && g_people[i][PED_CREATED_BY] == by;
    return n;
}
static void no_people(void) { memset(g_people_flags, 0x80, sizeof g_people_flags); }

__attribute__((naked)) static void leave_function(void) {
    __asm__("movl %0, %%esp\n movl %1, %%eax\n movl %%eax, %%fs:0\n fninit\n popal\n ret" :: "m"(g_exit_sp), "m"(g_exit_fs));
}
__attribute__((naked)) static void run_function(void) { /* the arguments are for a ring of 55 to 90 m in view and 15 to 25 m out of view */
    __asm__("pushal\n movl %%fs:0, %%eax\n movl %%eax, %0\n movl %%esp, %1\n"
            "pushl %5\n pushl %4\n pushl %3\n pushl %2\n movl $0x614720, %%eax\n call *%%eax\n"
            "movl %1, %%esp\n popal\n ret"
            : "=m"(g_exit_fs), "=m"(g_exit_sp) : "m"(g_args[0]), "m"(g_args[1]), "m"(g_args[2]), "m"(g_args[3]));
}
static int __cdecl fake_yes(void) { return 1; }
static int __cdecl fake_no(void) { return 0; }
static float *__cdecl fake_player_position(int player) { (void)player; return g_player; }
static uint8_t __cdecl fake_choose(int *type, int *model, int a, int b) { (void)a; (void)b; *type = CIVILIAN; *model = 7; return 1; }
static float g_unseen_from, g_unseen_to;
static uint8_t __thiscall fake_paths(void *paths, float x, float y, float seen_from, float seen_to, float unseen_from, float unseen_to,
                                     float *position, uint16_t *node, uint16_t *next, float *between, int any, void *camera) {
    (void)paths; (void)any; (void)camera; (void)y;
    g_unseen_from = unseen_from; g_unseen_to = unseen_to;
    for (int i = 0; i < 300; i++) {
        float at = STREET_FROM + random_part() * (STREET_TO - STREET_FROM), d = at - x;
        int seen = d * g_view > 0;
        if (d < 0) d = -d;
        if (seen ? d <= seen_from || d >= seen_to : d <= unseen_from || d >= unseen_to) continue;
        position[0] = at; position[1] = 0; position[2] = 0;
        node[0] = node[1] = next[0] = next[1] = 0;
        *between = 0;
        return 1;
    }
    return 0;
}
static void __cdecl fake_add(int type, int model, float *position, int wander) {
    (void)type; (void)model; (void)wander;
    add_person(position[0], position[1], 1);
    leave_function();
}
static void run_people(void) {
    g_args[0] = 55 * g_speed_factor; g_args[1] = 90 * g_speed_factor;
    g_args[2] = 25 * g_speed_factor - 10; g_args[3] = 25 * g_speed_factor;
    run_function();
}
static void one_frame_of_people(void) { /* as in CPopulation::Update */
    *(int32_t *)0xC0EC28 = people_by(1) + people_by(2);
    run_people();
    *(uint32_t *)GAME_TIME_MS += 17;
}
static int nearest_metres(void) { /* the smallest distance between two people of the game */
    float least = 1e6f;
    for (int i = 0; i < PEOPLE; i++)
        for (int k = 0; k < i; k++) {
            if ((g_people_flags[i] | g_people_flags[k]) & 0x80) continue;
            float d = person_x(i) - person_x(k);
            if (d < 0) d = -d;
            if (d < least) least = d;
        }
    return (int)least;
}
/* The player arrives from the west at 30 m a second for `frames` frames. Return the most people created in a second. */
static int arrive(int frames) {
    int before = 0, most = 0;
    no_people();
    g_player[0] = 516; g_view = 1; g_speed_factor = 1.4f;
    for (int i = 1; i <= frames; i++) {
        before_people_outside();
        one_frame_of_people();
        g_player[0] += 0.5f;
        if (i % 60 == 0) {
            int now = people_by(1);
            if (now - before > most) most = now - before;
            before = now;
        }
    }
    return most;
}
static int g_seat_calls;
static int __cdecl fake_seats(float x, float y, float z, float a, float b, float c, float d, int e, int f) {
    (void)x; (void)y; (void)z; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    return ++g_seat_calls, 1;
}

static void test_people(const char *ppd_ini) {
    static float matrix_player[0x20];
    static uint8_t player[0x800], player_data[0x100];
    static uint32_t model[0x20];
    static uint8_t path_nodes[0x40];
    g_people_pool[0] = (uint32_t)(uintptr_t)g_people; g_people_pool[1] = (uint32_t)(uintptr_t)g_people_flags; g_people_pool[2] = PEOPLE;
    *(uint32_t *)PED_POOL = (uint32_t)(uintptr_t)g_people_pool;
    *(uint32_t *)(player + 0x480) = (uint32_t)(uintptr_t)matrix_player; /* the data of the player: wanted level 0 */
    matrix_player[0] = 0; *(uint32_t *)matrix_player = (uint32_t)(uintptr_t)player_data;
    *(uint8_t *)0xB7CD74 = 0;
    *(uint32_t *)0xB7CD98 = (uint32_t)(uintptr_t)player;
    model[7] = 1; /* the model is loaded */
    *(uint32_t *)(0xA9B0C8 + 7 * 4) = (uint32_t)(uintptr_t)model;
    path_nodes[0x1A] = 0x0F; /* people always use these paths */
    *(uint32_t *)0x96F854 = (uint32_t)(uintptr_t)path_nodes;
    static const struct { uint32_t at; void *to; } fakes[] = {
        {0x4439C0, fake_no}, {0x443AC0, fake_no}, {0x441C10, fake_no}, {0x43D1F0, fake_no}, {FEWER_PEOPLE, fake_no},
        {0x56E250, fake_player_position}, {0x56E0D0, fake_no}, {0x56E230, fake_player_position},
        {CHOOSE_PERSON, fake_choose}, {PLACE_ON_PATHS, fake_paths}, {0x616860, fake_yes},
        {0x821B1E, fake_no}, {0x612710, fake_add}, {FILL_SEATS, fake_seats}, {0x615955, leave_function},
    };
    for (int i = 0; i < COUNT(fakes); i++) jump_to((uint8_t *)fakes[i].at, fakes[i].to);
    /* CPathFind::TakeWidthIntoAccountForCoors is thiscall with 5 arguments: ret 20. */
    memcpy((void *)0x44DA30, "\xC2\x14\x00", 3);
    /* CCamera::IsSphereVisible is thiscall with 2 arguments: xor al, al and ret 8. */
    memcpy((void *)0x420D40, "\x30\xC0\xC2\x08\x00", 5);
    F(0xC0BC40) = 32; F(0xC0BC44) = F(0xC0BC48) = F(0xC0E978) = 0; /* the countryside by day in the game */
    *(int32_t *)MOST_PEOPLE = 50;
    *(int32_t *)0x8D2534 = -1;
    F(PED_DENSITY) = 1;
    *(int32_t *)CURRENT_CITY = 0; *(int32_t *)CURRENT_AREA = 0;
    *(uint8_t *)GAME_DAY = 1; *(uint8_t *)GAME_HOUR = 12; *(uint8_t *)GAME_MINUTE = 0;
    *(uint32_t *)GAME_TIME_MS = 100000;

    int alone = arrive(60);
    printf("the game alone: %d people in the first second, %d m between the closest\n", alone, nearest_metres());
    expect("the game alone creates a batch in a second", alone >= 25);

    expect("the checks for people are added once", install_people() && !install_people());
    g_spread = 1;
    expect("the hours of Proper Ped Density", g_have_hours = read_hours(ppd_ini));
    int spread = arrive(60);
    printf("with the checks: %d people in the first second, %d m between the closest\n", spread, nearest_metres());
    expect("arrival: a few people in the first second", spread >= 1 && spread <= 2);
    spread = arrive(300);
    printf("with the checks, 5 seconds: at most %d in a second, %d people, %d m between the closest\n", spread, people_by(1), nearest_metres());
    expect("arrival: never more than two in a second", spread <= 2);
    expect("arrival: the village is not empty", people_by(1) >= 4);
    expect("nobody appears close to another person", nearest_metres() >= 15);
    expect("the batch is counted", g_batch.running && g_batch.missing == 32 && g_batch.lines == 0);
    *(uint32_t *)GAME_TIME_MS += BATCH_MS; before_people_outside();
    expect("and it is in the log once", !g_batch.running && g_batch.lines == 1 && g_batch.created >= 4);

    /* The steady number: the player stands in the middle and the people have time to come. */
    no_people(); g_player[0] = 730; g_speed_factor = 1;
    for (int i = 0; i < 6000; i++) { before_people_outside(); one_frame_of_people(); g_view = i / 300 % 2 ? 1 : -1; }
    int far_away = 0;
    for (int i = 0; i < PEOPLE; i++) if (!(g_people_flags[i] & 0x80)) { float d = person_x(i) - 730; far_away += d > 50 || d < -50; }
    printf("standing still: %d people, %d of them beyond 50 m\n", people_by(1), far_away);
    expect("the people are not all around the player", far_away * 2 >= people_by(1));
    expect("out of view: larger distances", g_unseen_from > 25 && g_unseen_to > 75);
    expect("people out of view stay until 90 m", g_unseen == UNSEEN_FAR && *(uint32_t *)UNSEEN_OPERAND == (uint32_t)(uintptr_t)&g_unseen);

    /* The number, without the distance between people, which the short street would limit. */
    g_metres = 0; no_people();
    for (int i = 0; i < 6000; i++) { before_people_outside(); one_frame_of_people(); }
    expect("Sunday noon: 32 * 0.65 * 0.90 = 18.7", people_by(1) == 19);
    no_people(); for (int i = 0; i < 18; i++) add_person(3000, 3000, 2);
    for (int i = 0; i < 6000; i++) { before_people_outside(); one_frame_of_people(); }
    expect("with 18 people of scripts: (32 - 18) * 0.585 = 8.2", people_by(1) == 9 && people_by(2) == 18);
    *(uint8_t *)GAME_HOUR = 3; no_people(); F(0xC0BC40) = 22;
    for (int i = 0; i < 6000; i++) { before_people_outside(); one_frame_of_people(); }
    expect("Sunday 3:00: 22 * 0.65 * 0.04 = 0.6", people_by(1) == 1);
    expect("one person at night is not a batch", !g_batch.running || g_batch.created < BATCH_CAME);
    *(uint8_t *)GAME_HOUR = 12; F(0xC0BC40) = 32;

    no_people(); *(uint8_t *)FRAMES_TO_FILL = 1; before_people_outside();
    for (int i = 0; i < 100; i++) one_frame_of_people();
    expect("behind a loading screen: the streets are filled at once, up to our number", people_by(1) == 19);
    *(uint8_t *)FRAMES_TO_FILL = 0;

    *(int32_t *)CURRENT_CITY = 1;
    int city = arrive(60);
    expect("a city: as the game does it", city == alone && g_unseen == UNSEEN_NEAR && F(UNSEEN_CONSTANT) == UNSEEN_NEAR);
    expect("a city: the distances of the game", g_unseen_from == 25 * 1.4f - 10 && g_unseen_to == 25 * 1.4f);
    *(int32_t *)CURRENT_CITY = 0; *(int32_t *)CURRENT_AREA = 5; before_people_outside();
    expect("an interior: as the game does it", !g_outside && g_unseen == UNSEEN_NEAR);
    *(int32_t *)CURRENT_AREA = 0; before_people_outside();

    int(__cdecl * seats)(float, float, float, float, float, float, float, int, int) = (void *)(uintptr_t)(0x61683C + *(uint32_t *)0x616838);
    for (int i = 0; i < 100; i++, *(uint32_t *)GAME_TIME_MS += 17) seats(0, 0, 0, 55, 90, 15, 25, -1, 1);
    expect("seats: one person every 0.7 s", g_seat_calls == 3);
    expect("the weekend", is_weekend(6, 20) && !is_weekend(6, 19) && is_weekend(1, 19) && !is_weekend(1, 20));
}

int main(int argc, char **argv) {
    if (argc != 5) return 2;
    SetUnhandledExceptionFilter(crashed);
    snprintf(g_game, sizeof g_game, "%s", argv[1]);
    snprintf(g_log_path, sizeof g_log_path, "%stest.log", argv[1]);
    apply_switch();

    uintptr_t from = (uintptr_t)g_space, to = from + sizeof g_space;
    DWORD old;
    if (from > 0x468000 || to < 0xC00000) { printf("bad layout %X %X\n", (unsigned)from, (unsigned)to); return 2; }
    VirtualProtect(g_space, sizeof g_space, PAGE_EXECUTE_READWRITE, &old);
    load(argv[2], (uint8_t *)0x400000, (uint32_t)(from - 0x400000) + 0x1000, 0x7C0000);
    F(PED_DENSITY) = 1;
    /* CPopulation::Update is replaced by our own function. */
    *(uint8_t *)UPDATE_PEDS = 0xE9;
    *(uint32_t *)(UPDATE_PEDS + 1) = (uint32_t)(uintptr_t)fake_update - UPDATE_PEDS - 5;
    g_mod = VirtualAlloc((void *)0x10000000, 0x200000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!g_mod) return 2;
    load(argv[3], g_mod, 0, 0x200000);
    expect("the game and the mod are the versions we know", install_scenes() &&
           ((IMAGE_NT_HEADERS32 *)(g_mod + ((IMAGE_DOS_HEADER *)g_mod)->e_lfanew))->FileHeader.TimeDateStamp == PPD_TIME_STAMP);
    frame(); /* looks for the mod, which is not a loaded module here */
    g_enabled = g_mod + PPD_ENABLED;
    *g_enabled = 1;

    F(g_mod + 0x108ED4) = 0; /* a city zone: only the crowd of the mod */
    frame(); frame();
    expect("city: no pedestrians of the game, crowd on", g_seen == 0 && *g_enabled == 1);
    script_sets(0);
    frame(); frame(); frame();
    expect("mission scene: no pedestrians and no crowd", g_seen == 0 && !*g_enabled);
    *g_enabled = 1; frame(); frame();
    expect("settings loaded again in the scene: still no crowd", g_seen == 0 && !*g_enabled);
    script_sets(1);
    frame();
    expect("after the scene: crowd on", *g_enabled == 1);
    frame();
    expect("after the scene: no pedestrians of the game in the city", g_seen == 0);
    *(uint8_t *)CUTSCENE_RUNNING = 1; F(*(uint32_t *)0x5AFBD6) = 0;
    frame(); frame();
    expect("cutscene: no pedestrians and no crowd", g_seen == 0 && !*g_enabled);
    *(uint8_t *)CUTSCENE_RUNNING = 0; F(*(uint32_t *)0x5AFD84) = 1;
    frame(); frame();
    expect("after the cutscene: crowd on", *g_enabled == 1 && g_seen == 0);

    F(g_mod + 0x108ED4) = 1; /* a zone where the game has its own pedestrians */
    frame(); frame();
    expect("countryside: pedestrians of the game", g_seen == 1);
    script_sets(0.5f); frame(); frame();
    expect("a script asks for half: half", g_seen == 0.5f && *g_enabled == 1);
    script_sets(0); frame(); frame(); frame();
    expect("mission scene there: none", g_seen == 0 && !*g_enabled);
    script_sets(1); frame(); frame();
    expect("after it: as before", g_seen == 1 && *g_enabled == 1);
    *g_enabled = 0; frame(); script_sets(0); frame(); script_sets(1); frame(); frame();
    expect("a crowd that was off stays off, and the density is 1", !*g_enabled && g_seen == 1);

    F(g_mod + PPD_PLAYER_X) = 2000; F(g_mod + PPD_PLAYER_Y) = -1500; F(g_mod + PPD_PROXY_MIN_RADIUS) = 88;
    jump_to(g_mod + PPD_ACCEPT, way_accept);
    jump_to(g_mod + PPD_REJECT, way_reject);
    g_from = (uint32_t)(uintptr_t)(g_mod + PPD_IN_VIEW);
    expect("in view at 50 m, the mod alone: accepted", in_view(2050, -1500) == 1);
    int depth = g_fpu;
    expect("the check is added once", install_view(g_mod) && !install_view(g_mod));
    expect("in view at 50 m: another position", in_view(2050, -1500) == 2 && g_fpu == 2);
    expect("in view at 87 m: another position", in_view(2000, -1587) == 2);
    expect("in view at 89 m: accepted as before", in_view(1911, -1500) == 1 && g_fpu == depth);
    F(g_mod + PPD_PROXY_MIN_RADIUS) = 40;
    expect("the distance follows the settings of the mod", in_view(2050, -1500) == 1);
    test_people(argv[4]);
    printf(g_bad ? "FAILED\n" : "all ok\n");
    return g_bad;
}
