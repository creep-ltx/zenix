/* SPDX-License-Identifier: GPL-2.0-only */
/* ScummVM's backend for Zenix (docs/d140-scummvm.md 8). Zenix itself is behind zscumm.h. ScummVM has no threads here:
 * its timers and its mixer run when a game waits, asks for input or asks the time, and never while
 * the game holds one of ScummVM's locks. */
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "common/scummsys.h"
#include "common/config-manager.h"
#include "common/archive.h"
#include "common/events.h"
#include "common/fs.h"
#include "audio/mixer_intern.h"
#include "backends/modular-backend.h"
#include "backends/events/default/default-events.h"
#include "backends/fs/posix/posix-fs-factory.h"
#include "backends/graphics/graphics.h"
#include "backends/mixer/mixer.h"
#include "backends/mutex/mutex.h"
#include "backends/saves/default/default-saves.h"
#include "backends/timer/default/default-timer.h"
#include "base/main.h"
#include "graphics/surface.h"

#include "zscumm.h"

static int held;                        /* ScummVM's locks held now */

/* ---- locks: only counted ---- */
class ZenixMutexManager : public MutexManager {
public:
	OSystem::MutexRef createMutex() override { return (OSystem::MutexRef)1; }
	void lockMutex(OSystem::MutexRef) override { held++; }
	void unlockMutex(OSystem::MutexRef) override { held--; }
	void deleteMutex(OSystem::MutexRef) override {}
};

/* ---- the mixer: as much as is to be ahead, whenever work() runs ---- */
class ZenixMixerManager : public MixerManager {
public:
	void init() override {
		uint rate = 22050;
		if (ConfMan.hasKey("output_rate"))
			rate = CLIP(ConfMan.getInt("output_rate"), 8000, 28000);
		_mixer = new Audio::MixerImpl(rate);
		int e = zp_sound(rate);
		if (e < 0)
			warning("no sound for now: %s", zp_error(e));
		_mixer->setReady(true);                 /* (without sound too: a game waits for its voices to end) */
	}
	void suspendAudio() override { _audioSuspended = true; }
	int resumeAudio() override {
		if (!_audioSuspended)
			return -2;
		_audioSuspended = false;
		return 0;
	}
	void feed() {
		static int16 buf[2 * 512];
		if (!_mixer || _audioSuspended)
			return;
		for (int room = zp_sound_room(); room > 0; ) {
			int n = MIN(room, 512);
			_mixer->mixCallback((byte *)buf, n * 4);
			zp_sound_put(buf, n);
			room -= n;
		}
		zp_sound_go();
	}
};

/* ---- the picture ---- */
class ZenixGraphicsManager : public GraphicsManager {
public:
	ZenixGraphicsManager() : _w(0), _h(0), _how(ZP_AUTO), _tall(false), _wantHow(ZP_AUTO), _wantTall(false), _wantW(320), _wantH(200),
		_open(false), _overlayOn(false), _ndirty(0), _all(true), _palDirty(true), _shakeX(0), _shakeY(0),
		_curOn(false), _curW(0), _curH(0), _hotX(0), _hotY(0), _key(0), _cur(0), _curMap(0), _mx(0), _my(0),
		_curPalOn(false), _mapDirty(true), _changes(0), _chosen(-1), _set(-2), _asked(-3) {
		memset(_pal, 0, sizeof _pal);
		memset(_curPal, 0, sizeof _curPal);
		for (int i = 0; i < 256; i++)           /* the overlay's: 3 bits of red, 3 of green, 2 of blue */
			_ovPal[i] = (i >> 5) * 255 / 7 << 16 | (i >> 2 & 7) * 255 / 7 << 8 | (i & 3) * 255 / 3;
	}
	~ZenixGraphicsManager() override {
		zp_close();
		_game.free(); _overlay.free(); _show.free();
		free(_cur); free(_curMap);
	}

