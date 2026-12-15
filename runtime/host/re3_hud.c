/* re3_hud.c - what the bottom-screen tracker shows, read straight from the game's
 * memory.
 *
 * The lifted game keeps the GOG exe's memory layout (guest VA + g_mem_base), so the
 * addresses the companion's re3hud.exe reads from the PC game (re3-thor-companion,
 * docs/addresses.md) are the same here. The Java side (com.re3thor.hud.NativeState)
 * asks for a snapshot about 15 times a second and gets the same JSON line re3hud
 * sent, so the companion's GameState parser and map view are used unchanged.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <jni.h>
#include "win32hle.h"
#include "recomp_types.h"

#define A_GAME_STATE  0xA5C880u
#define A_MODE        0xA5CBF8u
#define A_POS_X       0xA5CC28u
#define A_POS_Y       0xA5CC2Cu
#define A_POS_Z       0xA5CC30u
#define A_FACING      0xA5CC62u
#define A_HP          0xA5CCC0u
#define A_PFLAGS      0xA5CCC6u   /* u32 player flags: 0x200 poison */
#define A_STAGE       0xA61FA6u
#define A_ROOM        0xA61FA8u
#define A_CAMERA      0xA61FAAu
#define A_SLOTS       0xA62164u
#define A_EQUIP       0xA6228Cu   /* u8 equipped slot, u8 equipped item id */
#define A_SLOT_COUNT  0xA6228Eu
#define A_ITEM_FLG7   0xA62038u
#define A_ITEM_FLG8   0xA62058u
#define ITEM_FLG_LEN  36

/* Script flag groups the rooms test before placing an item (see re3hud.c), and the door locks. */
static const struct { int group; uint32_t addr; int len; } k_groups[] = {
    { 0, 0xA5C880u, 32 }, { 3, 0xA61FD0u, 32 }, { 4, 0xA61FF0u, 8 }, { 7, 0xA62038u, 32 }, { 48, 0xA625DCu, 32 },
    /* door locks: bit n set once lock n is open (door function 0x45B430; lock numbers 0-63) */
    { 9, 0xA620FCu, 8 },
};

volatile int g_re3_booted;   /* re3_main.c: set once the exe is mapped */
volatile int g_re3_merce;    /* re3_main.c: the exe is RE3_MERCE.exe (The Mercenaries) */

/* RE3_MERCE.exe is its own build of the game: its data is laid out as ResidentEvil3.exe's
 * (the addresses here hold for both), its code is not. The game functions the tracker calls,
 * at their places in it (matched by their bytes, calls aside). */
static uint32_t fn(uint32_t va) {
    if (!g_re3_merce) return va;
    switch (va) {
    case 0x452620u: return 0x452690u;
    case 0x452310u: return 0x452380u;
    case 0x453820u: return 0x453890u;
    case 0x453640u: return 0x4536B0u;
    case 0x454A50u: return 0x454AC0u;
    case 0x464340u: return 0x464420u;   /* the guns' shared aim code (tactical reload) */
    case 0x4DEB60u: return 0x4DEC40u;   /* ammo for the gun in hand: look (0) or load (1) */
    }
    fprintf(stderr, "[hud] no Mercenaries address for %06X\n", va);
    return 0;
}

static void rd(uint32_t va, void *out, size_t n) {
    for (size_t i = 0; i < n; i++) ((uint8_t *)out)[i] = MEM8(va + (uint32_t)i);
}

static volatile int g_act_result;   /* the tracker's last action (below) */
static volatile int g_act_options;  /* for ACT_CHOOSE: the two results, first | second << 8 */

