/* SPDX-License-Identifier: GPL-2.0-only */
/* zenith-mail's account form (DESIGN D77 4): the first start, or the menu's Account. Name, address, password with
 * "Remember the password", and the servers guessed from the address as it is typed (net/mail's mail_guess) until the
 * user changes them. Saved into mail's own settings file (~/.config/mail/config, shared with the terminal's mail):
 * imap, tls, user, smtp, smtp_tls, from set, the ports taken out (the defaults follow TLS), every other line kept;
 * no password is written there (it goes to the keyring once the server took it). */
#include "zmail.h"

char zm_form_pw[256];
int zm_form_remember = 1;
static struct zt_win *fw;
static struct zt_w *fname, *faddr, *fpw, *frem, *fimap, *fsmtp, *fuser, *fbar;
static char bname[80], baddr[120], bpw[256], bimap[120], bsmtp[120], buser[120];
static char gimap[120], gsmtp[120], guser[120], laddr[120];     /* the last guess (a field still holding it follows) */
static void (*fdone)(int);

static void setf(struct zt_w *w, char *buf, int cap, const char *v)
{
    snprintf(buf, (u32)cap, "%s", v);
    w->len = w->cur = (unsigned short)strlen(buf);
    w->top = 0;
    zt_draw(w);
}
static void wipe(char *p, u32 n) { volatile char *v = p; while (n--) *v++ = 0; }

int zm_form_tick(void)                  /* (zm_step) the servers follow the address */
{
    if (!fw) return 0;
    if (!strcmp(baddr, laddr)) return 1;
    snprintf(laddr, sizeof laddr, "%s", baddr);
    char im[120], sm[120];
    mail_guess(baddr, im, sizeof im, sm, sizeof sm);
    if (!zm_cf.pop && !strcmp(bimap, gimap)) setf(fimap, bimap, sizeof bimap, im);
    if (!strcmp(bsmtp, gsmtp)) setf(fsmtp, bsmtp, sizeof bsmtp, sm);
    if (!strcmp(buser, guser)) setf(fuser, buser, sizeof buser, baddr);
    snprintf(gimap, sizeof gimap, "%s", im);
    snprintf(gsmtp, sizeof gsmtp, "%s", sm);
    snprintf(guser, sizeof guser, "%s", baddr);
    return 1;
}

static void finish(int saved)
{
    wipe(bpw, sizeof bpw);
    if (fw) zt_close(fw);
    fw = 0;
    void (*d)(int) = fdone;
    fdone = 0;
    if (d) d(saved);
}
static void f_cancel(struct zt_w *w) { (void)w; zm_vsay("account form cancelled"); finish(0); }
static void f_closed(struct zt_win *z) { (void)z; f_cancel(0); }

