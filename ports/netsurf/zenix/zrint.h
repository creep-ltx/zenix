/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-web-remote's parts (DESIGN D119, D124): what zremote.c (the window, the connection, the picture) shares with
 * zrseal.c (the seal), zrxfer.c (downloads, uploads, the clipboard) and zrsnd.c (the sound). One program; these are
 * its files, not a library. */
#pragma once
#include <stdint.h>

/* the protocol's numbers (docs/d119-remote-render.md 5, docs/d124-remote-full.md 7) */
#define ZR_PROTO 2                      /* the protocol's version (2: C_HELLO carries the viewer's nonce after the proof) */
enum { S_HELLO = 1, C_HELLO, S_WELCOME, S_REFUSE, C_PING, S_PONG,
       C_OPEN = 16, C_NAV, C_SIZE, C_POINTER, C_SCROLL, C_KEY, C_TEXT, C_FIELD, C_ACK, C_DIALOG, C_ZOOM, C_REFRESH,
       C_TAB, C_BYE,
       S_FRAME = 32, S_FILL, S_COPY, S_PIXELS, S_END, S_LINKS, S_FIELDS, S_STATE, S_STATUS, S_DIALOG, S_ERROR, S_TABS,
       S_BYE,
       C_KEYEV = 48, C_DLACK, C_DLSTOP, C_UPBEGIN, C_UPFILE, C_UPDATA, C_UPEND, C_CLIP, C_SOUND, C_SCALE,
       S_DLBEGIN = 64, S_DLDATA, S_DLEND, S_FILEASK, S_CLIP, S_AUDIO, S_SOUND };
#define CF_D124     16                  /* C_HELLO's flags */
#define CF_SEALPRIV 256
#define CF_SEALALL  512
#define SH_SEALS    2                   /* S_HELLO's */
#define SW_SEALPRIV 1                   /* S_WELCOME's */
#define SW_SEALALL  2
#define SW_D124     4
#define SEALED      0x80                /* a sealed message's type bit */

static inline void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static inline void put32(unsigned char *p, unsigned long v) { put16(p, (unsigned)(v >> 16)); put16(p + 2, (unsigned)v); }
static inline unsigned get16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static inline unsigned long get32(const unsigned char *p) { return (unsigned long)get16(p) << 16 | get16(p + 2); }

/* zremote.c */
int zr_send(int type, const void *p, int n);    /* one message (sealed when the session is) -> 0, -errno */
void zr_send_text(int type, const char *pre, int pn, const char *s);
unsigned long long zr_now_us(void);
extern int zr_connected;
struct zt_win;
extern struct zt_win *zr_win;

/* zrseal.c (D124 section 8) */
void zrs_keys(const char *token, const unsigned char nonce[16], const unsigned char cnonce[16]);   /* the session's
                                         * keys from both sides' nonces (the counts from 0) */
void zrs_off(void);                     /* none (the keys wiped) */
int zrs_on(void);
/* the message type, n bytes of payload -> the sealed message's whole bytes in *out (zrs' own buffer), its length;
 * -ENOMEM */
int zrs_seal(int type, const unsigned char *p, int n, const unsigned char **out);
int zrs_open(int type, unsigned char *p, int n);   /* the payload opened in place -> its plain length, -1 broken */
unsigned zrs_speed(void);               /* (render-encrypt auto) the seal's KB a second on this Amiga, measured once */

/* zrxfer.c (D124 sections 4, 5, 10) */
int zrx_message(int type, const unsigned char *p, int n);  /* S_DLBEGIN .. S_FILEASK, S_CLIP -> 0, -1 broken */
void zrx_pump(void);                    /* an upload's next piece, when one is under way */
int zrx_busy(void);                     /* an upload under way (the main loop turns quickly) */
void zrx_drop(int x, int y, const char *paths);    /* files dropped on the page at x, y of the view */
void zrx_copy(int cut);                 /* the page's selection to the clipboard (S_CLIP answers) */
int zrx_paste(char *buf, int room);     /* the clipboard's text -> its bytes (0 none) */
void zrx_end(void);                     /* the connection went: downloads stopped, an upload forgotten */

/* zrsnd.c (D124 section 6) */
void zrsnd_start(void);                 /* a new session: the sound asked for (render-sound) */
int zrsnd_message(int type, const unsigned char *p, int n);    /* S_AUDIO, S_SOUND -> 0, -1 broken */
void zrsnd_pump(void);                  /* the ring into sndd (after every message, and each turn) */
int zrsnd_busy(void);                   /* sound is playing (the main loop turns at least every 20 ms) */
void zrsnd_frame(unsigned long at, int shown);  /* a picture captured at `at` (S_FRAME) shown now (shown 1) */
void zrsnd_mute(void);                  /* F8: off / on again */
void zrsnd_volume(int d);               /* the volume up or down a step */
void zrsnd_note(int what, unsigned long long us);  /* (-v) a step's time: a message type, 200 the kit, 201 a read */
void zrsnd_end(void);                   /* the stream closed */