/* One JSON object in re3hud's format, or {"game":false} before the exe is mapped. */
static int snapshot(char *out, int cap) {
    if (!g_re3_booted) return snprintf(out, cap, "{\"game\":false}");
    int16_t hp, stage, room, camera, facing;
    int32_t x, y, z;
    uint32_t pflags;
    uint8_t mode, equip[2], slot_count, slots[40], gs[4], flags[ITEM_FLG_LEN], grp[32];
    rd(A_HP, &hp, 2), rd(A_STAGE, &stage, 2), rd(A_ROOM, &room, 2), rd(A_CAMERA, &camera, 2);
    rd(A_FACING, &facing, 2), rd(A_POS_X, &x, 4), rd(A_POS_Y, &y, 4), rd(A_POS_Z, &z, 4);
    rd(A_MODE, &mode, 1), rd(A_SLOT_COUNT, &slot_count, 1), rd(A_EQUIP, equip, 2), rd(A_PFLAGS, &pflags, 4);
    rd(A_GAME_STATE, gs, 4);
    int n = slot_count >= 8 && slot_count <= 10 ? slot_count : 8;
    rd(A_SLOTS, slots, (size_t)n * 4);
    /* the same rule as the game's item_aot_set handler (0x46B7A0) */
    rd(stage >= 2 && !(gs[0] & 0x80) ? A_ITEM_FLG8 : A_ITEM_FLG7, flags, ITEM_FLG_LEN);

    int len = snprintf(out, cap,
        "{\"stage\":%d,\"room\":%d,\"camera\":%d,\"mode\":%u,\"hp\":%d,"
        "\"pos\":[%d,%d,%d],\"facing\":%d,\"game_state\":\"%02x%02x%02x%02x\",\"equip\":[%u,%u],\"pflags\":%u,\"slots\":[",
        stage, room & 0xFF, camera, mode, hp, x, y, z, facing & 0xFFF, gs[0], gs[1], gs[2], gs[3],
        equip[0], equip[1], pflags);
    for (int i = 0; i < n && len < cap - 32; i++)
        len += snprintf(out + len, cap - len, "%s[%u,%u]", i ? "," : "", slots[i * 4], slots[i * 4 + 1]);
    len += snprintf(out + len, cap - len, "],\"item_flags\":\"");
    for (int i = 0; i < ITEM_FLG_LEN && len < cap - 8; i++) len += snprintf(out + len, cap - len, "%02x", flags[i]);
    len += snprintf(out + len, cap - len, "\",\"flags\":{");
    for (size_t g = 0; g < sizeof k_groups / sizeof k_groups[0] && len < cap - 80; g++) {
        rd(k_groups[g].addr, grp, (size_t)k_groups[g].len);
        len += snprintf(out + len, cap - len, "%s\"%d\":\"", g ? "," : "", k_groups[g].group);
        for (int i = 0; i < k_groups[g].len; i++) len += snprintf(out + len, cap - len, "%02x", grp[i]);
        len += snprintf(out + len, cap - len, "\"");
    }
    len += snprintf(out + len, cap - len, "}");
    /* demo: the system flag the attract demo sets after loading Pdemo0x.dat (0x451887;
     * room loading tests it at 0x42B0EF to replay the demo's input). pickups: item flags
     * set in both pickup sets; 0 at the start of a new game. */
    uint32_t sys = (uint32_t)gs[0] | (uint32_t)gs[1] << 8 | (uint32_t)gs[2] << 16 | (uint32_t)gs[3] << 24;
    int pickups = 0;
    for (uint32_t a = A_ITEM_FLG7; a < A_ITEM_FLG8 + ITEM_FLG_LEN; a++) pickups += __builtin_popcount(MEM8(a));
    len += snprintf(out + len, cap - len, ",\"demo\":%s,\"pickups\":%d,\"act\":[%d,%d,%d,%d]}",
                    sys & 0x10000000u ? "true" : "false", pickups, g_act_result >> 4, g_act_result & 15,
                    g_act_options & 0xFF, (g_act_options >> 8) & 0xFF);
    return len;
}

JNIEXPORT jstring JNICALL Java_com_re3thor_hud_NativeState_snapshot(JNIEnv *env, jclass cls) {
    (void)cls;
    char line[2048];
    int n = snapshot(line, sizeof line);
    if (n <= 0 || n >= (int)sizeof line) snprintf(line, sizeof line, "{\"game\":false}");
    return (*env)->NewStringUTF(env, line);
}

/* The status screen's heartbeat, as the game draws it (0x4DE470): for each condition
 * (fine, caution, caution low, danger, poison, virus) a colour <r g b, fade r g b> at
 * 0x530D6C and a 74-column waveform <u8 y, u8 height> through pointers at 0x530D90.
 * Read from the running game, so the app carries none of the game's data:
 * 6 x 6 colour bytes, then 6 x 148 waveform bytes; null before boot. */
#define A_ECG_COLOURS 0x530D6Cu
#define A_ECG_WAVES   0x530D90u
#define ECG_COLUMNS   74
JNIEXPORT jbyteArray JNICALL Java_com_re3thor_hud_NativeState_heartbeat(JNIEnv *env, jclass cls) {
    (void)cls;
    if (!g_re3_booted) return NULL;
    jbyte b[6 * 6 + 6 * ECG_COLUMNS * 2];
    for (int i = 0; i < 36; i++) b[i] = (jbyte)MEM8(A_ECG_COLOURS + i);
    for (int s = 0; s < 6; s++) {
        uint32_t w = MEM32(A_ECG_WAVES + 4 * s);
        if (w < 0x400000u || w >= 0x667000u) return NULL;
        for (int i = 0; i < ECG_COLUMNS * 2; i++) b[36 + s * ECG_COLUMNS * 2 + i] = (jbyte)MEM8(w + i);
    }
    jbyteArray a = (*env)->NewByteArray(env, (jsize)sizeof b);
    if (a) (*env)->SetByteArrayRegion(env, a, 0, (jsize)sizeof b, b);
    return a;
}

/* ---- actions from the tracker ----
 * A tap on a slot of the Items page. The tracker's thread only queues the request; the game
 * thread carries it out between frames (re3_actions_poll, from the controller poll in the
 * message pump, under the machine lock). Only while Jill is under control and not aiming
 * (routine 1, 0: standing and moving); anything else is refused ("Not now").
 *
 * A weapon is equipped the way the room script's equip command does it (0x46BCD0): the
 * weapon byte in Jill's work (0xA5CC3A, low byte), the inventory's equipped slot and item
 * (+0x128/+0x129 of the block 0xA623E4 points to, 0xA62164), then 0x452620 and 0x452310 on
 * Jill's work (the second loads the weapon's model), then 0xA4CFC9 = 1.
 *
 * A healing item is used the way the item menu applies it (0x4DA600, its states after the
 * item's case in the jump table at 0x4DA9C4): cure poison (flag 0x200 at 0xA5CCC6) if the
 * item does, HP (0xA5CCC0) plus the item's amount up to the maximum (0xA5CCC2), the same
 * amount added to the healing total at 0xA625FC, then the slot emptied, or for 0x2A its
 * count less one. An item that would do nothing (full health and nothing to cure) is
 * refused ("No need"), so a stray tap wastes nothing.
 *
 * Two slots are combined (an item dragged onto another) the way the item menu's Combine does
 * it, without the menu's pictures, sounds and messages: the pair is looked up in the game's
 * combine table (0x52AF00, read by 0x4DCB50), the menu's first step (0x4DAD10) decides what
 * moves and how much, its second (0x4DB760) writes the slots. See combine_now. */