static int host_ok(const char *h)
{
    if (!*h || strlen(h) > 100) return 0;
    for (; *h; h++)
        if (!((*h >= 'a' && *h <= 'z') || (*h >= 'A' && *h <= 'Z') || (*h >= '0' && *h <= '9') || *h == '.' || *h == '-' || *h == ':')) return 0;
    return 1;
}
static int split_port(const char *s, char *host, int cap, char *port)
{
    const char *c = strchr(s, ':');
    snprintf(host, (u32)cap, "%.*s", c ? (int)(c - s) : (int)strlen(s), s);
    if (!c) return 0;
    int p = atoi(c + 1);
    if (p < 1 || p > 65535 || strchr(c + 1, ':')) return -1;
    snprintf(port, 8, "%d", p);
    return 0;
}
static void f_save(struct zt_w *w)
{
    (void)w;
    struct maddr a[1];
    char ab[200], err[120];
    if (addr_parse(baddr, a, 1, ab, sizeof ab, err, sizeof err) != 1) { zt_info(fbar, ZTI_ERROR, "The address is not right (name@example.com)", 0, 0, 0); return; }
    if (!host_ok(bimap) || !host_ok(bsmtp)) { zt_info(fbar, ZTI_ERROR, "A server's name is missing or has odd characters", 0, 0, 0); return; }
    for (const char *p = bname; *p; p++)
        if ((unsigned char)*p < 32 || *p == '<' || *p == '>' || *p == '"') { zt_info(fbar, ZTI_ERROR, "The name may not hold < > or \"", 0, 0, 0); return; }
    char from[260];
    if (bname[0]) snprintf(from, sizeof from, "\"%s\" <%s>", bname, a[0].addr);
    else snprintf(from, sizeof from, "%s", a[0].addr);
    /* mail's file: these set, the ports taken out, the rest kept; the folder of mode 700, the file 600 */
    static const char *const key[] = { "imap", "pop", "tls", "port", "user", "smtp", "smtp_tls", "smtp_port", "from" };
    /* a server may carry its port (HOST:PORT); else the port follows TLS */
    char ih[120], sh[120], ip[8] = "", sp[8] = "";
    if (split_port(bimap, ih, sizeof ih, ip) < 0 || split_port(bsmtp, sh, sizeof sh, sp) < 0) {
        zt_info(fbar, ZTI_ERROR, "A port is 1-65535 (server:port)", 0, 0, 0);
        return;
    }
    /* a server left as it was keeps its TLS and port; another one: TLS from the start, or STARTTLS on its port (143, 110;
     * sending 587, and "on" for 465). A POP3 account stays one */
    static const char *const tlsw[] = { "off", "on", "starttls" };
    const char *was = zm_cf.pop ? zm_cf.pop : zm_cf.imap;
    int plain = zm_cf.pop ? 110 : 143, tls = atoi(ip) == plain ? TLS_STARTTLS : TLS_ON;
    int stls = atoi(sp) == 465 ? TLS_ON : TLS_STARTTLS;
    if (was && !strcmp(was, ih) && zm_cf.port == (ip[0] ? atoi(ip) : zm_cf.pop ? 995 : 993)) {
        tls = zm_cf.tls;
        snprintf(ip, sizeof ip, "%d", zm_cf.port);
    }
    if (zm_cf.smtp && !strcmp(zm_cf.smtp, sh) && zm_cf.smtp_port == (sp[0] ? atoi(sp) : 587)) {
        stls = zm_cf.smtp_tls;
        snprintf(sp, sizeof sp, "%d", zm_cf.smtp_port);
    }
    if (tls == TLS_ON && atoi(ip) == (zm_cf.pop ? 995 : 993)) ip[0] = 0;      /* (the usual ports are not written) */
    if (stls == TLS_STARTTLS && atoi(sp) == 587) sp[0] = 0;
    const char *val[] = { zm_cf.pop ? 0 : ih, zm_cf.pop ? ih : 0, tlsw[tls], ip[0] ? ip : 0, buser[0] ? buser : a[0].addr, sh,
                          tlsw[stls], sp[0] ? sp : 0, from };
    char *old = zslurp(zm_cfgpath, MAIL_CONFMAX, 0);
    char *t = mail_cfg_set(old ? old : "# mail's and zenith-mail's settings (docs/man/mail.txt)\n", key, val, 9);
    free(old);
    if (!t) { zt_info(fbar, ZTI_ERROR, "Out of memory", 0, 0, 0); return; }
    char dir[ZPATH_MAX], tmp[ZPATH_MAX];
    snprintf(dir, sizeof dir, "%s", zm_cfgpath);
    char *sl = strrchr(dir, '/');
    if (sl && sl != dir) {
        *sl = 0;
        char *c = strrchr(dir, '/');      /* ~/.config, then ~/.config/mail */
        if (c && c != dir) { *c = 0; sys_mkdir(dir); *c = '/'; }
        sys_mkdir(dir);
        sys_chmod(dir, 0700);
    }
    snprintf(tmp, sizeof tmp, "%s.new", zm_cfgpath);
    sys_unlink(tmp);
    int fd = sys_open(tmp, O_WRONLY | O_CREAT | O_EXCL);
    int n = (int)strlen(t), wr = -1;
    if (fd >= 0) {
        sys_chmod(tmp, 0600);
        wr = sys_write(fd, t, (u32)n);
        sys_close(fd);
    }
    free(t);
    if (wr != n || sys_rename(tmp, zm_cfgpath) < 0) {
        sys_unlink(tmp);
        char m[200];
        snprintf(m, sizeof m, "%s: %s", zm_cfgpath, zwhy("cannot write"));
        zt_info(fbar, ZTI_ERROR, m, 0, 0, 0);
        return;
    }
    zm_vsay("account saved: imap %s, smtp %s, user %s", bimap, bsmtp, buser[0] ? buser : a[0].addr);
    snprintf(zm_form_pw, sizeof zm_form_pw, "%s", bpw);
    zm_form_remember = frem->value;
    finish(1);
}

static struct zt_w *row(struct zt_w *box, const char *label, char *buf, int cap)
{
    struct zt_w *h = zt_add(box, zt_hbox());
    h->flags |= ZWF_FILL;
    struct zt_w *l = zt_add(h, zt_label(label));
    l->sw = (short)zt_px(28);
    struct zt_w *f = zt_add(h, zt_field(buf, cap, f_save));    /* (Return saves) */
    f->flags |= ZWF_GROW;
    f->sw = (short)zt_px(60);
    return f;
}