	bool hasFeature(OSystem::Feature f) const override {
		return f == OSystem::kFeatureFullscreenMode || f == OSystem::kFeatureAspectRatioCorrection ||
			f == OSystem::kFeatureCursorPalette;
	}
	void setFeatureState(OSystem::Feature f, bool on) override {
		if (f == OSystem::kFeatureFullscreenMode) {
			/* ScummVM sets this from its settings at every start and after every game: "off" nobody chose means as the
			 * desktop is; -f, -F and Alt+Return hold until the settings are changed */
			int set = ConfMan.hasKey("fullscreen", "scummvm") ? ConfMan.getBool("fullscreen", "scummvm") : -1;
			if (ConfMan.hasKey("fullscreen", Common::ConfigManager::kTransientDomain))
				_chosen = on;
			else if (set != _set && _set != -2)
				_chosen = -1;
			_set = set;
			int v = _chosen >= 0 ? _chosen : set >= 0 ? set : on ? 1 : -1;
			_wantHow = v < 0 ? ZP_AUTO : v ? ZP_SCREEN : ZP_WINDOW;
			if (!_in)
				apply();
		} else if (f == OSystem::kFeatureAspectRatioCorrection) {
			_wantTall = on;
			if (!_in)
				apply();
		} else if (f == OSystem::kFeatureCursorPalette)
			_curPalOn = on, _mapDirty = true;
	}
	void toggle() {                             /* Alt+Return */
		_chosen = _how != ZP_SCREEN;
		_wantHow = _chosen ? ZP_SCREEN : ZP_WINDOW;
		_asked = -3;
		apply();
	}
	bool getFeatureState(OSystem::Feature f) const override {
		return f == OSystem::kFeatureFullscreenMode ? _how == ZP_SCREEN :
			f == OSystem::kFeatureAspectRatioCorrection ? _tall : f == OSystem::kFeatureCursorPalette ? _curPalOn : false;
	}
#ifdef USE_RGB_COLOR
	Graphics::PixelFormat getScreenFormat() const override { return Graphics::PixelFormat::createFormatCLUT8(); }
	Common::List<Graphics::PixelFormat> getSupportedFormats() const override {
		Common::List<Graphics::PixelFormat> l;
		l.push_back(Graphics::PixelFormat::createFormatCLUT8());
		return l;
	}
#endif
	void initSize(uint width, uint height, const Graphics::PixelFormat *) override {
		_wantW = width, _wantH = height;
		if (!_in)
			apply();
	}
	int getScreenChangeID() const override { return _changes; }
	void beginGFXTransaction() override { _in = true; }
	OSystem::TransactionError endGFXTransaction() override {
		_in = false;
		return apply() ? OSystem::kTransactionSuccess : OSystem::kTransactionSizeChangeFailed;
	}
	int16 getHeight() const override { return _h; }
	int16 getWidth() const override { return _w; }

	void setPalette(const byte *c, uint start, uint num) override {
		for (uint i = start; i < start + num && i < 256; i++, c += 3)
			_pal[i] = c[0] << 16 | c[1] << 8 | c[2];
		_palDirty = _mapDirty = true;
	}
	void grabPalette(byte *c, uint start, uint num) const override {
		for (uint i = start; i < start + num && i < 256; i++)
			*c++ = _pal[i] >> 16, *c++ = _pal[i] >> 8, *c++ = _pal[i];
	}
	void copyRectToScreen(const void *buf, int pitch, int x, int y, int w, int h) override {
		put(_game, (const byte *)buf, pitch, x, y, w, h, 1);
		if (!_overlayOn)
			dirty(x + _shakeX, y + _shakeY, w, h);
	}
	Graphics::Surface *lockScreen() override { return &_game; }
	void unlockScreen() override { _all = true; }
	void fillScreen(uint32 col) override {
		_game.fillRect(Common::Rect(_w, _h), col);
		_all = true;
	}
	void setShakePos(int x, int y) override {
		if (x != _shakeX || y != _shakeY)
			_shakeX = x, _shakeY = y, _all = true;
	}
	void setFocusRectangle(const Common::Rect &) override {}
	void clearFocusRectangle() override {}

