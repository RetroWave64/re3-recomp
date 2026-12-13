/* re3_pad.c - the Thor's built-in controller (any SDL game controller) as the
 * keyboard the game reads.
 *
 * win32hle's DirectInput has a keyboard and mouse but no joystick, so the pad is
 * turned into key presses: each button stands for one of bio3.ini's [Keyboard]
 * bindings. Which button is which binding follows bio3.ini's own [Gamepad]
 * section (DIJOYSTATE button numbers, read as an XInput-style pad: 0 A, 1 B, 2 X,
 * 3 Y, 4 LB, 5 RB, 6 Back, 7 Start):
 *
 *   d-pad / left stick  Key1-4  arrows       move
 *   A                   KeyD    Space        action / confirm
 *   B                   KeyC    Z            cancel / run
 *   X                   Key6    V
 *   Y                   KeyC    Z            (unbound in bio3.ini: a second cancel)
 *   LB, L2              Key8    B
 *   RB, R2              Key9    S
 *   Back (Select)       Key7    M
 *   Start               KeyA    X
 *   right stick click   KeyB    Q
 *
 * RE3_PADMAP in re3.env overrides it: a comma list of up to 16 virtual-key codes
 * (hex, 0 for none) for A B X Y LB RB Back Start LS RS L2 R2 Up Down Left Right.
 * Buttons that press the same key are OR-ed together.
 *
 * CONTROLS MODERN (RE3_CONTROLS=modern, the start screen's OPTIONS): the left stick moves
 * Jill the way it points on screen. While she stands, walks or runs under control (re3_jill_free)
 * and the d-pad is not held, a pushed stick does not press the arrows: Jill's facing (her
 * work + 0x6E, 4096 a turn) is set to the stick's direction in the room, and only Up is
 * pressed, so the game walks (or, with run held, runs) her that way with its own collision
 * and animation. The room's direction for the stick comes from the camera on screen: the
 * room's camera list (the RDT's RID, pointed to by [[0xA5C898] + 0x24], 0x20 bytes each:
 * eye x y z at +4, target x y z at +0x10, as 0x4314B0 reads it), by the camera number
 * (0xA61FAA). Up on the stick is the camera's eye-to-target line on the floor; right is
 * that turned a quarter (y points down). The angle is the game's own (0x456020, which turns
 * enemies toward a point): -atan2(dz, dx). When the camera cuts with the stick held, the
 * old camera's directions stay until the stick is let go or turned more than 45 degrees,
 * so Jill keeps her line through the cut. The d-pad stays tank controls, as does the stick
 * while aiming, in menus and in events.
 *
 * Tactical reload: B pressed while Jill aims (R held, routine 01 05) starts the game's own
 * reload, animation and all, with rounds still in the gun (re3_tactical_reload); pressed during
 * a shot, it waits for her to hold her aim again. B's own key is held back while she aims, so it
 * doesn't open the status screen as well.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "recomp_types.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum { B_A, B_B, B_X, B_Y, B_LB, B_RB, B_BACK, B_START, B_LS, B_RS, B_L2, B_R2, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_N };

/* virtual key and set-1 scan code of each binding */
static const struct { uint8_t vk, scan; } k_keys[] = {
    { 0x26, 0x48 }, { 0x28, 0x50 }, { 0x25, 0x4B }, { 0x27, 0x4D },   /* arrows */
    { 0x20, 0x39 }, { 0x5A, 0x2C }, { 0x56, 0x2F }, { 0x42, 0x30 },   /* Space Z V B */
    { 0x53, 0x1F }, { 0x4D, 0x32 }, { 0x58, 0x2D }, { 0x51, 0x10 },   /* S M X Q */
    { 0x0D, 0x1C }, { 0x1B, 0x01 },                                   /* Enter Esc */
};
static uint8_t g_map[B_N] = {
    [B_A] = 0x20, [B_B] = 0x5A, [B_X] = 0x56, [B_Y] = 0x5A, [B_LB] = 0x42, [B_RB] = 0x53,
    [B_BACK] = 0x4D, [B_START] = 0x58, [B_LS] = 0, [B_RS] = 0x51, [B_L2] = 0x42, [B_R2] = 0x53,
    [B_UP] = 0x26, [B_DOWN] = 0x28, [B_LEFT] = 0x25, [B_RIGHT] = 0x27,
};

static uint8_t scan_of_vk(uint8_t vk) {
    for (size_t i = 0; i < sizeof k_keys / sizeof k_keys[0]; i++)
        if (k_keys[i].vk == vk) return k_keys[i].scan;
    return 0;
}

#define MAX_PADS 4
static SDL_GameController *g_pads[MAX_PADS];
static uint8_t g_down[256];                 /* the keys the pad holds now */
static unsigned g_polls;
static int g_trace;