void zm_form_open(void (*done)(int saved))
{
    if (fw) return;
    fdone = done;
    /* an existing account fills the form */
    bname[0] = baddr[0] = bpw[0] = bimap[0] = bsmtp[0] = buser[0] = 0;
    gimap[0] = gsmtp[0] = guser[0] = laddr[0] = 0;
    if (zm_cf.from) {
        struct maddr a[1];
        char ab[300], err[80];
        if (addr_parse(zm_cf.from, a, 1, ab, sizeof ab, err, sizeof err) == 1) {
            snprintf(baddr, sizeof baddr, "%s", a[0].addr);
            snprintf(bname, sizeof bname, "%s", a[0].name ? a[0].name : "");
        }
        snprintf(laddr, sizeof laddr, "%s", baddr);
    }
    if (zm_cf.imap) snprintf(bimap, sizeof bimap, zm_cf.port != 993 ? "%s:%d" : "%s", zm_cf.imap, zm_cf.port);
    if (zm_cf.pop) snprintf(bimap, sizeof bimap, zm_cf.port != 995 ? "%s:%d" : "%s", zm_cf.pop, zm_cf.port);
    if (zm_cf.smtp) snprintf(bsmtp, sizeof bsmtp, zm_cf.smtp_port != 587 ? "%s:%d" : "%s", zm_cf.smtp, zm_cf.smtp_port);
    if (zm_cf.user) snprintf(buser, sizeof buser, "%s", zm_cf.user);
    struct zt_w *root = zt_vbox();
    zt_add(root, zt_head(zm_cf.imap || zm_cf.pop ? "Your mail account" : "Welcome to Mail"));
    struct zt_w *l = zt_add(root, zt_label("Your name and address, as others will see them, and your password."));
    l->flags |= ZWF_DIM;
    fbar = zt_add(root, zt_infobar());
    fbar->flags |= ZWF_FILL;
    struct zt_w *g = zt_add(root, zt_group());
    g->flags |= ZWF_FILL;
    fname = row(g, "Name", bname, sizeof bname);
    faddr = row(g, "Address", baddr, sizeof baddr);
    fpw = row(g, "Password", bpw, sizeof bpw);
    zt_secret(fpw, 1);
    frem = zt_add(g, zt_check("Remember the password (in your keyring)", 1, 0));
    zt_add(root, zt_head("Servers"));
    l = zt_add(root, zt_label("Guessed from your address: change them if your provider says otherwise."));
    l->flags |= ZWF_DIM;
    struct zt_w *g2 = zt_add(root, zt_group());
    g2->flags |= ZWF_FILL;
    fimap = row(g2, zm_cf.pop ? "POP3 server" : "IMAP server", bimap, sizeof bimap);
    fsmtp = row(g2, "SMTP server", bsmtp, sizeof bsmtp);
    fuser = row(g2, "User name", buser, sizeof buser);
    l = zt_add(g2, zt_label(zm_cf.pop ? "POP3 over TLS (port 995); sending with STARTTLS (port 587) or TLS (server:465)."
                                    : "IMAP over TLS (port 993); sending with STARTTLS (port 587) or TLS (server:465)."));
    l->flags |= ZWF_DIM | ZWF_SMALL;
    struct zt_w *bb = zt_add(root, zt_hbox());
    bb->flags |= ZWF_FILL;
    zt_add(bb, zt_space());
    zt_add(bb, zt_button("Cancel", f_cancel));
    zt_add(bb, zt_button("Save", f_save))->flags |= ZWF_DEFAULT;
    snprintf(gimap, sizeof gimap, "%s", bimap);
    snprintf(gsmtp, sizeof gsmtp, "%s", bsmtp);
    snprintf(guser, sizeof guser, "%s", buser);
    if (!bimap[0]) laddr[0] = 1;        /* (the first tick guesses) */
    fname->len = fname->cur = (unsigned short)strlen(bname);
    faddr->len = faddr->cur = (unsigned short)strlen(baddr);
    fimap->len = fimap->cur = (unsigned short)strlen(bimap);
    fsmtp->len = fsmtp->cur = (unsigned short)strlen(bsmtp);
    fuser->len = fuser->cur = (unsigned short)strlen(buser);
    fw = zt_window("Mail account", root, zt_px(150), 0);
    if (!fw) { if (done) done(0); return; }
    fw->close = f_closed;
    fw->focus = bname[0] ? fpw : fname;
    zm_vsay("account form shown");
}
