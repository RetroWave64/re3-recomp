/* re3_movie.c - the movies (zmovie/*.dat, MPEG-1 system streams) on pl_mpeg.
 *
 * The game plays them through DirectShow's multimedia streams (amstream.dll,
 * CLSID_AMMultiMediaStream), which this host has no Windows to borrow, so the
 * objects it uses are answered here (ResidentEvil3.exe 0x411DB0, 0x411BA0,
 * 0x411B30, 0x412010):
 *
 *   IAMMultiMediaStream  Initialize, AddMediaStream (video; audio with the default
 *                        renderer), OpenFile, GetFilterGraph, GetMediaStream,
 *                        SetState, GetTime, Seek
 *   filter graph         QueryInterface(IBasicAudio) -> put_Volume
 *   IDirectDrawMediaStream  GetFormat (the movie's size), CreateSample(surface, rect)
 *   IDirectDrawStreamSample Update: waits until the next frame is due (the stream
 *                        clock runs from SetState(RUN)), decodes it into the
 *                        game's system-memory surface; the game then blits it to
 *                        its texture.
 *
 * The sound is decoded a little ahead of the clock and pushed to the runtime's
 * mixer (hle_audio_stream_*, the same path pcrecomp's Bink player uses).
 * Objects keep their state host-side, found by the guest object's VA.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

#include <string.h>
#include <time.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "ddraw_int.h"

#define S_OK               0x00000000u
#define S_FALSE            0x00000001u
#define E_NOTIMPL          0x80004001u
#define E_NOINTERFACE      0x80004002u
#define E_POINTER          0x80004003u
#define E_FAIL             0x80004005u
#define MS_S_ENDOFSTREAM   0x00040003u
#define MS_E_NOSTREAM      0x80040401u
#define MS_E_NOTRUNNING    0x80040403u
#define VFW_E_NOT_FOUND    0x80040216u
#define STREAMSTATE_RUN    1
#define AUDIO_LEAD         0.35                          /* seconds of sound queued ahead of the clock */

static int g_trace;
#define TRACE(...) do { if (g_trace) fprintf(stderr, __VA_ARGS__); } while (0)

typedef struct movie {
    uint32_t mms, graph, vstream, astream;                /* guest objects */
    plm_t *plm;
    int w, h, has_audio, want_audio;
    int state;                                           /* STREAMSTATE_STOP / RUN */
    double base;                                         /* stream time (s) when the clock last started */
    double started;                                      /* host clock (s) then */
    double audio_t;                                      /* stream time decoded up to */
    int stream;                                          /* mixer stream, -1 none */
    float gain;
    plm_frame_t *pending;                                /* decoded, not yet due */
    int ended;
    uint32_t frames_shown;
} movie;

/* A guest object -> its movie. Few movies are ever open at once (one, here). */
#define MAX_OBJS 32
static struct { uint32_t obj; movie *m; int kind; uint32_t surface; int32_t rect[4]; } g_obj[MAX_OBJS];
enum { K_MMS = 1, K_GRAPH, K_VSTREAM, K_ASTREAM, K_SAMPLE };

static void obj_add(uint32_t obj, movie *m, int kind) {
    for (int i = 0; i < MAX_OBJS; i++)
        if (!g_obj[i].obj) { g_obj[i].obj = obj, g_obj[i].m = m, g_obj[i].kind = kind; return; }
}
static int obj_find(uint32_t obj) {
    for (int i = 0; i < MAX_OBJS; i++) if (g_obj[i].obj == obj) return i;
    return -1;
}
static movie *M(uint32_t obj) { int i = obj_find(obj); return i >= 0 ? g_obj[i].m : NULL; }

static double host_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}
/* Time the app spends paused (Android: Home, or the Back panel) is left off the movie clock:
 * SDL pauses the sound device then, so the picture has to wait for it too, or the two come
 * back apart by as long as the pause lasted. SDL sends these events from the game's thread,
 * as it stops and as it carries on. */
