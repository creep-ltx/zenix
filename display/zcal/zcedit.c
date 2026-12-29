/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-calendar's event window (DESIGN D80, docs/d80-calendar.md 5-6): title, all day, start and end in the clock's
 * zone, a simple repeat, place, notes and the calendar; Save writes the event's file through net/cal/ical.c (only the
 * properties changed are written again, every other line kept), Delete removes it or, for one day of a repeating
 * event, adds an EXDATE. A synced calendar is synced after a change (calsync -Z -o FOLDER). */
#include "zcal.h"

static struct zt_win *ew;
static struct zt_w *f_title, *f_all, *f_sdate, *f_stime, *f_edate, *f_etime, *f_place, *f_notes, *f_rep, *f_cal, *ebar;
static struct zt_w *b_del, *b_save, *l_custom, *l_ro;
static char b_title[256], b_sdate[16], b_stime[16], b_edate[16], b_etime[16], b_place[256], b_notes[2060], calbtn[96];
static int e_ev = -1, e_ro;
static char e_name[64], e_fold[80], e_fold0[80];   /* the file and its calendar's folder (names: a sync may read the
                                                    * store again while the window is open), the calendar chosen */
static int cidx(const char *folder)
{
    for (int i = 0; i < zk_ncal; i++) if (!strcmp(zk_cal[i].folder, folder)) return i;
    return -1;
}
static long e_eday, e_essec;
static struct cal_ev orig;
static int asking;                      /* the delete question is shown (Del again: yes) */
static int o_all;
static long o_sday, o_ssec, o_eday, o_esec;
int zk_edit_open(void) { return ew != 0; }