	void showOverlay() override { _overlayOn = true, over(); }
	void hideOverlay() override { _overlayOn = false, over(); }
	bool isOverlayVisible() const override { return _overlayOn; }
	Graphics::PixelFormat getOverlayFormat() const override { return Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0); }
	void clearOverlay() override {              /* the game's picture behind the menus */
		Graphics::PixelFormat f = getOverlayFormat();
		uint16 map[256];
		for (int i = 0; i < 256; i++)
			map[i] = f.RGBToColor(_pal[i] >> 16, _pal[i] >> 8, _pal[i]);
		for (int y = 0; y < _h; y++) {
			const byte *s = (const byte *)_game.getBasePtr(0, y);
			uint16 *d = (uint16 *)_overlay.getBasePtr(0, y);
			for (int x = 0; x < _w; x++)
				d[x] = map[s[x]];
		}
		if (_overlayOn)
			_all = true;
	}
	void grabOverlay(Graphics::Surface &s) const override {
		for (int y = 0; y < _h && y < s.h; y++)
			memcpy(s.getBasePtr(0, y), _overlay.getBasePtr(0, y), MIN<int>(_w, s.w) * 2);
	}
	void copyRectToOverlay(const void *buf, int pitch, int x, int y, int w, int h) override {
		put(_overlay, (const byte *)buf, pitch, x, y, w, h, 2);
		if (_overlayOn)
			dirty(x, y, w, h);
	}
	int16 getOverlayHeight() const override { return _h; }
	int16 getOverlayWidth() const override { return _w; }

	bool showMouse(bool on) override {
		bool was = _curOn;
		if (was != on)
			_curOn = on, curDirty();
		return was;
	}
	void warpMouse(int x, int y) override { moved(x, y); }  /* (the desktop's pointer stays where it is) */
	void setMouseCursor(const void *buf, uint w, uint h, int hx, int hy, uint32 key, bool, const Graphics::PixelFormat *) override {
		curDirty();
		_cur = (byte *)realloc(_cur, w * h + 1), _curMap = (byte *)realloc(_curMap, w * h + 1);
		if (!_cur || !_curMap)
			error("out of memory");
		memcpy(_cur, buf, w * h);
		_curW = w, _curH = h, _hotX = hx, _hotY = hy, _key = key, _mapDirty = true;
		curDirty();
	}
	void setCursorPalette(const byte *c, uint start, uint num) override {
		for (uint i = start; i < start + num && i < 256; i++, c += 3)
			_curPal[i] = c[0] << 16 | c[1] << 8 | c[2];
		_curPalOn = _mapDirty = true;
	}

	void updateScreen() override {
		if (!_open)
			return;
		if (_palDirty) {
			zp_palette(_overlayOn ? _ovPal : _pal);
			if (!zp_palette_live())
				_all = true;
			_palDirty = false;
		}
		if (_mapDirty) {
			curDirty();
			mapCursor();
		}
		if (_all)
			_ndirty = 1, _dirty[0] = Common::Rect(_w, _h), _all = false;
		for (int i = 0; i < _ndirty; i++)
			compose(_dirty[i]);
		if (_curOn && _cur && _ndirty)
			drawCursor();
		for (int i = 0; i < _ndirty; i++) {
			const Common::Rect &r = _dirty[i];
			zp_push((const byte *)_show.getPixels(), _show.pitch, r.left, r.top, r.width(), r.height());
		}
		_ndirty = 0;
	}

	void moved(int x, int y) {
		if (x == _mx && y == _my)
			return;
		curDirty();
		_mx = x, _my = y;
		curDirty();
	}
	void redraw() { _all = true; }
	int mouseX() const { return _mx; }
	int mouseY() const { return _my; }