#define A_PLAYER      0xA5CBF4u
#define A_PL_WEAPON   0xA5CC3Au
#define A_HP_MAX      0xA5CCC2u
#define A_HEALED      0xA625FCu
#define A_INV_PTR     0xA623E4u
#define A_COMBINE     0x52AF00u   /* 8 bytes an entry: type, a, b, result, amount; a = 0xFF ends it */
#define A_ITEM_INFO   0x52AC50u   /* 4 bytes an item: kind, stack limit, -, slot flags */
#define A_UNLOCKS     0xA61F60u   /* bit array, most significant bit first (0x426AB0) */
enum { ACT_NONE, ACT_DONE, ACT_BAD, ACT_BUSY, ACT_NONEED, ACT_FULL, ACT_MENU, ACT_LOADED, ACT_NOMIX, ACT_CHOOSE, ACT_MINES };

static volatile int g_act_req = -1;     /* seq << 16 | second slot (0xFF: none) << 8 | choice << 4 | slot, or -1 */
static volatile int g_act_seq;

/* What a healing item does, from the menu's cases: heal = max HP >> shift (-1: nothing,
 * -2: can't be used alone), cure = clears poison. 0x20-0x2A. */
static const struct { int8_t shift; uint8_t cure; } k_heal[11] = {
    { 0, 0 },  /* 0x20 first aid spray */
    { 2, 0 },  /* 0x21 green herb */
    { -1, 1 }, /* 0x22 blue herb */
    { -2, 0 }, /* 0x23 red herb: only mixed */
    { 1, 0 },  /* 0x24 */
    { 2, 1 },  /* 0x25 */
    { 0, 0 },  /* 0x26 */
    { 0, 0 },  /* 0x27 */
    { 1, 1 },  /* 0x28 */
    { 0, 1 },  /* 0x29 */
    { 0, 0 },  /* 0x2A: several uses (count) */
};

static int heal_now(uint32_t inv, int slot, uint8_t item) {
    uint32_t at = inv + 4u * (uint32_t)slot;
    int k = item - 0x20, hp = (int16_t)MEM16(A_HP), max = (int16_t)MEM16(A_HP_MAX);
    if (k_heal[k].shift == -2) return ACT_BAD;
    if (item == 0x2A && MEM8(at + 1) == 0) return ACT_BAD;
    int amount = k_heal[k].shift < 0 ? 0 : (max >> k_heal[k].shift) & 0xFF;   /* a byte, as the menu keeps it */
    int poisoned = (MEM16(A_PFLAGS) & 0x200) != 0;
    if (!(amount && hp < max) && !(k_heal[k].cure && poisoned)) return ACT_NONEED;
    fprintf(stderr, "[act] use slot %d item %02X: hp %d/%d +%d%s\n", slot, item, hp, max, amount,
            k_heal[k].cure && poisoned ? ", poison cured" : "");
    if (k_heal[k].cure) MEM16(A_PFLAGS) &= 0xFDFFu;
    int now = hp + amount;
    MEM16(A_HP) = (uint16_t)(now > max ? max : now);
    MEM32(A_HEALED) += (uint32_t)amount;
    if (item == 0x2A) MEM8(at + 1) -= 1;
    else MEM32(at) = 0;
    return ACT_DONE;
}

static int slot_count(void) {
    int n = MEM8(A_SLOT_COUNT);
    return n < 8 || n > 10 ? 8 : n;
}

/* The game is somewhere its status screen couldn't open now: the conditions the status key
 * is checked against (0x42BCC6), or the status screen, map or item box already open
 * (0x01000000 in the game state, set at 0x42BD50; the map sets it too). Jill's routine stays
 * 01 00 behind those screens, so they need their own test. */
static int game_paused(void) {
    uint32_t gs = MEM32(A_GAME_STATE);
    return (gs & 0x01000000u)                  /* status screen, map, item box */
        || (gs & 0x00000400u)                  /* the status key is ignored (events) */
        || (MEM8(0xA57468u) & 0x80)            /* likewise */
        || (MEM32(0xA61F5Cu) & 0x10000000u)    /* likewise */
        || MEM8(0xA628C4u)                     /* a screen fade under way (0x424F40) */
        || MEM8(0xA587A0u) || MEM8(0xA587A1u); /* a sub-screen asked for, opening next frame */
}

/* Jill under control and not aiming, no menu or event; else the action is refused ("Not now"). */
static int jill_free(const char *what, int slot) {
    uint8_t r0 = MEM8(A_PLAYER + 4), r1 = MEM8(A_PLAYER + 5), r2 = MEM8(A_PLAYER + 6);
    int paused = game_paused();
    if (r0 == 1 && r1 == 0 && !paused) return 1;
    fprintf(stderr, "[act] %s slot %d refused: routine %02X %02X %02X, state %08X%s\n",
            what, slot, r0, r1, r2, MEM32(A_GAME_STATE), paused ? " (menu or event)" : "");
    return 0;
}

/* For CONTROLS MODERN (re3_pad.c): Jill on her feet and moving under control, no menu or event.
 * Seen in play on the Thor (pad trace): 01 00 standing, 01 01 walking, 01 03 stepping back,
 * 01 04 turning, 01 05 aiming; the standing routine (0x460300) sets 01 02 from the run key.
 * 01 00 to 01 04 are hers to move; aiming and the rest keep tank controls. Each poll; the
 * routine bytes go to *routine for the pad's trace. */