static void open_pads(void) {
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        int have = 0, slot = -1;
        for (int j = 0; j < MAX_PADS; j++) {
            if (g_pads[j] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[j])) == id) have = 1;
            if (g_pads[j] && !SDL_GameControllerGetAttached(g_pads[j])) { SDL_GameControllerClose(g_pads[j]); g_pads[j] = NULL; }
            if (!g_pads[j] && slot < 0) slot = j;
        }
        if (have || slot < 0) continue;
        g_pads[slot] = SDL_GameControllerOpen(i);
        if (g_pads[slot]) fprintf(stderr, "[pad] opened %s\n", SDL_GameControllerName(g_pads[slot]));
    }
}

void re3_actions_poll(void);                           /* re3_hud.c */

/* The on-screen touch controls (TouchPad.java): the pad buttons they hold, 1 << B_*. They
 * press the same keys as the real pad, through the same map. */
static volatile int g_touch;

__attribute__((visibility("default")))
void Java_com_re3thor_game_TouchPad_nativeHold(void *env, void *cls, int bits) {
    (void)env, (void)cls;
    __atomic_store_n(&g_touch, bits, __ATOMIC_RELAXED);
}

/* ---- CONTROLS MODERN (see the top) ---- */
int re3_jill_free(int *routine);                       /* re3_hud.c */
int re3_tactical_reload(void);                         /* re3_hud.c */
extern volatile int g_re3_booted;

#define A_FACING   0xA5CC62u   /* Jill's work 0xA5CBF4 + 0x6E */
#define A_RDT      0xA5C898u
#define A_STAGE    0xA61FA6u
#define A_ROOM     0xA61FA8u
#define A_CAMERA   0xA61FAAu
#define STICK_GO   14000       /* the stick moves Jill past this (of 32767) */
#define STICK_LET  7000        /* and lets go of the camera it keeps below this */
#define RELOAD_WAIT_MS 600     /* R + B during a shot waits this long for Jill to hold her aim */

static int g_modern;
static struct {
    int held;                  /* the stick is pushed: the fields below are in use */
    int room, camera;          /* where the kept directions came from */
    double fx, fz;             /* the kept camera's up on the stick, in the room (unit) */
    int cut;                   /* the camera changed while held */
    double cut_angle;          /* the stick's angle then */
} g_stick;

/* The camera on screen, eye to target on the floor; 0 when there is none to read. */
static int camera_ahead(double *fx, double *fz) {
    uint32_t rdt = MEM32(A_RDT);
    if (!rdt) return 0;
    uint32_t rid = MEM32(rdt + 0x24u);
    int cam = (int16_t)MEM16(A_CAMERA);
    if (!rid || cam < 0 || cam > 63) return 0;
    uint32_t c = rid + 0x20u * (uint32_t)cam;
    double dx = (double)(int32_t)MEM32(c + 0x10u) - (double)(int32_t)MEM32(c + 0x04u);
    double dz = (double)(int32_t)MEM32(c + 0x18u) - (double)(int32_t)MEM32(c + 0x0Cu);
    double len = sqrt(dx * dx + dz * dz);
    if (len < 1.0) return 0;
    *fx = dx / len, *fz = dz / len;
    return 1;
}

static double angle_apart(double a, double b) {
    double d = fmod(fabs(a - b), 2 * M_PI);
    return d > M_PI ? 2 * M_PI - d : d;
}

/* The stick (SDL axes, y down) while Jill is free: sets her facing and returns 1 if she
 * should walk; 0 leaves the stick to the arrows as before. */
static int modern_stick(int x, int y) {
    double mag = sqrt((double)x * x + (double)y * y);
    if (mag < STICK_LET) g_stick.held = 0;
    if (mag < STICK_GO) return 0;
    double sx = x / mag, sy = -y / mag, angle = atan2(sy, sx);
    int room = MEM16(A_STAGE) << 8 | (MEM16(A_ROOM) & 0xFF), cam = (int16_t)MEM16(A_CAMERA);
    double fx, fz;
    if (!g_stick.held || g_stick.room != room) {
        if (!camera_ahead(&fx, &fz)) return 0;
        g_stick.held = 1, g_stick.room = room, g_stick.camera = cam, g_stick.fx = fx, g_stick.fz = fz, g_stick.cut = 0;
        if (g_trace) fprintf(stderr, "[pad] modern: camera %d ahead (%.2f, %.2f)\n", cam, fx, fz);
    } else if (cam == g_stick.camera) {
        g_stick.cut = 0;
    } else if (!g_stick.cut) {
        g_stick.cut = 1, g_stick.cut_angle = angle;
    } else if (angle_apart(angle, g_stick.cut_angle) > M_PI / 4 && camera_ahead(&fx, &fz)) {
        g_stick.camera = cam, g_stick.fx = fx, g_stick.fz = fz, g_stick.cut = 0;
        if (g_trace) fprintf(stderr, "[pad] modern: new line, camera %d (%.2f, %.2f)\n", cam, fx, fz);
    }
    /* up = the camera's line, right = it turned a quarter: (fz, -fx) with y down */
    double wx = sy * g_stick.fx + sx * g_stick.fz, wz = sy * g_stick.fz - sx * g_stick.fx;
    int facing = (int)lround(-atan2(wz, wx) * 4096.0 / (2 * M_PI)) & 0xFFF;
    MEM16(A_FACING) = (uint16_t)facing;
    return 1;
}