private:
	enum { MAXDIRTY = 16 };
	int _w, _h, _how;
	bool _tall;
	int _wantHow;
	bool _wantTall;
	int _wantW, _wantH;
	bool _open, _overlayOn;
	bool _in = false;
	Graphics::Surface _game, _overlay, _show;       /* the game's picture, the menus' (16 bits), what is shown */
	Common::Rect _dirty[MAXDIRTY];
	int _ndirty;
	bool _all, _palDirty;
	uint32 _pal[256], _curPal[256], _ovPal[256];
	int _shakeX, _shakeY;
	bool _curOn;
	int _curW, _curH, _hotX, _hotY;
	uint32 _key;
	byte *_cur, *_curMap;
	int _mx, _my;
	bool _curPalOn, _mapDirty;
	int _changes;
	int _chosen, _set;                      /* the person's word: 1 a screen, 0 a window, -1 none; the settings' */
	int _asked;                             /* what zp_open was asked for last (it may have given the other) */

	bool apply() {
		if (_open && _wantW == _w && _wantH == _h && _wantTall == _tall && _wantHow == _asked)
			return true;
		if (_wantW != _w || _wantH != _h) {
			_w = _wantW, _h = _wantH;
			int p = (_w + 31) & ~31;                /* (the planes' conversion takes 32 pixels at a time) */
			_game.free(); _overlay.free(); _show.free();
			_game.create(p, _h, Graphics::PixelFormat::createFormatCLUT8());
			_show.create(p, _h, Graphics::PixelFormat::createFormatCLUT8());
			_overlay.create(p, _h, getOverlayFormat());
			_game.w = _show.w = _overlay.w = _w;
			_mx = _w / 2, _my = _h / 2;
			_changes++;
		}
		_tall = _wantTall, _asked = _wantHow;
		int r = zp_open("ScummVM", _w, _h, _wantHow, _tall);
		if (r < 0)
			error("no picture of %d x %d: %s", _w, _h, zp_error(r));
		_how = r, _open = _all = _palDirty = true;
		return true;
	}
	void put(Graphics::Surface &to, const byte *s, int pitch, int x, int y, int w, int h, int bytes) {
		if (x < 0) s -= x * bytes, w += x, x = 0;
		if (y < 0) s -= y * pitch, h += y, y = 0;
		w = MIN(w, _w - x), h = MIN(h, _h - y);
		for (; h > 0 && w > 0; h--, y++, s += pitch)
			memcpy(to.getBasePtr(x, y), s, w * bytes);
	}
	void over() { _all = _palDirty = _mapDirty = true; }
	/* another changed rectangle: joined with one it meets; when the list is full, all of them in one */
	void dirty(int x, int y, int w, int h) {
		int x2 = MIN<int>(x + w, _w), y2 = MIN<int>(y + h, _h);
		x = MAX(x, 0), y = MAX(y, 0);
		if (_all || x >= x2 || y >= y2)
			return;
		Common::Rect r(x, y, x2, y2);
		for (int i = 0; i < _ndirty; i++)
			if (_dirty[i].left <= r.right && r.left <= _dirty[i].right && _dirty[i].top <= r.bottom && r.top <= _dirty[i].bottom) {
				r.extend(_dirty[i]);
				_dirty[i] = _dirty[--_ndirty];
				i = -1;
			}
		if (_ndirty == MAXDIRTY) {
			for (int i = 0; i < _ndirty; i++)
				r.extend(_dirty[i]);
			_ndirty = 0;
		}
		_dirty[_ndirty++] = r;
	}
	void curDirty() {
		if (_cur)
			dirty(_mx - _hotX, _my - _hotY, _curW, _curH);
	}
	void compose(const Common::Rect &r) {
		for (int y = r.top; y < r.bottom; y++) {
			byte *d = (byte *)_show.getBasePtr(r.left, y);
			int n = r.width();
			if (_overlayOn) {
				const uint16 *s = (const uint16 *)_overlay.getBasePtr(r.left, y);
				for (; n > 0; n--, s++)
					*d++ = (*s >> 8 & 0xE0) | (*s >> 6 & 0x1C) | (*s >> 3 & 3);
			} else if (!_shakeX && !_shakeY)
				memcpy(d, _game.getBasePtr(r.left, y), n);
			else {
				int sy = y - _shakeY;
				for (int x = r.left; x < r.right; x++) {
					int sx = x - _shakeX;
					*d++ = sx >= 0 && sy >= 0 && sx < _w && sy < _h ? *(const byte *)_game.getBasePtr(sx, sy) : 0;
				}
			}
		}
	}
	/* the cursor's pixels in the palette that is shown: with a palette of its own the nearest colour there */
	void mapCursor() {
		_mapDirty = false;
		if (!_cur)
			return;
		if (!_overlayOn && !_curPalOn) {
			memcpy(_curMap, _cur, _curW * _curH);
			return;
		}
		const uint32 *from = _curPalOn ? _curPal : _pal, *to = _overlayOn ? _ovPal : _pal;
		int16 m[256];
		memset(m, -1, sizeof m);
		for (int i = 0; i < _curW * _curH; i++) {
			byte p = _cur[i];
			if (m[p] < 0) {
				int best = 0;
				uint32 least = 0xFFFFFFFF;
				for (int k = 0; k < 256; k++) {
					int dr = (int)(from[p] >> 16 & 255) - (int)(to[k] >> 16 & 255);
					int dg = (int)(from[p] >> 8 & 255) - (int)(to[k] >> 8 & 255), db = (int)(from[p] & 255) - (int)(to[k] & 255);
					uint32 d = dr * dr * 2 + dg * dg * 4 + db * db;
					if (d < least)
						least = d, best = k;
				}
				m[p] = best;
			}
			_curMap[i] = m[p];
		}
	}
	void drawCursor() {
		for (int y = 0; y < _curH; y++) {
			int sy = _my - _hotY + y;
			if (sy < 0 || sy >= _h)
				continue;
			for (int x = 0; x < _curW; x++) {
				int sx = _mx - _hotX + x;
				if (sx >= 0 && sx < _w && _cur[y * _curW + x] != (byte)_key)
					*(byte *)_show.getBasePtr(sx, sy) = _curMap[y * _curW + x];
			}
		}
	}
};