int re3_jill_free(int *routine) {
    if (!g_re3_booted) return 0;
    uint8_t r0 = MEM8(A_PLAYER + 4), r1 = MEM8(A_PLAYER + 5), r2 = MEM8(A_PLAYER + 6);
    if (routine) *routine = r0 << 16 | r1 << 8 | r2;
    return r0 == 1 && r1 <= 0x04 && !game_paused();
}

/* The equip recipe above: the weapon in Jill's hands becomes the item in the slot. */
static void equip(uint32_t inv, int slot, uint8_t item) {
    MEM16(A_PL_WEAPON) = (uint16_t)((MEM16(A_PL_WEAPON) & 0xFF00u) | item);
    MEM8(inv + 0x128) = (uint8_t)slot;
    MEM8(inv + 0x129) = item;
    uint32_t pl = A_PLAYER;
    hle_call_guest(fn(0x452620u), 1, &pl);
    hle_call_guest(fn(0x452310u), 1, &pl);
    MEM8(0xA4CFC9u) = 1;
}

static int use_now(int slot) {
    uint32_t inv = MEM32(A_INV_PTR);
    int n = slot_count();
    if (inv != A_SLOTS || slot < 0 || slot >= n) return ACT_BAD;
    uint8_t item = MEM8(inv + 4u * (uint32_t)slot);
    int weapon = item >= 0x01 && item <= 0x14, heal = item >= 0x20 && item <= 0x2A;
    if (!weapon && !heal) return ACT_BAD;
    if (weapon && MEM8(inv + 0x128) == slot && MEM8(inv + 0x129) == item) return ACT_DONE;
    if (!jill_free("use", slot)) return ACT_BUSY;
    if (heal) return heal_now(inv, slot, item);
    fprintf(stderr, "[act] equip slot %d item %02X\n", slot, item);
    equip(inv, slot, item);
    return ACT_DONE;
}

/* ---- combining ----
 * Slots are 4 bytes: item, count, a flags word (low byte from the item's info, & 3 == 3 for
 * a weapon with unlimited ammo; high byte kept). Table types, as 0x4DAD10 runs them, with A
 * the slot holding the entry's first item (the weapon; for a pair of the same item, the slot
 * dropped on) and B the other:
 *   0  reload / merge a stack: B's count into A up to A's stack limit ("Full" when none fits)
 *   1  mix (herbs, gunpowder, parts): B emptied, A becomes the result with the entry's count
 *   3  load the other kind of rounds (normal / enhanced): only into an empty weapon ("Still
 *      loaded"), which becomes the entry's result, B's count added as in 0
 *   4  grenade launcher rounds: an empty launcher takes B; a loaded one swaps, its rounds
 *      going back to B as the entry's amount item
 *   2  gunpowder with the reloading tool, 5  gunpowder with grenade rounds: see mix_powder
 *   6  0x6E on a weapon: not handled: "Use menu"
 *   0 with the mine thrower (0x0C) first: as 0x4DAA70 does it, only into an empty thrower
 *      ("Still loaded") and with none of its mines out in the room ("Mines out"); the mines'
 *      work is cleared (0x453640) and their models made again (0x454A50), then as 0
 * The menu's second step (0x4DB760, its cases by 0x64 below as K_*) writes the slots; when the
 * weapon in hand changes kind, it is equipped again as the status screen does on closing. */
enum { K_MIX, K_ALL, K_PART, K_SWAP = 5, K_UNLOAD = 7 };

static uint32_t combine_entry(uint8_t x, uint8_t y) {
    for (uint32_t e = A_COMBINE; e < A_COMBINE + 8u * 256 && MEM8(e + 1) != 0xFF; e += 8)
        if ((MEM8(e + 1) == x && MEM8(e + 2) == y) || (MEM8(e + 1) == y && MEM8(e + 2) == x)) return e;
    return 0;
}

static uint16_t info_flags(uint8_t item) { return MEM8(A_ITEM_INFO + 4u * item + 3); }

/* The rounds an emptied weapon gives back (0x4DBC0B's table): normal or enhanced. */
static uint8_t unload_rounds(uint8_t weapon, uint8_t keep) {
    switch (weapon) {
    case 0x02: case 0x03: return 0x15;
    case 0x04: return 0x17;
    case 0x11: case 0x12: return 0x1E;
    case 0x13: return 0x1F;
    default: return keep;
    }
}

/* ---- gunpowder ----
 * Making rounds (0x4DAA70, 0x4DAF1C, 0x4DADFD; slots written as 0x4DB760's cases 3 and 4):
 * the yield is the entry's amount plus a bonus that grows with the batches of that kind of
 * rounds made so far (u16 counters at inventory +0x12C: handgun, shotgun, magnum, grenade;
 * kinds from 0x530D08), from the table 0x52B330 (5 steps of {up to this many made, tenths
 * extra} a kind; grenade rounds from gunpowder, type 5, use 0x52B36C and the grenade count);
 * enhanced rounds get a smaller bonus; doubled when the game-state bit 0x17 is set; counter
 * plus one.
 *   2  the reloading tool loses one use (emptied at 1); the gunpowder becomes the rounds. Once
 *      more than 6 handgun or shotgun batches are made the menu asks normal or enhanced: the
 *      enhanced entry is the next one (0x4DB720). The tracker asks too (ACT_CHOOSE, the two
 *      results in g_act_options; the answer comes back as choice 1 normal, 2 enhanced).
 *   5  grenade rounds and gunpowder make flame, acid or freeze rounds: 6 grenade rounds are
 *      used; with 6 or fewer, all of them, and the yield scaled by count / 6.
 * The slots follow the menu's order, the dragged slot as its first choice and the slot dropped
 * on as the second. */