static void setf(struct zt_w *w, char *buf, int cap, const char *v)
{
    snprintf(buf, (u32)cap, "%s", v);
    w->len = w->cur = (unsigned short)strlen(buf);
    w->top = 0;
}
static void notes_to_field(char *o, int cap, const char *s)   /* a line break shown as \n, a backslash as \\ */
{
    int n = 0;
    for (; *s && n < cap - 3; s++) {
        if (*s == '\n') { o[n++] = '\\'; o[n++] = 'n'; }
        else if (*s == '\\') { o[n++] = '\\'; o[n++] = '\\'; }
        else o[n++] = *s;
    }
    o[n] = 0;
}
static void notes_from_field(char *o, int cap, const char *s)
{
    int n = 0;
    for (; *s && n < cap - 1; s++) {
        if (*s == '\\' && (s[1] == 'n' || s[1] == 'N')) { o[n++] = '\n'; s++; }
        else if (*s == '\\' && s[1] == '\\') { o[n++] = '\\'; s++; }
        else o[n++] = *s;
    }
    o[n] = 0;
}
static void close_ed(void)
{
    asking = 0;
    if (ew) zt_close(ew);
    ew = 0;
    e_ev = -1;
}
static void e_closed(struct zt_win *z) { (void)z; ew = 0; e_ev = -1; zk_vsay("event window closed"); }
static void e_cancel(struct zt_w *w) { (void)w; zk_vsay("event window cancelled"); close_ed(); }
static void times_shown(void)
{
    int all = f_all->value;
    if (all) { f_stime->flags |= ZWF_HIDE; f_etime->flags |= ZWF_HIDE; }
    else { f_stime->flags &= ~ZWF_HIDE; f_etime->flags &= ~ZWF_HIDE; }
    if (ew) zt_relayout(ew);
}
static void e_all(struct zt_w *w) { (void)w; times_shown(); }
static void cal_text(void)
{
    int c = cidx(e_fold), a = 0;
    while (c >= 0 && zk_cal[c].synced && !zk_cal[c].sub && e_fold[a] && e_fold[a] != '-') a++;
    if (c >= 0 && a && e_fold[a] == '-')       /* a server's calendar: its account named too ("Personal (cloud)") */
        snprintf(calbtn, sizeof calbtn, "%s (%.*s)", zk_cal[c].name, a, e_fold);
    else snprintf(calbtn, sizeof calbtn, "%s", c >= 0 ? zk_cal[c].name : "(none)");
    zt_settext(f_cal, calbtn);
}
static void e_nextcal(struct zt_w *w)    /* the next writable calendar */
{
    (void)w;
    if (e_ro || !zk_ncal) return;
    int cur = cidx(e_fold);
    for (int k = 1; k <= zk_ncal; k++) {
        int c = ((cur < 0 ? 0 : cur) + k) % zk_ncal;
        if (zk_writable(c)) { snprintf(e_fold, sizeof e_fold, "%s", zk_cal[c].folder); break; }
    }
    cal_text();
}
static int urandom(unsigned char *b, int n)
{
    int fd = sys_open("/dev/urandom", O_RDONLY), k = fd >= 0 ? sys_read(fd, b, (u32)n) : -1;
    if (fd >= 0) sys_close(fd);
    if (k == n) return 0;
    u32 t = sys_hrtime() ^ sys_time() ^ (u32)sys_getpid() << 16;   /* (no random device: the time, the pid) */
    for (int i = 0; i < n; i++) { t = t * 1103515245u + 12345u; b[i] = (unsigned char)(t >> 16); }
    return 0;
}
static int write_file(int cal, const char *name, const char *t, u32 n)
{
    char p[ZPATH_MAX], q[ZPATH_MAX];
    zk_path(p, sizeof p, cal, name);
    snprintf(q, sizeof q, "%s.new", p);
    sys_unlink(q);
    int fd = sys_open(q, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return fd;
    int w = sys_write(fd, t, n);
    sys_close(fd);
    if (w != (int)n) { sys_unlink(q); return w < 0 ? w : -EIO; }
    int r = sys_rename(q, p);
    if (r < 0) sys_unlink(q);
    return r;
}
static void after_change(const char *f1, const char *f2)   /* (names: the store is read again first) */
{
    char a[80], b[80];
    snprintf(a, sizeof a, "%s", f1 ? f1 : "");
    snprintf(b, sizeof b, "%s", f2 ? f2 : "");
    zk_reload();
    int c = cidx(a), c2 = cidx(b);
    if (c >= 0 && zk_cal[c].synced) zk_sync(zk_cal[c].folder, 0, 0, 0);
    if (c2 >= 0 && c2 != c && zk_cal[c2].synced) zk_sync(zk_cal[c2].folder, 0, 0, 0);
}
static void bad(const char *m) { zt_info(ebar, ZTI_ERROR, m, 0, 0, 0); zk_vsay("event window: %s", m); }

static void e_save(struct zt_w *w)
{
    (void)w;
    if (e_ro || !ew) return;
    int e_cal = cidx(e_fold), e_cal0 = e_ev < 0 ? e_cal : cidx(e_fold0);
    if (!zk_writable(e_cal)) { bad("Choose a calendar that can be written"); return; }
    if (e_cal0 < 0) { bad("The event's calendar is gone"); return; }
    long sday, eday, ssec = 0, esec = 0;
    int all = f_all->value;
    if (!b_title[0]) { bad("Give the event a title"); return; }
    if (zk_dparse(b_sdate, &sday) < 0) { bad("The start is not a date (YYYY-MM-DD)"); return; }
    if (zk_dparse(b_edate, &eday) < 0) { bad("The end is not a date (YYYY-MM-DD)"); return; }
    if (!all && zk_tparse(b_stime, &ssec) < 0) { bad("The start is not a time (10:00)"); return; }
    if (!all && zk_tparse(b_etime, &esec) < 0) { bad("The end is not a time (11:30)"); return; }
    if (all ? eday < sday : (eday * 86400 + esec < sday * 86400 + ssec)) { bad("The end is before the start"); return; }
    static char notes[2060];
    notes_from_field(notes, sizeof notes, b_notes);
    for (const char *p = b_title; *p; p++) if ((unsigned char)*p < 32) { bad("The title may not hold control characters"); return; }
    struct cal_edit ed;
    memset(&ed, 0, sizeof ed);
    ed.summary = b_title;
    ed.location = b_place;
    ed.notes = notes;
    ed.allday = all;
    ed.sday = sday;
    ed.ssec = ssec;
    ed.eday = eday;
    ed.esec = esec;
    ed.freq = f_rep->value;
    ed.tzname = zk_clock.tzname;
    ed.tz = &zk_clock.tz;
    ed.now = (zc_t)sys_time();
    int fresh = e_ev < 0;
    if (fresh) ed.what = CE_SUMMARY | CE_LOCATION | CE_NOTES | CE_TIME | CE_RRULE;
    else {
        if (strcmp(b_title, orig.summary) && !orig.summary_cut) ed.what |= CE_SUMMARY;
        if (strcmp(b_place, orig.location) && !orig.location_cut) ed.what |= CE_LOCATION;
        if (strcmp(notes, orig.notes) && !orig.notes_cut) ed.what |= CE_NOTES;
        if (all != o_all || sday != o_sday || eday != o_eday || (!all && (ssec != o_ssec || esec != o_esec))) ed.what |= CE_TIME;
        if (ed.freq != orig.freq) ed.what |= CE_RRULE;
    }
    if (!fresh && !ed.what && e_cal == e_cal0) { zk_vsay("event unchanged"); close_ed(); return; }
    char name[80], uid[64];
    u32 len = 0, n;
    char *t = 0, *out;
    if (fresh) {
        unsigned char r[16];
        urandom(r, sizeof r);
        ical_uid(uid, r);
        ical_fname(name, sizeof name, uid);
        out = ical_edit(0, 0, uid, &ed, &n);
    } else {
        char p[ZPATH_MAX];
        snprintf(name, sizeof name, "%s", e_name);
        zk_path(p, sizeof p, e_cal0, name);
        t = zslurp(p, CAL_EVMAX, &len);
        if (!t) { bad("The event's file could not be read again"); return; }
        out = ical_edit(t, len, 0, &ed, &n);
        free(t);
    }
    if (!out) { bad("Out of memory, or the file holds no event"); return; }
    if (!fresh && e_cal != e_cal0) {    /* moved to another calendar: written there, taken out here */
        char p[ZPATH_MAX];
        struct ustat st;
        zk_path(p, sizeof p, e_cal, name);
        if (sys_stat(p, &st) == 0) { free(out); bad("That calendar has an event of this name already"); return; }
    }
    int r = write_file(e_cal, name, out, n);
    free(out);
    if (r < 0) { char m[120]; snprintf(m, sizeof m, "Could not be saved: %s", zstrerror(r) ? zstrerror(r) : "write error"); bad(m); return; }
    if (!fresh && e_cal != e_cal0) {
        char p[ZPATH_MAX];
        zk_path(p, sizeof p, e_cal0, name);
        sys_unlink(p);
    }
    zk_vsay("event saved: %s in %s (%s%s%s%s%s)", name, zk_cal[e_cal].folder, fresh ? "new" : "changed",
            ed.what & CE_TIME ? ", times" : "", ed.what & CE_RRULE ? ", repeat" : "", ed.what & CE_LOCATION ? ", place" : "",
            e_cal != e_cal0 && !fresh ? ", moved" : "");
    char f1[80], f2[80];
    snprintf(f1, sizeof f1, "%s", zk_cal[e_cal].folder);
    snprintf(f2, sizeof f2, "%s", fresh ? "" : zk_cal[e_cal0].folder);
    close_ed();
    after_change(f1, f2);
    zk_say(ZTI_OK, fresh ? "Event added" : "Event saved");
}

static void e_delete_answer(struct zt_w *w)
{
    int repeat = orig.rrule[0] != 0;
    int b = w ? w->value : 0;
    asking = 0;
    zt_info(ebar, ZTI_INFO, 0, 0, 0, 0);
    if (b < 0 || (repeat ? b == 2 : b == 1)) return;
    char p[ZPATH_MAX];
    int c = cidx(e_fold0);
    if (c < 0) { bad("The event's calendar is gone"); return; }
    zk_path(p, sizeof p, c, e_name);
    if (repeat && b == 1) {             /* only this day: an EXDATE */
        u32 len, n;
        char *t = zslurp(p, CAL_EVMAX, &len), *out;
        struct cal_edit ed;
        memset(&ed, 0, sizeof ed);
        ed.what = CE_EXDATE;
        ed.exday = e_eday;
        ed.exsec = e_essec;
        ed.now = (zc_t)sys_time();
        ed.tz = &zk_clock.tz;
        ed.tzname = zk_clock.tzname;
        out = t ? ical_edit(t, len, 0, &ed, &n) : 0;
        free(t);
        if (!out || write_file(c, e_name, out, n) < 0) { free(out); bad("Could not be changed"); return; }
        free(out);
        zk_vsay("event deleted on one day: %s (EXDATE %ld)", e_name, e_eday);
    } else {
        if (sys_unlink(p) < 0) { bad("Could not be deleted"); return; }
        zk_vsay("event deleted: %s", e_name);
    }
    char f1[80];
    snprintf(f1, sizeof f1, "%s", zk_cal[c].folder);
    close_ed();
    after_change(f1, 0);
    zk_say(ZTI_OK, "Deleted");
}
void zk_edit_delete(void)
{
    if (!ew || e_ev < 0 || e_ro) return;
    static const char *const two[2] = { "Delete", "Cancel" };
    static const char *const three[3] = { "Every one", "Only this day", "Cancel" };
    int repeat = orig.rrule[0] != 0;
    zt_info(ebar, ZTI_WARN, repeat ? "Delete every one of this repeating event (Del again), or only this day?" :
            "Delete this event? (Del again: yes)", repeat ? three : two, repeat ? 3 : 2, e_delete_answer);
    asking = 1;
    ew->focus = b_del;                  /* (so that Del again reaches the window's keys, not the title's field) */
    zt_draw(b_del);
    zk_vsay("event window: delete asked");
}
static void e_del(struct zt_w *w) { (void)w; zk_edit_delete(); }
static void ekey(struct zt_win *z, int code)
{
    (void)z;
    const struct kbind *b = keys_find(&zk_keys, code, 0);
    if (!b) return;
    if (b->act == A_SAVE) e_save(0);
    else if (b->act == A_CANCEL) e_cancel(0);
    else if (b->act == A_DELETE && e_ev >= 0 && asking) e_delete_answer(0);
    else if (b->act == A_DELETE && e_ev >= 0) zk_edit_delete();
}

static struct zt_w *row(struct zt_w *box, const char *label)
{
    struct zt_w *h = zt_add(box, zt_hbox());
    h->flags |= ZWF_FILL;
    struct zt_w *l = zt_add(h, zt_label(label));
    l->sw = (short)zt_px(22);
    return h;
}
static struct zt_w *field(struct zt_w *h, char *buf, int cap, int grow, int units)
{
    struct zt_w *f = zt_add(h, zt_field(buf, cap, e_save));
    if (grow) f->flags |= ZWF_GROW;
    f->sw = (short)zt_px(units);
    return f;
}
void zk_edit(int ev, long eday, long day, long sec, int allday)
{
    close_ed();
    e_ev = ev;
    e_eday = eday;
    memset(&orig, 0, sizeof orig);
    long sday = day, ssec = sec, edday = day, esec = sec + 3600;
    if (!allday && esec >= 86400) { esec = 86400 - 60; }
    int e_cal;
    if (ev >= 0 && ev < zk_st.n) {
        int f = zk_st.ev[ev].src;
        e_cal = zk_cal_of_file(f);
        if (e_cal < 0) return;
        snprintf(e_name, sizeof e_name, "%s", zk_file[f].name);
        snprintf(e_fold, sizeof e_fold, "%s", zk_cal[e_cal].folder);
        snprintf(e_fold0, sizeof e_fold0, "%s", e_fold);
        e_essec = zk_st.ev[ev].ssec;
        char p[ZPATH_MAX];
        zk_path(p, sizeof p, e_cal, e_name);
        u32 len;
        char *t = zslurp(p, CAL_EVMAX, &len);
        if (!t || ical_read(&orig, t, len) < 0) { free(t); zk_say(ZTI_ERROR, "The event's file could not be read: %s", p); e_ev = -1; return; }
        free(t);
        struct ics_span o;
        ics_first(&zk_st, &zk_clock.tz, ev, &o);
        allday = o.allday;
        if (allday) { sday = (long)o.a; edday = (long)o.b - 1; ssec = 9 * 3600; esec = 10 * 3600; }
        else {
            sday = zc_day(o.a);
            ssec = (long)(o.a - (zc_t)sday * 86400);
            edday = zc_day(o.b);
            esec = (long)(o.b - (zc_t)edday * 86400);
            if (o.b > o.a && esec == 0) { edday--; esec = 86400 - 60; }   /* (an end at midnight: 23:59 of the day before) */
        }
        e_ro = !zk_writable(e_cal);
    } else {
        e_ev = -1;
        e_cal = zk_defcal;
        e_name[0] = 0;
        snprintf(e_fold, sizeof e_fold, "%s", e_cal >= 0 ? zk_cal[e_cal].folder : "");
        snprintf(e_fold0, sizeof e_fold0, "%s", e_fold);
        e_ro = 0;
    }
    o_all = allday;
    o_sday = sday;
    o_ssec = ssec;
    o_eday = edday;
    o_esec = esec;
    struct zt_w *root = zt_vbox();
    zt_add(root, zt_head(e_ev < 0 ? "New event" : e_ro ? "Event" : "Change the event"));
    l_ro = zt_add(root, zt_label("A read-only calendar (a subscription, or the server allows no changes): nothing can be changed here."));
    l_ro->flags |= ZWF_DIM | ZWF_SMALL;
    if (!e_ro) l_ro->flags |= ZWF_HIDE;
    ebar = zt_add(root, zt_infobar());
    ebar->flags |= ZWF_FILL;
    struct zt_w *g = zt_add(root, zt_group());
    g->flags |= ZWF_FILL;
    f_title = field(row(g, "Title"), b_title, sizeof b_title, 1, 70);
    f_all = zt_add(g, zt_check("All day", allday, e_all));
    struct zt_w *h = row(g, "Starts");
    f_sdate = field(h, b_sdate, sizeof b_sdate, 0, 26);
    f_stime = field(h, b_stime, sizeof b_stime, 0, 18);
    h = row(g, "Ends");
    f_edate = field(h, b_edate, sizeof b_edate, 0, 26);
    f_etime = field(h, b_etime, sizeof b_etime, 0, 18);
    h = row(g, "Repeat");
    static const char *const reps[5] = { "None", "Daily", "Weekly", "Monthly", "Yearly" };
    f_rep = zt_add(h, zt_segment(reps, 5, orig.freq, 0));
    l_custom = zt_add(g, zt_label("A repeat rule of its own: kept unless you change the repeat."));
    l_custom->flags |= ZWF_DIM | ZWF_SMALL;
    if (!orig.custom) l_custom->flags |= ZWF_HIDE;
    f_place = field(row(g, "Place"), b_place, sizeof b_place, 1, 70);
    f_notes = field(row(g, "Notes"), b_notes, sizeof b_notes, 1, 70);
    h = row(g, "Calendar");
    f_cal = zt_add(h, zt_button("", e_nextcal));
    struct zt_w *bb = zt_add(root, zt_hbox());
    bb->flags |= ZWF_FILL;
    b_del = zt_add(bb, zt_button("Delete", e_del));
    if (e_ev < 0 || e_ro) b_del->flags |= ZWF_HIDE;
    zt_add(bb, zt_space());
    zt_add(bb, zt_button(e_ro ? "Close" : "Cancel", e_cancel));
    b_save = zt_add(bb, zt_button("Save", e_save));
    b_save->flags |= ZWF_DEFAULT;
    if (e_ro) b_save->flags |= ZWF_HIDE;
    char d[16], t[16];
    setf(f_title, b_title, sizeof b_title, orig.summary);
    zk_dtext(d, sizeof d, sday);
    setf(f_sdate, b_sdate, sizeof b_sdate, d);
    zk_dtext(d, sizeof d, edday);
    setf(f_edate, b_edate, sizeof b_edate, d);
    zk_ttext(t, sizeof t, ssec);
    setf(f_stime, b_stime, sizeof b_stime, t);
    zk_ttext(t, sizeof t, esec);
    setf(f_etime, b_etime, sizeof b_etime, t);
    setf(f_place, b_place, sizeof b_place, orig.location);
    notes_to_field(b_notes, sizeof b_notes, orig.notes);
    setf(f_notes, b_notes, sizeof b_notes, b_notes);
    if (allday) { f_stime->flags |= ZWF_HIDE; f_etime->flags |= ZWF_HIDE; }
    if (e_ro) {
        struct zt_w *ws[] = { f_title, f_all, f_sdate, f_stime, f_edate, f_etime, f_rep, f_place, f_notes, f_cal };
        for (unsigned i = 0; i < sizeof ws / sizeof *ws; i++) zt_enable(ws[i], 0);
    }
    if (orig.summary_cut || orig.location_cut || orig.notes_cut) {     /* (only the beginning is here: written back it would lose the rest) */
        if (orig.summary_cut) zt_enable(f_title, 0);
        if (orig.location_cut) zt_enable(f_place, 0);
        if (orig.notes_cut) zt_enable(f_notes, 0);
        zt_info(ebar, ZTI_INFO, orig.summary_cut || orig.location_cut ?
                "A grey field's text is longer than fits here: its beginning is shown, and it stays as it is." :
                "The notes are longer than fits here: their beginning is shown, and they stay as they are.", 0, 0, 0);
    }
    calbtn[0] = 0;
    f_cal->text = calbtn;
    cal_text();
    ew = zt_window(e_ev < 0 ? "New event" : "Event", root, zt_px(140), 0);
    if (!ew) { zk_say(ZTI_ERROR, "%s", zwhy("no window")); return; }
    ew->close = e_closed;
    ew->key = ekey;
    ew->focus = orig.summary_cut ? f_sdate : f_title;
    zk_vsay("event window: %s, %s %s, %s, calendar %s%s", e_ev < 0 ? "new" : "open", b_sdate, allday ? "all day" : b_stime,
            b_title[0] ? b_title : "(no title)", e_fold[0] ? e_fold : "-", e_ro ? " (read-only)" : "");
}