/* ---- the system ---- */
class OSystem_Zenix : public ModularMutexBackend, public ModularMixerBackend, public ModularGraphicsBackend, Common::EventSource {
public:
	OSystem_Zenix() { _fsFactory = new POSIXFilesystemFactory(); }
	~OSystem_Zenix() override {                 /* (the mixer holds a lock, and the base deletes the locks first) */
		delete _mixerManager;
		_mixerManager = 0;
	}

	void initBackend() override {
		ConfMan.registerDefault("fullscreen", false);
		ConfMan.registerDefault("aspect_ratio", false);
		_mutexManager = new ZenixMutexManager();
		_timerManager = new DefaultTimerManager();
		_eventManager = new DefaultEventManager(this);
		_savefileManager = new DefaultSaveFileManager(dir(".local/share/scummvm/saves"));
		_graphicsManager = new ZenixGraphicsManager();
		_mixerManager = new ZenixMixerManager();
		_mixerManager->init();
		BaseBackend::initBackend();
	}
	void work() {                               /* timers and sound, unless a lock is held or this runs already */
		static bool in;
		if (in || held || !_mixerManager)
			return;
		in = true;
		((DefaultTimerManager *)_timerManager)->checkTimers();
		((ZenixMixerManager *)_mixerManager)->feed();
		in = false;
	}
	uint32 getMillis(bool) override {
		work();
		return zp_ms();
	}
	void delayMillis(uint ms) override {
		uint32 end = zp_ms() + ms;
		do {
			work();
			int32 left = end - zp_ms();
			if (left <= 0)
				break;
			zp_sleep(MIN<int32>(left, 20));
		} while (true);
	}
	bool pollEvent(Common::Event &e) override;
	void getTimeAndDate(TimeDate &td, bool) const override {
		time_t t = time(0);
		struct tm *m = localtime(&t);
		td.tm_sec = m->tm_sec, td.tm_min = m->tm_min, td.tm_hour = m->tm_hour;
		td.tm_mday = m->tm_mday, td.tm_mon = m->tm_mon, td.tm_year = m->tm_year, td.tm_wday = m->tm_wday;
	}
	void quit() override { leave(0); }
	void fatalError() override { leave(1); }
	void logMessage(LogMessageType::Type type, const char *s) override {
		FILE *f = type == LogMessageType::kInfo || type == LogMessageType::kDebug ? stdout : stderr;
		fputs(s, f);
		fflush(f);
	}
	void addSysArchivesToSearchSet(Common::SearchSet &s, int priority) override {
		s.add("zenix", new Common::FSDirectory("/usr/share/scummvm", 1), priority);
	}
	Common::String getDefaultConfigFileName() override { return dir(".config/scummvm") + "/scummvm.ini"; }

private:
	static void leave(int status) {
		zp_sound_close();
		zp_close();
		exit(status);
	}
	static Common::String dir(const char *under) {          /* a folder in the home folder, made if it is not there */
		const char *home = getenv("HOME");
		Common::String p = home && *home ? home : "/tmp";
		if (p.lastChar() != '/')
			p += '/';
		for (const char *s = under; ; s++)
			if (!*s || *s == '/') {
				mkdir((p + Common::String(under, s - under)).c_str(), 0755);
				if (!*s)
					return p + under;
			}
	}
	ZenixGraphicsManager *gfx() { return (ZenixGraphicsManager *)_graphicsManager; }
	Common::KeyState _keys[128];            /* what each key was when it went down */
};