#define A_MIX_KINDS   0x530D08u   /* pairs: rounds item, kind; 0xFF ends */
#define A_MIX_BONUS   0x52B330u
#define A_MIX_BONUS5  0x52B36Cu
#define INV_MADE      0x12Cu

static unsigned mix_bonus(uint32_t table, unsigned made) {
    unsigned i = 0;
    while (i < 4 && MEM8(table + 4 * i) < made) i++;
    return MEM8(table + 4 * i + 1);
}

static int mix_kind(uint8_t rounds) {
    uint32_t e = A_MIX_KINDS;
    for (int k = 0; k < 32 && MEM8(e) != 0xFF; k++, e += 2)
        if (MEM8(e) == rounds) return MEM8(e + 1);
    return -1;
}

static int mix_powder(uint32_t inv, int src, int dst, uint32_t e, int choice) {
    uint8_t type = MEM8(e), first = MEM8(e + 1);
    int kind = type == 2 ? mix_kind(MEM8(e + 3)) : 3;
    if (kind < 0 || kind > 3) return ACT_MENU;
    uint32_t made = inv + INV_MADE + 2u * (uint32_t)kind;
    if (type == 2 && kind <= 1 && MEM16(made) > 6) {           /* normal or enhanced? */
        uint32_t e2 = e + 8;
        if (MEM8(e2) == 2 && MEM8(e2 + 1) == first && MEM8(e2 + 2) == MEM8(e + 2)) {
            if (choice == 0) { g_act_options = MEM8(e + 3) | MEM8(e2 + 3) << 8; return ACT_CHOOSE; }
            if (choice == 2) e = e2;
        }
    }
    if (!jill_free("mix", dst)) return ACT_BUSY;
    uint8_t res = MEM8(e + 3), base = MEM8(e + 4);
    unsigned amount, pct;
    if (type == 2) {
        pct = mix_bonus(A_MIX_BONUS + 20u * (uint32_t)kind, MEM16(made));
        if (res == 0x1E || res == 0x1F) pct = pct == 5 ? 3 : pct == 7 ? 5 : pct == 0 || pct == 3 ? 1 : pct;
        amount = (base + base * pct / 10 + (base * pct % 10 >= 5)) & 0xFF;
    } else {
        pct = mix_bonus(A_MIX_BONUS5, MEM16(made));
        amount = (base + base * pct / 10) & 0xFF;
    }
    if (MEM32(A_GAME_STATE) & (0x80000000u >> 0x17)) amount = (amount * 2) & 0xFF;
    MEM16(made) += 1;
    /* which slot becomes the rounds (A) and which gives (B), and how (4DAD46/4DAE96/4DB023) */
    uint32_t S = inv + 4u * src, D = inv + 4u * dst, A, B;
    int all;                                                   /* B emptied, else it gives some */
    if (type == 2) {                                           /* B is the tool */
        if (MEM8(S) == first) { A = D; B = S; all = MEM8(S + 1) == 1; }
        else if (MEM8(D + 1) == 1) { A = D; B = S; all = 1; }  /* the last use: rounds in its slot */
        else { A = S; B = D; all = 0; }
    } else {                                                   /* first is the grenade rounds */
        uint32_t R = MEM8(S) == first ? S : D;
        int n = MEM8(R + 1);
        all = n <= 6;
        if (all) amount = (amount * (unsigned)n / 6) & 0xFF;
        if (R == S || all) { A = D; B = S; } else { A = S; B = D; }
    }
    uint8_t was_a = MEM8(A), was_b = MEM8(B), was_bn = MEM8(B + 1);
    uint16_t unlimited = (MEM8(A + 2) & 3) == 3 ? 3 : 0;
    if (all) MEM32(B) = 0;
    else if ((MEM8(B + 2) & 3) != 3) MEM8(B + 1) = (uint8_t)(MEM8(B + 1) - (type == 2 ? 1 : 6));
    MEM8(A) = res;
    MEM8(A + 1) = (uint8_t)amount;
    MEM16(A + 2) = (uint16_t)(info_flags(res) | unlimited);
    fprintf(stderr, "[act] mix slots %d+%d (type %d, kind %d, made %d, +%u0%%): %02X + %02X x%d -> %02X x%u, %02X x%d\n",
            (int)((A - inv) / 4), (int)((B - inv) / 4), type, kind, MEM16(made), pct, was_a, was_b, was_bn,
            res, amount, MEM8(B), MEM8(B + 1));
    return ACT_DONE;
}

/* ---- rearranging ----
 * The game itself never reorders the slots, but nothing ties an item to its slot other than
 * the equipped slot number (+0x128), which follows the weapon here. The status screen's
 * pictures are reloaded through the flag set after every action (re3_actions_poll). */
static void follow_equip(uint32_t inv, const int *to, int n) {
    uint8_t eq = MEM8(inv + 0x128);
    if (eq < n) MEM8(inv + 0x128) = (uint8_t)to[eq];
}

static int swap_slots(uint32_t inv, int a, int b) {
    if (!jill_free("move", b)) return ACT_BUSY;
    int n = slot_count(), to[10];
    for (int i = 0; i < n; i++) to[i] = i;
    to[a] = b, to[b] = a;
    uint32_t t = MEM32(inv + 4u * a);
    MEM32(inv + 4u * a) = MEM32(inv + 4u * b);
    MEM32(inv + 4u * b) = t;
    follow_equip(inv, to, n);
    fprintf(stderr, "[act] move slot %d <-> %d\n", a, b);
    return ACT_DONE;
}

