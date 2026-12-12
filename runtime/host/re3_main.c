/* re3_main.c - the Android (and any SDL2) host for the lifted ResidentEvil3.exe.
 *
 * The game files are the user's own GOG copy, copied to the device (never in the
 * APK): on Android the app's external files folder, elsewhere argv[1]. Guest
 * drive C: is that folder, and the game runs from C:\ResidentEvil3.exe on
 * pcrecomp's win32hle (the Win32/DirectX 6 layer on SDL2).
 */
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "host.h"
#include "ddraw_int.h"
int re3_gles_start(void);                              /* re3_gles.c */
#ifdef __ANDROID__
#include <android/log.h>
#endif

extern const win32hle_shim re3_shims[], re3_diag_shims[], re3_early_shims[];   /* re3_shims.c */
void re3_pad_init(void);                                                       /* re3_pad.c */
void re3_movie_init(void);                                                     /* re3_movie.c */
extern volatile int g_re3_booted, g_re3_merce;                                 /* re3_hud.c */

static char g_dir[1024];
static char g_exe[64] = "ResidentEvil3.exe";   /* or RE3_MERCE.exe, The Mercenaries: the app's argument */
static int  g_rc;

static void *game_thread(void *arg) {
    (void)arg;
    char exe[1100], cmd[80];
    snprintf(exe, sizeof exe, "%s/%s", g_dir, g_exe);
    snprintf(cmd, sizeof cmd, "C:\\%s", g_exe);
    if (getenv("RE3_SLEEPTRACE")) win32hle_register(re3_diag_shims);   /* first registered wins */
    win32hle_register(re3_early_shims);
    recomp_host_init();
    win32hle_register(re3_shims);
    re3_movie_init();                                  /* CLSID_AMMultiMediaStream on pl_mpeg */
    hle_set_drive('c', g_dir);
    hle_set_command_line(cmd);
    /* The SDL window the DirectDraw/Direct3D picture is shown in (full screen),
     * made on this thread: the game's message pump presents from here. */
    if (hle_screen_open("Resident Evil 3", 1, 0) != 0) fprintf(stderr, "[re3] no screen\n");
    /* The game draws 4:3; the Thor's top screen is 16:9. RE3_ASPECT in re3.env:
     * stretch (default: the whole picture over the whole screen), zoom (fill the
     * screen at 4:3, top and bottom cut off), 4:3 (bars at the sides). */
    {
        const char *a = getenv("RE3_ASPECT");
        hle_screen_fit(a && !strcmp(a, "4:3") ? 0 : a && !strcmp(a, "zoom") ? 2 : 1);
    }
    re3_gles_start();                                  /* Direct3D on the GPU (OpenGL ES 3), unless RE3_GPU=0 */
    re3_pad_init();                                    /* the Thor's buttons as the game's keys */
    if (recomp_host_boot_permissive(exe)) { fprintf(stderr, "[re3] boot failed: %s\n", exe); g_rc = 2; return NULL; }
    g_re3_booted = 1;                                  /* the tracker may read guest memory now */
    g_rc = (int)recomp_host_run();
    fprintf(stderr, "[re3] game returned %d\n", g_rc);
    return NULL;
}

/* re3.env in the game folder: KEY=VALUE lines (the runtime's HLE_*TRACE switches),
 * so tracing can be switched on without a rebuild. */
static void load_env(void) {
    char path[1100], line[512];
    snprintf(path, sizeof path, "%s/re3.env", g_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
        fprintf(stderr, "[re3] env %s=%s\n", line, eq + 1);
    }
    fclose(f);
}

/* RE3_TABLES=1: after 10 s, find the image loader's 8-bit -> n-bit channel tables
 * (0x4FA560: entry i = trunc(i * (2^n - 1) / 255 + 0.5)) in guest memory and print
 * their top entries; one past 2^n - 1 means a colour channel overflows. */
static void probe_tables(void) {
    FILE *maps = fopen("/proc/self/maps", "r");
    char line[512];
    uintptr_t base = (uintptr_t)g_mem_base;
    while (maps && fgets(line, sizeof line, maps)) {
        unsigned long lo, hi;
        char perm[8];
        if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perm) != 3 || perm[0] != 'r') continue;
        if (lo < base || hi > base + 0x100000000ull) continue;
        for (uint32_t va = (uint32_t)(lo - base); va + 1024 <= (uint32_t)(hi - base - 1) + 1u; va += 4) {
            /* 5-bit tables start 0,0,0,0,0,1 and end at 31 */
            if (MEM32(va) || MEM32(va + 4 * 4) || MEM32(va + 4 * 5) != 1 || MEM32(va + 4 * 13) != 2) continue;
            fprintf(stderr, "[tables] %08X: [128]=%u [250..255]= %u %u %u %u %u %u\n", va, MEM32(va + 4 * 128),
                    MEM32(va + 4 * 250), MEM32(va + 4 * 251), MEM32(va + 4 * 252), MEM32(va + 4 * 253),
                    MEM32(va + 4 * 254), MEM32(va + 4 * 255));
        }
    }
    if (maps) fclose(maps);
    fprintf(stderr, "[tables] done\n");
}

/* RE3_DUMP=<obj va>,<obj va>...: after 10 s, write those DirectDraw surfaces
 * (object VAs from HLE_DDTRACE's CreateSurface lines) to surf_<va>.bin in the game
 * folder: w, h, bpp, pitch, r, g, b, a masks (8 x u32), then the pixel rows. */