static Common::KeyState keyOf(const zpev &z) {
	using namespace Common;
	static const struct { byte raw; uint16 key, ascii; } special[] = {
		{ 0x40, KEYCODE_SPACE, ' ' }, { 0x41, KEYCODE_BACKSPACE, 8 }, { 0x42, KEYCODE_TAB, 9 }, { 0x43, KEYCODE_KP_ENTER, 13 },
		{ 0x44, KEYCODE_RETURN, 13 }, { 0x45, KEYCODE_ESCAPE, 27 }, { 0x46, KEYCODE_DELETE, 0 }, { 0x47, KEYCODE_INSERT, 0 },
		{ 0x48, KEYCODE_PAGEUP, 0 }, { 0x49, KEYCODE_PAGEDOWN, 0 }, { 0x4B, KEYCODE_F11, ASCII_F11 }, { 0x4C, KEYCODE_UP, 0 },
		{ 0x4D, KEYCODE_DOWN, 0 }, { 0x4E, KEYCODE_RIGHT, 0 }, { 0x4F, KEYCODE_LEFT, 0 }, { 0x5F, KEYCODE_HELP, 0 },
		{ 0x60, KEYCODE_LSHIFT, 0 }, { 0x61, KEYCODE_RSHIFT, 0 }, { 0x62, KEYCODE_CAPSLOCK, 0 }, { 0x63, KEYCODE_LCTRL, 0 },
		{ 0x64, KEYCODE_LALT, 0 }, { 0x65, KEYCODE_RALT, 0 }, { 0x66, KEYCODE_LMETA, 0 }, { 0x67, KEYCODE_RMETA, 0 },
		{ 0x6F, KEYCODE_F12, ASCII_F12 }, { 0x70, KEYCODE_HOME, 0 }, { 0x71, KEYCODE_END, 0 },
		{ 0x0F, KEYCODE_KP0, '0' }, { 0x1D, KEYCODE_KP1, '1' }, { 0x1E, KEYCODE_KP2, '2' }, { 0x1F, KEYCODE_KP3, '3' },
		{ 0x2D, KEYCODE_KP4, '4' }, { 0x2E, KEYCODE_KP5, '5' }, { 0x2F, KEYCODE_KP6, '6' }, { 0x3D, KEYCODE_KP7, '7' },
		{ 0x3E, KEYCODE_KP8, '8' }, { 0x3F, KEYCODE_KP9, '9' }, { 0x3C, KEYCODE_KP_PERIOD, '.' }, { 0x4A, KEYCODE_KP_MINUS, '-' },
		{ 0x5E, KEYCODE_KP_PLUS, '+' }, { 0x5D, KEYCODE_KP_MULTIPLY, '*' }, { 0x5C, KEYCODE_KP_DIVIDE, '/' } };
	/* the letters' places, for a key pressed together with Ctrl or Alt, whose character is another */
	static const char rows[] = "`1234567890-=\\ 0qwertyuiop[] 123asdfghjkl;'  456<zxcvbnm,./ .789";
	byte flags = (z.shift ? KBD_SHIFT : 0) | (z.ctrl ? KBD_CTRL : 0) | (z.alt ? KBD_ALT : 0) | (z.amiga ? KBD_META : 0) |
		(z.caps ? KBD_CAPS : 0);
	for (uint i = 0; i < ARRAYSIZE(special); i++)
		if (special[i].raw == z.code)
			return KeyState((KeyCode)special[i].key, special[i].ascii, flags);
	if (z.code >= 0x50 && z.code <= 0x59)
		return KeyState((KeyCode)(KEYCODE_F1 + z.code - 0x50), ASCII_F1 + z.code - 0x50, flags);
	int c = z.ch;
	if (z.ctrl || z.alt || c < 32)
		c = z.code < sizeof rows - 1 ? rows[z.code] : 0;
	int k = c >= 'A' && c <= 'Z' ? c + 32 : c;
	return KeyState((KeyCode)(k < 128 ? k : 0), c < 256 ? c : 0, flags);
}