/* Sort order: weapons, their ammo, healing items, gunpowder and the reloading tool, then
 * everything else (keys, files...); by item number inside each group; empty slots last. */
static int sort_group(uint8_t item) {
    if (item >= 0x01 && item <= 0x14) return 0;
    if (item >= 0x15 && item <= 0x1F) return 1;
    if (item >= 0x20 && item <= 0x2A) return 2;
    if ((item >= 0x61 && item <= 0x6D) || item == 0x82) return 3;
    return 4;
}

static int sort_now(void) {
    uint32_t inv = MEM32(A_INV_PTR);
    if (inv != A_SLOTS) return ACT_BAD;
    if (!jill_free("sort", 0)) return ACT_BUSY;
    int n = slot_count(), order[10], to[10];
    uint32_t was[10];
    for (int i = 0; i < n; i++) order[i] = i, was[i] = MEM32(inv + 4u * i);
    for (int i = 1; i < n; i++)                        /* insertion sort: stable */
        for (int j = i; j > 0; j--) {
            uint8_t x = (uint8_t)was[order[j - 1]], y = (uint8_t)was[order[j]];
            int kx = x ? sort_group(x) << 8 | x : 0x10000, ky = y ? sort_group(y) << 8 | y : 0x10000;
            if (kx <= ky) break;
            int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    int moved = 0;
    for (int i = 0; i < n; i++) {
        to[order[i]] = i;
        moved |= order[i] != i;
        MEM32(inv + 4u * i) = was[order[i]];
    }
    if (!moved) return ACT_NONEED;
    follow_equip(inv, to, n);
    fprintf(stderr, "[act] sort\n");
    return ACT_DONE;
}

static int combine_now(int src, int dst, int choice) {
    uint32_t inv = MEM32(A_INV_PTR);
    int n = slot_count();
    if (inv != A_SLOTS || src < 0 || src >= n || dst < 0 || dst >= n || src == dst) return ACT_BAD;
    uint8_t is = MEM8(inv + 4u * src), id = MEM8(inv + 4u * dst);
    if (!is) return ACT_BAD;
    uint32_t e = id ? combine_entry(is, id) : 0;
    if (!e) return swap_slots(inv, src, dst);       /* onto an empty slot or no recipe: rearrange */
    uint8_t type = MEM8(e), first = MEM8(e + 1), res = MEM8(e + 3), extra = MEM8(e + 4);
    if (type >= 6) return ACT_MENU;
    if (type == 2 || type == 5) return mix_powder(inv, src, dst, e, choice);
    if (!jill_free("combine", dst)) return ACT_BUSY;
    int ai = id == first ? dst : src, bi = ai == dst ? src : dst;
    uint32_t A = inv + 4u * ai, B = inv + 4u * bi;
    if (type == 0 && first == 0x0C) {                  /* the mine thrower */
        if (MEM8(A + 1) > 0) return ACT_LOADED;
        if (hle_call_guest(fn(0x453820u), 0, NULL) != 0) return ACT_MINES;
        uint32_t pl = A_PLAYER;
        hle_call_guest(fn(0x453640u), 1, &pl);
        hle_call_guest(fn(0x454A50u), 0, NULL);
    }
    uint16_t unlimited = (MEM8(A + 2) & 3) == 3 ? 3 : 0;
    uint8_t before = MEM8(A), was_a = MEM8(A + 1), item_b = MEM8(B), was_b = MEM8(B + 1);
    int kind = -1;
    unsigned amount = 0;
    /* first step: what moves */
    switch (type) {
    case 3:
        if (unlimited && MEM8(A + 1) > 0) { amount = MEM8(B + 1); kind = K_UNLOAD; break; }
        if (MEM8(A + 1) > 0) return ACT_LOADED;
        /* fall through: an empty weapon loads as in 0 */
    case 0: {
        if (type == 0 && unlimited) MEM8(A + 1) = 0;
        unsigned limit = MEM8(A_ITEM_INFO + 4u * MEM8(A) + 1), have = MEM8(A + 1);
        if (limit <= have) return ACT_FULL;
        unsigned room = limit - have;
        if (room >= MEM8(B + 1)) { amount = MEM8(B + 1); MEM32(B) = 0; kind = K_ALL; }
        else {
            amount = room;
            if ((MEM8(B + 2) & 3) != 3) MEM8(B + 1) -= (uint8_t)room;
            kind = K_PART;
        }
        break;
    }
    case 1:
        MEM32(B) = 0;
        kind = K_MIX;
        break;
    case 4:
        amount = MEM8(B + 1);
        if (MEM8(A + 1) == 0) { MEM32(B) = 0; kind = K_ALL; }
        else kind = K_SWAP;
        break;
    }
    /* second step: the slots */
    switch (kind) {
    case K_MIX:
        MEM8(A) = res;
        MEM8(A + 1) = extra;
        MEM16(A + 2) = info_flags(res);
        if ((MEM32(A_UNLOCKS) & (0x80000000u >> 9)) && (res == 0x0D || res == 0x10)) MEM8(A + 2) |= 3;
        break;
    case K_ALL: case K_PART:
        if (type == 3 || type == 4) {
            MEM8(A) = res;
            MEM16(A + 2) = (uint16_t)(info_flags(res) | MEM8(A + 3) << 8);
        }
        MEM8(A + 1) = (uint8_t)(MEM8(A + 1) + amount);
        break;
    case K_SWAP: case K_UNLOAD:
        MEM8(B) = kind == K_SWAP ? extra : unload_rounds(MEM8(A), MEM8(B));
        MEM16(B + 2) = (uint16_t)(info_flags(MEM8(B)) | MEM8(B + 3) << 8);
        MEM8(B + 1) = MEM8(A + 1);
        MEM8(A) = res;
        MEM16(A + 2) = (uint16_t)(info_flags(res) | MEM8(A + 3) << 8);
        MEM8(A + 1) = (uint8_t)amount;
        break;
    }
    MEM16(A + 2) |= unlimited;
    fprintf(stderr, "[act] combine slots %d+%d (type %d): %02X x%d + %02X x%d -> slot %d %02X x%d, slot %d %02X x%d\n",
            ai, bi, type, before, was_a, item_b, was_b,
            ai, MEM8(A), MEM8(A + 1), bi, MEM8(B), MEM8(B + 1));
    if (MEM8(inv + 0x128) == ai && MEM8(A) != before) equip(inv, ai, MEM8(A));   /* new kind in hand */
    return ACT_DONE;
}

/* ---- tactical reload (re3_pad.c: R + B while aiming) ----
 * The game's own reload, started early. While Jill aims, the guns' shared aim code (0x464340,
 * picked per weapon from 0x52A35C, its steps from 0x52A508) waits in step 1; firing an empty
 * gun there asks 0x4DEB60(0) whether ammo for it is in the inventory and, if so, goes to step 4
 * (0x4647EA: the word +6 = 4, step 4 at its start): 0x464AA0 plays the reload animation
 * (0x70007) and, on its frame for it, calls 0x4DEB60(1), which fills the gun from the first
 * matching stack, as many as it has room for (its limit, item info byte 1, less what it holds),
 * and takes them off the stack (0x4DEA10); then back to step 1. Here the same is done with
 * rounds still in the gun: when it isn't full and isn't unlimited (flag bits 3), the weapon
 * uses the shared aim code, and 0x4DEB60(0) finds ammo.
 * In RE3_MERCE.exe both functions are 0xE0 further on (fn()); the table and the data are the same.
 * Returns 1 when the reload has started, 0 when there is none to do, -1 when not now (Jill not
 * in step 1 of aiming: firing, raising or lowering the gun; or a menu or event). */
#define NO_RELOAD(...) do { fprintf(stderr, "[act] no tactical reload: " __VA_ARGS__); return 0; } while (0)
int re3_tactical_reload(void) {
    if (!g_re3_booted || game_paused() || MEM8(A_PLAYER + 4) != 1 || MEM8(A_PLAYER + 5) != 5)
        NO_RELOAD("not aiming (routine %02X %02X, paused %d)\n", MEM8(A_PLAYER + 4), MEM8(A_PLAYER + 5), game_paused());
    if (MEM8(A_PLAYER + 6) != 1) {
        if (MEM8(A_PLAYER + 6) <= 3) return -1;
        NO_RELOAD("aim step %u\n", MEM8(A_PLAYER + 6));
    }
    uint32_t inv = MEM32(A_INV_PTR);
    int n = slot_count(), eq = MEM8(inv + 0x128);
    if (inv != A_SLOTS || eq >= n) NO_RELOAD("inventory %08X, slot %d of %d\n", inv, eq, n);
    uint32_t A = inv + 4u * (uint32_t)eq;
    uint8_t weapon = MEM8(A), had = MEM8(A + 1);
    if (!weapon || weapon >= 0x20 || weapon != MEM8(A_PLAYER + 0x46) || (MEM8(A + 2) & 3) == 3)
        NO_RELOAD("weapon %02X in slot %d, %02X in hand, flags %02X\n", weapon, eq, MEM8(A_PLAYER + 0x46), MEM8(A + 2));
    if (MEM32(0x52A35Cu + 4u * weapon) != fn(0x464340u))
        NO_RELOAD("weapon %02X aims with %08X, not the shared code\n", weapon, MEM32(0x52A35Cu + 4u * weapon));
    if (had >= MEM8(A_ITEM_INFO + 4u * weapon + 1))
        NO_RELOAD("weapon %02X full (%u of %u)\n", weapon, had, MEM8(A_ITEM_INFO + 4u * weapon + 1));
    uint32_t check = 0;
    uint32_t got = hle_call_guest(fn(0x4DEB60u), 1, &check);
    if ((got & 0xFF) != 0) NO_RELOAD("no ammo for weapon %02X (check %08X)\n", weapon, got);
    MEM16(A_PLAYER + 6) = 4;
    fprintf(stderr, "[act] tactical reload: %02X holding %u, the game's reload (aim step 4)\n", weapon, had);
    return 1;
}

/* ---- item names ----
 * As the status screen finds one (0x42F290): an item that turns into another once a flag is
 * set (its info byte 2, a bit of 0xA62078) is named as that one (byte - 0x55); the name is at
 * 0x51AF10 plus the item's offset (u16 table 0x51B7EC), in the game's text code, ended by a
 * byte from 0xF0. 0xEA and a byte is a ligature (the "S." of S.T.A.R.S.). */
static int item_name(int item, char *out, int cap) {
    if (!g_re3_booted || item <= 0 || item >= 0x90) return 0;
    uint8_t bl = MEM8(0x52AC52u + 4u * (uint32_t)item);
    if (bl && (MEM8(0xA62078u + (bl >> 3)) & (0x80 >> (bl & 7)))) item = bl - 0x55;
    if (item <= 0 || item >= 0x90) return 0;
    uint32_t p = 0x51AF10u + MEM16(0x51B7ECu + 2u * (uint32_t)item);
    int n = 0;
    for (int k = 0; k < 48 && n < cap - 3; k++) {
        uint8_t c = MEM8(p + (uint32_t)k);
        if (c >= 0xF0) break;
        if (c == 0xEA) {
            uint8_t g = MEM8(p + (uint32_t)++k);
            if (g >= 0x24 && g <= 0x27) out[n++] = "STAR"[g - 0x24], out[n++] = '.';
            continue;
        }
        char ch = c == 0x00 ? ' ' : c == 0x01 ? '.' : c == 0x3A ? '\'' : c == 0x09 || c == 0x0A ? '"'
                : c >= 0x0C && c <= 0x15 ? (char)('0' + c - 0x0C)
                : c >= 0x1D && c <= 0x36 ? (char)('A' + c - 0x1D)
                : c >= 0x3D && c <= 0x56 ? (char)('a' + c - 0x3D) : 0;
        if (ch) out[n++] = ch;
    }
    out[n] = 0;
    return n;
}

/* The game's name for an item, or null. */
JNIEXPORT jstring JNICALL Java_com_re3thor_hud_NativeState_itemName(JNIEnv *env, jclass cls, jint item) {
    (void)cls;
    char name[64];
    return item_name(item, name, sizeof name) ? (*env)->NewStringUTF(env, name) : NULL;
}

/* For tests: RE3_GIVE in re3.env, a comma list of item:count (hex item, decimal count; e.g.
 * 03:5,15:60 is a Hand Gun holding 5 and 60 H. Gun Bullets), put into empty slots once a run,
 * the first time Jill stands under control with no menu or event. */
static void give_test_items(void) {
    static int done;
    const char *s;
    if (done || !g_re3_booted || MEM8(A_PLAYER + 4) != 1 || MEM8(A_PLAYER + 5) != 0 || game_paused()) return;
    done = 1;
    if (!(s = getenv("RE3_GIVE")) || !*s || MEM32(A_INV_PTR) != A_SLOTS) return;
    int n = slot_count(), j = 0;
    for (const char *p = s; *p && j < n; ) {
        char *end;
        unsigned item = (unsigned)strtoul(p, &end, 16), count = 1;
        if (*end == ':') count = (unsigned)strtoul(end + 1, &end, 10);
        while (j < n && MEM8(A_SLOTS + 4u * (uint32_t)j)) j++;
        if (item > 0 && item < 0x90 && j < n) {
            uint32_t a = A_SLOTS + 4u * (uint32_t)j;
            MEM8(a) = (uint8_t)item;
            MEM8(a + 1) = (uint8_t)(count > 255 ? 255 : count);
            MEM16(a + 2) = info_flags((uint8_t)item);
            fprintf(stderr, "[act] give slot %d: %02X x%u\n", j, item, count);
        }
        p = *end == ',' ? end + 1 : end;
        if (end == p && *p) break;
    }
    MEM32(0xA35EF4u) |= 0x40000000u;
}

/* Called once a frame on the game thread (re3_pad.c's poll). */
void re3_actions_poll(void) {
    give_test_items();
    int req = g_act_req;
    if (req < 0 || !g_re3_booted) return;
    g_act_req = -1;
    int a = req & 0x0F, choice = (req >> 4) & 0x0F, b = (req >> 8) & 0xFF;
    g_act_options = 0;
    int r = b == 0xFF ? use_now(a) : b == 0xFE ? sort_now() : combine_now(a, b, choice);
    /* the status screen keeps each slot's picture, and the EQUIP box's, in VRAM: this flag in
     * its work (0xA35EE0 + 0x14, set by the game too when slots shift, 0x4DEB46) has it load
     * them all again the next time it opens (0x45DD8B) */
    if (r == ACT_DONE) MEM32(0xA35EF4u) |= 0x40000000u;
    g_act_result = (req >> 16) << 4 | r;
}

/* Queue "use what is in this slot" (equip a weapon, use a healing item); returns the
 * request's number, which the snapshot's "act" reports back with the outcome. */
JNIEXPORT jint JNICALL Java_com_re3thor_hud_NativeState_use(JNIEnv *env, jclass cls, jint slot) {
    (void)env, (void)cls;
    int seq = (g_act_seq + 1) & 0x7FFF;
    g_act_seq = seq;
    g_act_req = seq << 16 | 0xFF00 | (slot & 0xFF);
    return seq;
}

/* Queue "sort the slots" (sort_now). */
JNIEXPORT jint JNICALL Java_com_re3thor_hud_NativeState_sort(JNIEnv *env, jclass cls) {
    (void)env, (void)cls;
    int seq = (g_act_seq + 1) & 0x7FFF;
    g_act_seq = seq;
    g_act_req = seq << 16 | 0xFE00;
    return seq;
}

/* Queue "combine the item in slot src with the one in slot dst" (dragged from src onto dst);
 * choice answers an ACT_CHOOSE: 0 not yet asked, 1 the first result, 2 the second. */
JNIEXPORT jint JNICALL Java_com_re3thor_hud_NativeState_combine(JNIEnv *env, jclass cls, jint src, jint dst, jint choice) {
    (void)env, (void)cls;
    int seq = (g_act_seq + 1) & 0x7FFF;
    g_act_seq = seq;
    g_act_req = seq << 16 | (dst & 0xFF) << 8 | (choice & 0x0F) << 4 | (src & 0x0F);
    return seq;
}