static void dump_surfaces(const char *list) {
    char buf[512];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        uint32_t va = (uint32_t)strtoul(tok, NULL, 16);
        surf_t *s = hle_dd_surf(va);
        if (!s) { fprintf(stderr, "[dump] %08X is not a surface\n", va); continue; }
        char path[1200];
        snprintf(path, sizeof path, "%s/surf_%08X.bin", g_dir, va);
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        uint32_t hdr[8] = { (uint32_t)s->w, (uint32_t)s->h, (uint32_t)s->bpp, (uint32_t)s->pitch,
                            s->rmask, s->gmask, s->bmask, s->amask };
        fwrite(hdr, 4, 8, f);
        fwrite(s->px, (size_t)s->pitch, (size_t)s->h, f);
        fclose(f);
        fprintf(stderr, "[dump] %08X %dx%d %d bpp masks %X %X %X %X flags %X\n", va, s->w, s->h, s->bpp,
                s->rmask, s->gmask, s->bmask, s->amask, s->pf_flags);
    }
}

/* The game saves into saves/bu00.sav and bu10.sav (bio3.ini Save=.\saves), changing
 * them in place. A file copied in over adb belongs to the shell user and is read-only
 * to the app, so a save would go nowhere: replace each such file with the app's own
 * copy of it (same bytes; written beside it, then renamed over it). */
static void own_saves(void) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/saves", g_dir);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char path[1400], tmp[1410];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || access(path, W_OK) == 0) continue;
        snprintf(tmp, sizeof tmp, "%s.own", path);
        FILE *in = fopen(path, "rb"), *out = in ? fopen(tmp, "wb") : NULL;
        char buf[16384];
        size_t n;
        int ok = in && out;
        while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
        if (in) { ok = ok && !ferror(in); fclose(in); }
        if (out) ok = (fclose(out) == 0) && ok;
        if (ok && rename(tmp, path) == 0) fprintf(stderr, "[re3] save file %s made writable\n", e->d_name);
        else { unlink(tmp); fprintf(stderr, "[re3] save file %s is read-only and could not be fixed\n", e->d_name); }
    }
    closedir(d);
}

/* RE3_SETHP=1 (testing only): while hp.txt in the game folder holds a number, Jill's
 * health is held at it, to see the Caution / Danger displays without taking hits. */
static void *hold_hp(void *arg) {
    (void)arg;
    char path[1100];
    snprintf(path, sizeof path, "%s/hp.txt", g_dir);
    for (;;) {
        usleep(200000);
        FILE *f = fopen(path, "r");
        int hp;
        if (!f) continue;
        if (fscanf(f, "%d", &hp) == 1 && g_re3_booted && hp > 0 && hp <= 200) MEM16(0xA5CCC0u) = (uint16_t)hp;
        fclose(f);
    }
    return NULL;
}

/* RE3_WATCH=1: every 2 s, the import and game function running now (stall hunting). */
static void *watchdog(void *arg) {
    (void)arg;
    int n = 0;
    for (;;) {
        sleep(2);
        if (++n == 5 && getenv("RE3_TABLES")) probe_tables();
        if (getenv("RE3_DUMP") && n * 2 == (getenv("RE3_DUMP_SEC") ? atoi(getenv("RE3_DUMP_SEC")) : 10)) dump_surfaces(getenv("RE3_DUMP"));
        fprintf(stderr, "[watch] import %s, func %06X, esp %08X\n",
                g_cur_import ? g_cur_import : "-", g_cur_func, g_esp);
    }
    return NULL;
}

int main(int argc, char **argv) {
#ifdef __ANDROID__
    /* landscape only: the runtime makes a resizable window, which SDL otherwise lets turn to
       portrait on a phone held upright (the Thor is landscape anyway) */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    /* the app's folder, or the game's own folder in it when the app holds several games */
    const char *ext = getenv("RE3_DIR");
    if (!ext || !*ext) ext = SDL_AndroidGetExternalStoragePath();
    snprintf(g_dir, sizeof g_dir, "%s", ext ? ext : ".");
    const char *which = argc > 1 ? argv[1] : NULL;         /* the app's argument: the exe */
#else
    snprintf(g_dir, sizeof g_dir, "%s", argc > 1 ? argv[1] : ".");
    const char *which = argc > 2 ? argv[2] : NULL;
#endif
    if (which && *which && !strchr(which, '/') && !strchr(which, '\\')) snprintf(g_exe, sizeof g_exe, "%s", which);
    g_re3_merce = strcasecmp(g_exe, "RE3_MERCE.exe") == 0;
    char log[1100];
    snprintf(log, sizeof log, "%s/%s", g_dir, g_re3_merce ? "merce.log" : "re3.log");
    freopen(log, "w", stderr);
    setvbuf(stderr, NULL, _IOLBF, 0);
    load_env();
    if (chdir(g_dir) != 0) fprintf(stderr, "[re3] cannot enter %s\n", g_dir);
    fprintf(stderr, "[re3] game folder %s, %s\n", g_dir, g_exe);
    own_saves();
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "re3", "game folder %s, log in re3.log", g_dir);
#endif
    /* Lifted code nests deeply on the host stack: give it a big one. */
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256u << 20);
    pthread_t t;
    if (pthread_create(&t, &a, game_thread, NULL) != 0) { fprintf(stderr, "[re3] no game thread\n"); return 1; }
    if (getenv("RE3_WATCH")) { pthread_t w; pthread_create(&w, NULL, watchdog, NULL); }
    if (getenv("RE3_SETHP")) { pthread_t h; pthread_create(&h, NULL, hold_hp, NULL); }
    if (getenv("RE3_TRACE")) win32hle_trace = 1;
    pthread_join(t, NULL);
    fflush(stderr);
    return g_rc;
}