static void pad_poll(void) {
    if ((g_polls++ % 60) == 0) open_pads();
    static const SDL_GameControllerButton k_btn[B_N] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
        SDL_CONTROLLER_BUTTON_INVALID, SDL_CONTROLLER_BUTTON_INVALID,
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
        SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    };
    uint8_t want[256] = { 0 };
    int routine = 0, walk = 0, b_now = 0;
    int free_now = re3_jill_free(&routine) && g_modern;
    int aiming = (routine >> 8) == 0x0105;             /* Jill's routine 01 05 */
    if (!free_now) g_stick.held = 0;
    static int last_routine = -1;
    if (g_trace && g_modern && routine != last_routine) {
        fprintf(stderr, "[pad] routine %06X%s\n", routine, free_now ? "" : " (tank)");
        last_routine = routine;
    }
    for (int j = 0; j < MAX_PADS; j++) {
        SDL_GameController *c = g_pads[j];
        if (!c) continue;
        int held[B_N] = { 0 };
        for (int b = 0; b < B_N; b++)
            if (k_btn[b] != SDL_CONTROLLER_BUTTON_INVALID) held[b] = SDL_GameControllerGetButton(c, k_btn[b]);
        held[B_L2] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000;
        held[B_R2] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
        if (aiming) b_now |= held[B_B], held[B_B] = 0;   /* R + B: tactical reload, not the B key */
        int x =SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
        int y = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
        int dpad = held[B_UP] | held[B_DOWN] | held[B_LEFT] | held[B_RIGHT];
        if (free_now && !dpad && !walk && modern_stick(x, y)) {
            walk = held[B_UP] = 1;                     /* facing set: just walk */
        } else {
            held[B_LEFT] |= x < -16000, held[B_RIGHT] |= x > 16000;
            held[B_UP] |= y < -16000, held[B_DOWN] |= y > 16000;
        }
        for (int b = 0; b < B_N; b++)
            if (held[b] && g_map[b]) want[g_map[b]] = 1;
    }
    /* R + B: the reload starts at once if Jill holds her aim, else as soon as she is back to it
     * (after a shot), for up to RELOAD_WAIT_MS */
    static int b_was;
    static uint32_t reload_until;
    if (b_now && !b_was) reload_until = SDL_GetTicks() + RELOAD_WAIT_MS;
    b_was = b_now;
    if (reload_until) {
        int r = re3_tactical_reload();
        if (r >= 0 || !aiming || (int32_t)(SDL_GetTicks() - reload_until) > 0) {
            if (g_trace) fprintf(stderr, "[pad] R + B: %s\n", r > 0 ? "reloading" : "no reload");
            reload_until = 0;
        }
    }
    int touch = __atomic_load_n(&g_touch, __ATOMIC_RELAXED);
    for (int b = 0; b < B_N; b++)
        if ((touch >> b & 1) && g_map[b]) want[g_map[b]] = 1;
    for (int vk = 1; vk < 256; vk++) {
        if (want[vk] == g_down[vk]) continue;
        g_down[vk] = want[vk];
        hle_input_key(want[vk], (uint32_t)vk, scan_of_vk((uint8_t)vk));
        if (g_trace) fprintf(stderr, "[pad] vk %02X %s\n", vk, want[vk] ? "down" : "up");
    }
    re3_actions_poll();                                /* the tracker's tap-to-equip, between frames */
}

void re3_pad_init(void) {
    const char *m = getenv("RE3_PADMAP");
    if (m && *m) {
        char buf[256];
        snprintf(buf, sizeof buf, "%s", m);
        int b = 0;
        for (char *t = strtok(buf, ","); t && b < B_N; t = strtok(NULL, ","), b++) g_map[b] = (uint8_t)strtoul(t, NULL, 16);
    }
    g_trace = getenv("RE3_PADTRACE") != NULL;
    const char *c = getenv("RE3_CONTROLS");
    g_modern = c && !strcmp(c, "modern");
    fprintf(stderr, "[pad] controls %s\n", g_modern ? "modern" : "classic");
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "[pad] SDL: %s\n", SDL_GetError()); return; }
    open_pads();
    hle_screen_poll_hook = pad_poll;
    fprintf(stderr, "[pad] %d joystick(s)\n", SDL_NumJoysticks());
}