static volatile double g_paused_total, g_paused_at = -1;
static int pause_watch(void *user, SDL_Event *e) {
    (void)user;
    if (e->type == SDL_APP_DIDENTERBACKGROUND) {
        if (g_paused_at < 0) g_paused_at = host_s();
    } else if (e->type == SDL_APP_WILLENTERFOREGROUND) {
        if (g_paused_at >= 0) g_paused_total += host_s() - g_paused_at;
        g_paused_at = -1;
    }
    return 1;
}
static double now_s(void) {
    static int watching;
    if (!watching) { watching = 1; SDL_AddEventWatch(pause_watch, NULL); }
    double t = host_s(), at = g_paused_at;
    return t - g_paused_total - (at >= 0 ? t - at : 0);
}
static double stream_time(const movie *m) {
    return m->state == STREAMSTATE_RUN ? m->base + (now_s() - m->started) : m->base;
}
static void put64(uint32_t va, double seconds) {         /* REFERENCE_TIME, 100 ns */
    int64_t t = (int64_t)(seconds * 1e7);
    MEM32(va) = (uint32_t)t, MEM32(va + 4) = (uint32_t)((uint64_t)t >> 32);
}

/* ---- sound: decoded ahead of the clock, to the mixer ---- */
static void audio_fill(movie *m) {
    if (!m->has_audio || !m->want_audio || m->state != STREAMSTATE_RUN) return;
    if (m->stream < 0) {
        m->stream = hle_audio_stream_open(plm_get_samplerate(m->plm), 2);
        if (m->stream < 0) { m->has_audio = 0; return; }
        hle_audio_stream_gain(m->stream, m->gain);
    }
    double until = stream_time(m) + AUDIO_LEAD;
    int16_t pcm[PLM_AUDIO_SAMPLES_PER_FRAME * 2];
    while (m->audio_t < until) {
        plm_samples_t *s = plm_decode_audio(m->plm);
        if (!s) { m->audio_t = 1e9; break; }
        for (unsigned i = 0; i < s->count * 2; i++) {
            float v = s->interleaved[i] * 32767.0f;
            pcm[i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
        }
        hle_audio_stream_push(m->stream, pcm, (int)s->count);
        m->audio_t = s->time + (double)s->count / plm_get_samplerate(m->plm);
    }
}
static void audio_flush(movie *m) {
    if (m->stream >= 0) hle_audio_stream_close(m->stream);
    m->stream = -1;
}

static void movie_close(movie *m) {
    if (!m) return;
    audio_flush(m);
    if (m->plm) plm_destroy(m->plm);
    m->plm = NULL;
}

/* ---- the frame into the game's surface, in its pixel format ---- */
static int shift_of(uint32_t mask) { int s = 0; if (!mask) return 0; while (!(mask & 1)) mask >>= 1, s++; return s; }
static int bits_of(uint32_t mask) { int n = 0; while (mask) n += mask & 1, mask >>= 1; return n; }

static void blit_frame(plm_frame_t *f, uint32_t surface, const int32_t *rect) {
    surf_t *s = hle_dd_surf(surface);
    if (!s || !s->px) return;
    int x0 = rect[2] > rect[0] ? rect[0] : 0, y0 = rect[3] > rect[1] ? rect[1] : 0;
    int dw = rect[2] > rect[0] ? rect[2] - rect[0] : s->w, dh = rect[3] > rect[1] ? rect[3] - rect[1] : s->h;
    if (x0 + dw > s->w) dw = s->w - x0;
    if (y0 + dh > s->h) dh = s->h - y0;
    if (dw <= 0 || dh <= 0) return;
    static uint8_t *rgba;
    static size_t cap;
    size_t need = (size_t)f->width * f->height * 4;
    if (need > cap) { free(rgba); rgba = malloc(need); cap = rgba ? need : 0; if (!rgba) return; }
    plm_frame_to_rgba(f, rgba, (int)f->width * 4);
    if (hle_dd_sync_hook) hle_dd_sync_hook(s);           /* a GPU renderer's newer picture of it: into memory before this writes there */
    uint32_t rm = s->rmask, gm = s->gmask, bm = s->bmask, am = s->amask;
    if (!rm && !gm && !bm) {                             /* no masks recorded: the usual ones */
        if (s->bpp == 16) rm = 0xF800, gm = 0x07E0, bm = 0x001F;
        else rm = 0xFF0000, gm = 0x00FF00, bm = 0x0000FF;
    }
    int rs = shift_of(rm), gs = shift_of(gm), bs = shift_of(bm);
    int rb = bits_of(rm), gb = bits_of(gm), bb = bits_of(bm);
    for (int y = 0; y < dh; y++) {
        const uint8_t *src = rgba + (size_t)((unsigned)y * f->height / (unsigned)dh) * f->width * 4;
        uint8_t *dst = s->px + (size_t)(y0 + y) * s->pitch;
        for (int x = 0; x < dw; x++) {
            const uint8_t *p = src + (size_t)((unsigned)x * f->width / (unsigned)dw) * 4;
            uint32_t v = ((uint32_t)(p[0] >> (8 - rb)) << rs) | ((uint32_t)(p[1] >> (8 - gb)) << gs)
                       | ((uint32_t)(p[2] >> (8 - bb)) << bs) | am;
            if (s->bpp == 16) ((uint16_t *)dst)[x0 + x] = (uint16_t)v;
            else if (s->bpp == 32) ((uint32_t *)dst)[x0 + x] = v;
            else if (s->bpp == 24) { uint8_t *q = dst + (x0 + x) * 3; q[0] = (uint8_t)v, q[1] = (uint8_t)(v >> 8), q[2] = (uint8_t)(v >> 16); }
        }
    }
    hle_dd_mark(s);
}

/* ===================== IAMMultiMediaStream ===================== */
static const uint8_t IID_IBasicAudio[16] = { 0xB3, 0x68, 0xA8, 0x56, 0xD4, 0x0A, 0xCE, 0x11,
                                             0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70 };
static const uint8_t MSPID_PrimaryVideo[16] = { 0x6A, 0xF5, 0x5F, 0xA3, 0xDA, 0x9F, 0xD0, 0x11,
                                                0x8F, 0xDF, 0x00, 0xC0, 0x4F, 0xD9, 0x18, 0x9D };
static const uint8_t MSPID_PrimaryAudio[16] = { 0x6B, 0xF5, 0x5F, 0xA3, 0xDA, 0x9F, 0xD0, 0x11,
                                                0x8F, 0xDF, 0x00, 0xC0, 0x4F, 0xD9, 0x18, 0x9D };
static uint32_t g_vt_mms, g_vt_graph, g_vt_vstream, g_vt_sample;

static void release_obj(uint32_t self) {
    uint32_t n = --MEM32(self + 4);
    if (n) { RET(n, 1); return; }
    int i = obj_find(self);
    if (i >= 0) {
        movie *m = g_obj[i].m;
        if (g_obj[i].kind == K_MMS) {                    /* the stream goes, and the movie with it */
            TRACE("[movie] closed after %u frames\n", m->frames_shown);
            movie_close(m);
            for (int j = 0; j < MAX_OBJS; j++) {         /* its graph and video stream: only ours hold them now */
                if (j == i || g_obj[j].m != m) continue;
                if (g_obj[j].kind == K_GRAPH || g_obj[j].kind == K_VSTREAM) hle_com_free(g_obj[j].obj), memset(&g_obj[j], 0, sizeof g_obj[j]);
                else g_obj[j].m = NULL;
            }
            free(m);
        }
        memset(&g_obj[i], 0, sizeof g_obj[i]);
    }
    hle_com_free(self);
    RET(0, 1);
}
static void addref(uint32_t obj) { MEM32(obj + 4)++; }

static void mms_QueryInterface(void) {                   /* (this, iid, &out): the stream's interfaces are all this one */
    if (!A32(2)) { RET(E_POINTER, 3); return; }
    MEM32(A32(2)) = A32(0), addref(A32(0));
    RET(S_OK, 3);
}
static void mms_Release(void) { release_obj(A32(0)); }
static void mms_GetInformation(void) {                   /* (this, &flags, &type) */
    if (A32(1)) MEM32(A32(1)) = 0;
    if (A32(2)) MEM32(A32(2)) = 0;                       /* STREAMTYPE_READ */
    RET(S_OK, 3);
}
static void mms_GetMediaStream(void) {                   /* (this, purpose, &stream) */
    movie *m = M(A32(0));
    const uint8_t *id = (const uint8_t *)APTR(1);
    if (A32(2)) MEM32(A32(2)) = 0;
    uint32_t s = !m || !id ? 0 : !memcmp(id, MSPID_PrimaryVideo, 16) ? m->vstream : 0;
    if (!s) { RET(MS_E_NOSTREAM, 3); return; }
    addref(s), MEM32(A32(2)) = s;
    RET(S_OK, 3);
}
static void mms_EnumMediaStreams(void) { if (A32(2)) MEM32(A32(2)) = 0; RET(S_FALSE, 3); }
static void mms_GetState(void) { movie *m = M(A32(0)); if (A32(1)) MEM32(A32(1)) = m ? (uint32_t)m->state : 0; RET(S_OK, 2); }
static void mms_SetState(void) {                         /* (this, state) */
    movie *m = M(A32(0));
    int st = (int)A32(1);
    if (!m) { RET(E_FAIL, 2); return; }
    if (st == STREAMSTATE_RUN && m->state != STREAMSTATE_RUN) {
        m->started = now_s(), m->state = STREAMSTATE_RUN;
        if (m->stream >= 0) hle_audio_stream_gain(m->stream, m->gain);
        audio_fill(m);
    } else if (st != STREAMSTATE_RUN && m->state == STREAMSTATE_RUN) {
        m->base = stream_time(m), m->state = st;
        audio_flush(m);                                  /* queued sound would run on: drop it, decode again from here */
        if (m->plm && m->has_audio) plm_seek(m->plm, m->base, 0), m->pending = NULL, m->audio_t = m->base;
    }
    TRACE("[movie] state %d at %.2f s\n", st, m->base);
    RET(S_OK, 2);
}
static void mms_GetTime(void) {                          /* (this, &time) */
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    put64(A32(1), m ? stream_time(m) : 0);
    if (m) audio_fill(m);
    RET(S_OK, 2);
}
static void mms_GetDuration(void) {
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    put64(A32(1), m && m->plm ? plm_get_duration(m->plm) : 0);
    RET(S_OK, 2);
}
static void mms_Seek(void) {                             /* (this, time lo, time hi) */
    movie *m = M(A32(0));
    double t = (double)(int64_t)((uint64_t)A32(1) | (uint64_t)A32(2) << 32) / 1e7;
    if (!m || !m->plm) { RET(E_FAIL, 3); return; }
    audio_flush(m);
    if (t <= 0) plm_rewind(m->plm); else plm_seek(m->plm, t, 0);
    m->pending = NULL, m->ended = 0, m->base = t, m->started = now_s(), m->audio_t = t;
    TRACE("[movie] seek %.2f s\n", t);
    audio_fill(m);
    RET(S_OK, 3);
}
static void mms_NotImpl1(void) { RET(E_NOTIMPL, 2); }
static void mms_NotImpl2(void) { RET(E_NOTIMPL, 3); }
static void mms_Initialize(void) { RET(S_OK, 4); }       /* (this, type, flags, graph) */
static void mms_GetFilterGraph(void) {                   /* (this, &graph) */
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    MEM32(A32(1)) = m ? m->graph : 0;
    if (m) addref(m->graph);
    RET(m ? S_OK : E_FAIL, 2);
}
static void mms_AddMediaStream(void) {                   /* (this, object, purpose, flags, &new) */
    movie *m = M(A32(0));
    const uint8_t *id = (const uint8_t *)APTR(2);
    if (A32(4)) MEM32(A32(4)) = 0;
    if (m && id && !memcmp(id, MSPID_PrimaryAudio, 16)) m->want_audio = 1;
    RET(S_OK, 5);
}
static void mms_OpenFile(void) {                         /* (this, wide name, flags) */
    movie *m = M(A32(0));
    char guest[520], host[1100];
    size_t n = 0;
    for (uint32_t va = A32(1); va && n + 1 < sizeof guest; va += 2) {
        uint16_t c = MEM16(va);
        if (!c) break;
        guest[n++] = c < 128 ? (char)c : '?';
    }
    guest[n] = 0;
    if (!m) { RET(E_FAIL, 3); return; }
    if (!hle_host_path(guest, host, sizeof host)) {
        fprintf(stderr, "[movie] %s: not found\n", guest);
        RET(VFW_E_NOT_FOUND, 3);
        return;
    }
    movie_close(m);
    m->plm = plm_create_with_filename(host);
    if (!m->plm || !plm_probe(m->plm, 5000 * 1024) || !plm_get_num_video_streams(m->plm)) {
        fprintf(stderr, "[movie] %s: not an MPEG-1 movie pl_mpeg reads\n", guest);
        movie_close(m);
        RET(E_FAIL, 3);
        return;
    }
    m->w = plm_get_width(m->plm), m->h = plm_get_height(m->plm);
    m->has_audio = plm_get_num_audio_streams(m->plm) > 0;
    m->has_audio = m->has_audio && m->want_audio;         /* sound only with an audio stream added */
    plm_set_audio_enabled(m->plm, m->has_audio);
    plm_set_loop(m->plm, 0);
    m->pending = NULL, m->ended = 0, m->base = 0, m->audio_t = 0, m->frames_shown = 0;
    fprintf(stderr, "[movie] %s: %dx%d, %.2f fps, %s, %.1f s\n", guest, m->w, m->h, plm_get_framerate(m->plm),
            m->has_audio ? "sound" : "no sound", plm_get_duration(m->plm));
    RET(S_OK, 3);
}

static const win32hle_shim k_mms[] = {
    { "re3mms::QueryInterface", mms_QueryInterface }, { "re3mms::AddRef", hle_com_AddRef },
    { "re3mms::Release", mms_Release }, { "re3mms::GetInformation", mms_GetInformation },
    { "re3mms::GetMediaStream", mms_GetMediaStream }, { "re3mms::EnumMediaStreams", mms_EnumMediaStreams },
    { "re3mms::GetState", mms_GetState }, { "re3mms::SetState", mms_SetState },
    { "re3mms::GetTime", mms_GetTime }, { "re3mms::GetDuration", mms_GetDuration },
    { "re3mms::Seek", mms_Seek }, { "re3mms::GetEndOfStreamEventHandle", mms_NotImpl1 },
    { "re3mms::Initialize", mms_Initialize }, { "re3mms::GetFilterGraph", mms_GetFilterGraph },
    { "re3mms::GetFilter", mms_NotImpl1 }, { "re3mms::AddMediaStream", mms_AddMediaStream },
    { "re3mms::OpenFile", mms_OpenFile }, { "re3mms::OpenMoniker", mms_NotImpl2 },
    { "re3mms::Render", mms_NotImpl1 }, { NULL, NULL },
};

/* ===================== the filter graph, as IBasicAudio ===================== */
static void graph_QueryInterface(void) {                 /* IBasicAudio (and IUnknown) only */
    const uint8_t *iid = (const uint8_t *)APTR(1);
    uint32_t d1 = iid ? *(const uint32_t *)iid : 1;
    if (!A32(2)) { RET(E_POINTER, 3); return; }
    if (d1 == 0 || (iid && !memcmp(iid, IID_IBasicAudio, 16))) {
        MEM32(A32(2)) = A32(0), addref(A32(0));
        RET(S_OK, 3);
        return;
    }
    MEM32(A32(2)) = 0;
    RET(E_NOINTERFACE, 3);
}
static void graph_Release(void) { release_obj(A32(0)); }
static void graph_NotImpl1(void) { RET(E_NOTIMPL, 2); }
static void graph_NotImpl3(void) { RET(E_NOTIMPL, 4); }
static void graph_NotImpl5(void) { RET(E_NOTIMPL, 6); }
static void graph_Invoke(void) { RET(E_NOTIMPL, 9); }
static void graph_put_Volume(void) {                     /* (this, hundredths of a dB, -10000..0) */
    movie *m = M(A32(0));
    int32_t v = (int32_t)A32(1);
    if (m) {
        m->gain = v <= -10000 ? 0.0f : v >= 0 ? 1.0f : powf(10.0f, (float)v / 2000.0f);
        if (m->stream >= 0) hle_audio_stream_gain(m->stream, m->gain);
    }
    RET(S_OK, 2);
}
static void graph_get_Volume(void) {
    movie *m = M(A32(0));
    if (A32(1)) MEM32(A32(1)) = (uint32_t)(int32_t)(m && m->gain > 0 ? 2000.0f * log10f(m->gain) : -10000);
    RET(S_OK, 2);
}
static void graph_put_Balance(void) { RET(S_OK, 2); }
static void graph_get_Balance(void) { if (A32(1)) MEM32(A32(1)) = 0; RET(S_OK, 2); }
static const win32hle_shim k_graph[] = {
    { "re3graph::QueryInterface", graph_QueryInterface }, { "re3graph::AddRef", hle_com_AddRef },
    { "re3graph::Release", graph_Release }, { "re3graph::GetTypeInfoCount", graph_NotImpl1 },
    { "re3graph::GetTypeInfo", graph_NotImpl3 }, { "re3graph::GetIDsOfNames", graph_NotImpl5 },
    { "re3graph::Invoke", graph_Invoke }, { "re3graph::put_Volume", graph_put_Volume },
    { "re3graph::get_Volume", graph_get_Volume }, { "re3graph::put_Balance", graph_put_Balance },
    { "re3graph::get_Balance", graph_get_Balance }, { NULL, NULL },
};

/* ===================== IDirectDrawMediaStream ===================== */
static void vs_QueryInterface(void) { mms_QueryInterface(); }   /* IMediaStream and IDirectDrawMediaStream: this one */
static void vs_Release(void) { release_obj(A32(0)); }
static void vs_GetMultiMediaStream(void) {
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    MEM32(A32(1)) = m ? m->mms : 0;
    if (m) addref(m->mms);
    RET(S_OK, 2);
}
static void vs_GetInformation(void) {                    /* (this, &purpose, &type) */
    if (A32(1)) memcpy(hle_ptr(A32(1)), MSPID_PrimaryVideo, 16);
    if (A32(2)) MEM32(A32(2)) = 0;
    RET(S_OK, 3);
}
static void vs_NotImpl2(void) { RET(E_NOTIMPL, 3); }
static void vs_NotImpl3(void) { RET(E_NOTIMPL, 4); }
static void vs_SendEndOfStream(void) { RET(E_NOTIMPL, 2); }
/* DDSURFACEDESC: dwSize, dwFlags, dwHeight, dwWidth, ..., ddpfPixelFormat at 0x48, ddsCaps at 0x68 */
static void put_desc(uint32_t va, const movie *m) {
    if (!va) return;
    uint32_t size = MEM32(va);
    if (size < 0x6C) size = 0x6C;
    memset(hle_ptr(va), 0, size);
    MEM32(va) = size;
    MEM32(va + 4) = 0x1007;                              /* CAPS | HEIGHT | WIDTH | PIXELFORMAT */
    MEM32(va + 8) = (uint32_t)(m ? m->h : 0), MEM32(va + 12) = (uint32_t)(m ? m->w : 0);
    MEM32(va + 0x48) = 32, MEM32(va + 0x4C) = 0x40;      /* RGB, 32 bpp */
    MEM32(va + 0x54) = 32, MEM32(va + 0x58) = 0xFF0000, MEM32(va + 0x5C) = 0xFF00, MEM32(va + 0x60) = 0xFF;
    MEM32(va + 0x68) = 0x800;                            /* SYSTEMMEMORY */
}
static void vs_GetFormat(void) {                         /* (this, &current, &palette, &desired, &flags) */
    movie *m = M(A32(0));
    put_desc(A32(1), m);
    if (A32(2)) MEM32(A32(2)) = 0;
    put_desc(A32(3), m);
    if (A32(4)) MEM32(A32(4)) = 0;
    RET(m && m->plm ? S_OK : MS_E_NOSTREAM, 5);
}
static void vs_SetFormat(void) { RET(S_OK, 3); }
static void vs_GetDirectDraw(void) { if (A32(1)) MEM32(A32(1)) = 0; RET(E_NOTIMPL, 2); }
static void vs_SetDirectDraw(void) { RET(S_OK, 2); }
static void vs_CreateSample(void) {                      /* (this, surface, rect, flags, &sample) */
    movie *m = M(A32(0));
    if (!A32(4)) { RET(E_POINTER, 5); return; }
    MEM32(A32(4)) = 0;
    if (!m || !A32(1)) { RET(E_FAIL, 5); return; }
    uint32_t smp = hle_com_new(g_vt_sample, 8);
    obj_add(smp, m, K_SAMPLE);
    int i = obj_find(smp);
    g_obj[i].surface = A32(1);
    addref(A32(1));                                      /* the sample holds its surface */
    for (int k = 0; k < 4; k++) g_obj[i].rect[k] = A32(2) ? (int32_t)MEM32(A32(2) + 4u * (uint32_t)k) : 0;
    MEM32(A32(4)) = smp;
    TRACE("[movie] sample on surface %08X, rect %d,%d-%d,%d\n", A32(1), g_obj[i].rect[0], g_obj[i].rect[1],
          g_obj[i].rect[2], g_obj[i].rect[3]);
    RET(S_OK, 5);
}
static void vs_GetTimePerFrame(void) {
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    put64(A32(1), m && m->plm ? 1.0 / plm_get_framerate(m->plm) : 0);
    RET(S_OK, 2);
}
static const win32hle_shim k_vstream[] = {
    { "re3ddms::QueryInterface", vs_QueryInterface }, { "re3ddms::AddRef", hle_com_AddRef },
    { "re3ddms::Release", vs_Release }, { "re3ddms::GetMultiMediaStream", vs_GetMultiMediaStream },
    { "re3ddms::GetInformation", vs_GetInformation }, { "re3ddms::SetSameFormat", vs_NotImpl2 },
    { "re3ddms::AllocateSample", vs_NotImpl2 }, { "re3ddms::CreateSharedSample", vs_NotImpl3 },
    { "re3ddms::SendEndOfStream", vs_SendEndOfStream }, { "re3ddms::GetFormat", vs_GetFormat },
    { "re3ddms::SetFormat", vs_SetFormat },
    { "re3ddms::GetDirectDraw", vs_GetDirectDraw }, { "re3ddms::SetDirectDraw", vs_SetDirectDraw },
    { "re3ddms::CreateSample", vs_CreateSample }, { "re3ddms::GetTimePerFrame", vs_GetTimePerFrame },
    { NULL, NULL },
};

/* ===================== IDirectDrawStreamSample ===================== */
static void smp_Release(void) {
    uint32_t self = A32(0);
    if (MEM32(self + 4) == 1) {                          /* the last one: let the surface go */
        int i = obj_find(self);
        uint32_t s = i >= 0 ? g_obj[i].surface : 0;
        if (s) {
            uint32_t a[1] = { s };
            hle_call_guest(MEM32(MEM32(s) + 8), 1, a);
        }
    }
    release_obj(self);
}
static void smp_GetMediaStream(void) {
    movie *m = M(A32(0));
    if (!A32(1)) { RET(E_POINTER, 2); return; }
    MEM32(A32(1)) = m ? m->vstream : 0;
    if (m) addref(m->vstream);
    RET(S_OK, 2);
}
static void smp_GetSampleTimes(void) { RET(E_NOTIMPL, 4); }
static void smp_SetSampleTimes(void) { RET(E_NOTIMPL, 3); }
/* Update(this, flags, event, apc, apc data): synchronous, as the game asks it
 * (flags 0): wait until the next frame is due on the stream clock, then put it in
 * the surface. A frame more than one frame late is dropped (a few in a row at
 * most), so the picture keeps time with the sound. */
static void smp_Update(void) {
    int i = obj_find(A32(0));
    movie *m = i >= 0 ? g_obj[i].m : NULL;
    if (!m || !m->plm) { RET(E_FAIL, 5); return; }
    if (m->state != STREAMSTATE_RUN) { RET(MS_E_NOTRUNNING, 5); return; }
    if (m->ended) { RET(MS_S_ENDOFSTREAM, 5); return; }
    double frame = 1.0 / (plm_get_framerate(m->plm) > 0 ? plm_get_framerate(m->plm) : 30.0);
    int dropped = 0;
    for (;;) {
        if (!m->pending) m->pending = plm_decode_video(m->plm);
        if (!m->pending) break;                          /* the end */
        double due = m->pending->time, t = stream_time(m);
        if (due > t) {                                   /* not yet: wait, keeping the sound fed */
            double wait = due - t > 0.02 ? 0.02 : due - t;
            hle_block_begin();
            usleep((useconds_t)(wait * 1e6));
            hle_block_end();
            audio_fill(m);
            continue;
        }
        if (t - due > frame && dropped < 4) { m->pending = NULL, dropped++; continue; }
        blit_frame(m->pending, g_obj[i].surface, g_obj[i].rect);
        m->pending = NULL;
        m->frames_shown++;
        audio_fill(m);
        RET(S_OK, 5);
        return;
    }
    m->ended = 1;
    TRACE("[movie] end of stream after %u frames, %.2f s\n", m->frames_shown, stream_time(m));
    RET(MS_S_ENDOFSTREAM, 5);
}
static void smp_CompletionStatus(void) { RET(S_OK, 3); }
static void smp_GetSurface(void) {                       /* (this, &surface, &rect) */
    int i = obj_find(A32(0));
    if (i < 0) { RET(E_FAIL, 3); return; }
    if (A32(1)) MEM32(A32(1)) = g_obj[i].surface, addref(g_obj[i].surface);
    if (A32(2)) for (int k = 0; k < 4; k++) MEM32(A32(2) + 4u * (uint32_t)k) = (uint32_t)g_obj[i].rect[k];
    RET(S_OK, 3);
}
static void smp_SetRect(void) {
    int i = obj_find(A32(0));
    if (i >= 0 && A32(1)) for (int k = 0; k < 4; k++) g_obj[i].rect[k] = (int32_t)MEM32(A32(1) + 4u * (uint32_t)k);
    RET(S_OK, 2);
}
static const win32hle_shim k_sample[] = {
    { "re3ddss::QueryInterface", mms_QueryInterface }, { "re3ddss::AddRef", hle_com_AddRef },
    { "re3ddss::Release", smp_Release }, { "re3ddss::GetMediaStream", smp_GetMediaStream },
    { "re3ddss::GetSampleTimes", smp_GetSampleTimes }, { "re3ddss::SetSampleTimes", smp_SetSampleTimes },
    { "re3ddss::Update", smp_Update }, { "re3ddss::CompletionStatus", smp_CompletionStatus },
    { "re3ddss::GetSurface", smp_GetSurface }, { "re3ddss::SetRect", smp_SetRect },
    { NULL, NULL },
};

/* CoCreateInstance(CLSID_AMMultiMediaStream): a stream with its graph and video stream. */
static uint32_t create_mms(const uint8_t *iid, uint32_t *out) {
    (void)iid;
    movie *m = calloc(1, sizeof *m);
    if (!m) return E_FAIL;
    m->stream = -1, m->gain = 1.0f;
    m->mms = hle_com_new(g_vt_mms, 8);
    m->graph = hle_com_new(g_vt_graph, 8);
    m->vstream = hle_com_new(g_vt_vstream, 8);
    obj_add(m->mms, m, K_MMS), obj_add(m->graph, m, K_GRAPH), obj_add(m->vstream, m, K_VSTREAM);
    *out = m->mms;
    TRACE("[movie] stream %08X\n", m->mms);
    return S_OK;
}

void re3_movie_init(void) {
    static const uint8_t CLSID_AMMultiMediaStream[16] = { 0xE5, 0x7C, 0xC4, 0x49, 0xA4, 0x9B, 0xD0, 0x11,
                                                          0x82, 0x12, 0x00, 0xC0, 0x4F, 0xC3, 0x2C, 0x45 };
    g_trace = getenv("RE3_MOVIETRACE") != NULL;
    g_vt_mms = hle_com_vtable(k_mms);
    g_vt_graph = hle_com_vtable(k_graph);
    g_vt_vstream = hle_com_vtable(k_vstream);
    g_vt_sample = hle_com_vtable(k_sample);
    hle_com_register_class(CLSID_AMMultiMediaStream, create_mms);
}