bool OSystem_Zenix::pollEvent(Common::Event &e) {
	zpev z;
	int r;
	bool again = false;                     /* (several exposes at once: drawn once) */
	work();
	while ((r = zp_event(&z)) > 0) {
		switch (z.type) {
		case ZP_KEY:
			if (z.code == 0x7A || z.code == 0x7B) {         /* the wheel */
				if (z.up)
					break;
				e.type = z.code == 0x7A ? Common::EVENT_WHEELUP : Common::EVENT_WHEELDOWN;
				e.mouse = Common::Point(z.x, z.y);
				return true;
			}
			if (z.code == 0x44 && z.alt && !z.up) {         /* Alt+Return: between a window and a screen */
				_keys[z.code] = Common::KeyState();
				if (!z.repeat) {
					gfx()->toggle();
					gfx()->redraw();
					again = true;
				}
				break;
			}
			if (!z.up)
				_keys[z.code] = keyOf(z);
			e.type = z.up ? Common::EVENT_KEYUP : Common::EVENT_KEYDOWN;
			e.kbd = _keys[z.code];
			e.kbd.flags = keyOf(z).flags;           /* (Shift may have been let go since it went down) */
			e.kbdRepeat = z.repeat;
			if (e.kbd.keycode == Common::KEYCODE_INVALID && !e.kbd.ascii)
				break;
			return true;
		case ZP_BUTTON:
			gfx()->moved(z.x, z.y);
			e.type = z.code == 1 ? (z.up ? Common::EVENT_LBUTTONUP : Common::EVENT_LBUTTONDOWN) :
				z.code == 2 ? (z.up ? Common::EVENT_RBUTTONUP : Common::EVENT_RBUTTONDOWN) :
				(z.up ? Common::EVENT_MBUTTONUP : Common::EVENT_MBUTTONDOWN);
			e.mouse = Common::Point(z.x, z.y);
			return true;
		case ZP_MOTION:
			gfx()->moved(z.x, z.y);
			e.type = Common::EVENT_MOUSEMOVE;
			e.mouse = Common::Point(z.x, z.y);
			return true;
		case ZP_REDRAW:
			gfx()->redraw();
			again = true;
			break;
		case ZP_CLOSE:
			e.type = Common::EVENT_QUIT;
			return true;
		}
	}
	if (again)
		gfx()->updateScreen();
	static bool told;
	if (r < 0 && !told) {                   /* the desktop ended: so does the game (said once: a game reads until there is no more) */
		told = true;
		e.type = Common::EVENT_QUIT;
		return true;
	}
	return false;
}

int main(int argc, char *argv[]) {
	g_system = new OSystem_Zenix();
	int r = scummvm_main(argc, argv);
	zp_sound_close();
	zp_close();
	g_system->destroy();
	return r;
}
