/* SPDX-License-Identifier: GPL-2.0-only */
/* gmui: a MUI test program for ZINE's guest mode (DESIGN D57, docs/d57-zine-guest.md 17.3), built at test time
 * against OpenMUI's headers (tools/openmui-build.sh --prog; never shipped). One window at 40,30 with a Register group
 * of three pages: a Listview of 60 lines; a Scrollgroup using the window's border scrollers around a Virtgroup bigger
 * than the window; two String gadgets (the second digits only) in the TAB cycle. Buttons: Iconify (the application
 * iconified: MUI's AppIcon, workbench.library) and Quit. Every notification is printed as "gmui: WHAT VALUE" for the
 * test to compare. Written from MUI's documented attributes (MUI's autodocs and OpenMUI's own). */
#include <exec/types.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

struct Library *MUIMasterBase;
ULONG __stack = 16384;                  /* (libnix's start makes a stack this size: the examples' rule) */

enum { ID_ACTIVE = 1, ID_PAGE, ID_TOP, ID_LEFT, ID_STR1, ID_STR2, ID_ICON, ID_FOCUS, ID_BUTTON, ID_QUIT, ID_CLOSE };

static char lines[60][12];
static const char *src[61];
static const char *pages[] = { "List", "Virtual", "Strings", 0 };

static void say(const char *f, long v) { printf("gmui: "); printf(f, v); printf("\n"); fflush(stdout); }

int main(int argc, char **argv)
{
    Object *app, *win, *reg, *list, *virt, *s1, *s2, *icon, *quit, *bt[40];
    ULONG sigs = 0;
    long id, v = 0;
    int i;
    (void)argc, (void)argv;
    if (!(MUIMasterBase = OpenLibrary(MUIMASTER_NAME, 19))) {
        printf("gmui: no muimaster.library\n");
        return 20;
    }
    for (i = 0; i < 60; i++) {
        sprintf(lines[i], "line %02d", i + 1);
        src[i] = lines[i];
    }
    src[60] = 0;
    Object *cols = ColGroup(12), End;   /* (wider than the window: the bottom border scroller has room to move) */
    for (i = 0; i < 40; i++) {
        static char lab[40][6];
        sprintf(lab[i], "b%02d", i + 1);
        bt[i] = SimpleButton(lab[i]);
        DoMethod(cols, OM_ADDMEMBER, bt[i]);
    }
    app = ApplicationObject,
        MUIA_Application_Title, "gmui",
        MUIA_Application_Base, "GMUI",
        SubWindow, win = WindowObject,
            MUIA_Window_Title, "gmui",
            MUIA_Window_ID, MAKE_ID('G','M','U','I'),
            MUIA_Window_LeftEdge, 40, MUIA_Window_TopEdge, 30,
            MUIA_Window_Width, 360, MUIA_Window_Height, 170,
            MUIA_Window_UseRightBorderScroller, TRUE,
            MUIA_Window_UseBottomBorderScroller, TRUE,
            WindowContents, VGroup,
                Child, HGroup,
                    Child, icon = SimpleButton("Iconify"),
                    Child, quit = SimpleButton("Quit"),
                    End,
                Child, reg = RegisterGroup(pages),
                    Child, ListviewObject, MUIA_Listview_List, list = ListObject, ReadListFrame,
                        MUIA_List_SourceArray, src, End, End,
                    Child, ScrollgroupObject, MUIA_Scrollgroup_UseWinBorder, TRUE,
                        MUIA_Scrollgroup_Contents, virt = VirtgroupObject, VirtualFrame,
                            Child, cols, End, End,
                    Child, VGroup,
                        Child, s1 = StringObject, StringFrame, MUIA_String_MaxLen, 40, MUIA_CycleChain, 1, End,
                        Child, s2 = StringObject, StringFrame, MUIA_String_MaxLen, 12,
                            MUIA_String_Accept, "0123456789", MUIA_CycleChain, 1, End,
                        Child, VSpace(0),
                        End,
                    End,
                End,
            End,
        End;
    if (!app) {
        printf("gmui: the application could not be made\n");
        CloseLibrary(MUIMasterBase);
        return 20;
    }
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, app, 2, MUIM_Application_ReturnID, ID_CLOSE);
    DoMethod(quit, MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_QUIT);
    DoMethod(icon, MUIM_Notify, MUIA_Pressed, FALSE, app, 3, MUIM_Set, MUIA_Application_Iconified, TRUE);
    DoMethod(app, MUIM_Notify, MUIA_Application_Iconified, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_ICON);
    DoMethod(list, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_ACTIVE);
    DoMethod(reg, MUIM_Notify, MUIA_Group_ActivePage, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_PAGE);
    DoMethod(virt, MUIM_Notify, MUIA_Virtgroup_Top, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_TOP);
    DoMethod(virt, MUIM_Notify, MUIA_Virtgroup_Left, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_LEFT);
    DoMethod(s1, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_STR1);
    DoMethod(s2, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_STR2);
    DoMethod(win, MUIM_Notify, MUIA_Window_ActiveObject, MUIV_EveryTime, app, 2, MUIM_Application_ReturnID, ID_FOCUS);
    DoMethod(bt[0], MUIM_Notify, MUIA_Pressed, FALSE, app, 2, MUIM_Application_ReturnID, ID_BUTTON);
    set(win, MUIA_Window_Open, TRUE);
    get(win, MUIA_Window_Open, &v);
    say("open %ld", v);
    {   /* where MUI put its objects (the window's coordinates), for the test's clicks and 17.14's question */
        Object *o[] = { icon, quit, reg, list, s1, s2 };
        const char *n[] = { "iconify", "quit", "register", "list", "string1", "string2" };
        for (i = 0; i < 6; i++) {
            LONG x = 0, y = 0, w = 0, h = 0;
            get(o[i], MUIA_LeftEdge, &x), get(o[i], MUIA_TopEdge, &y), get(o[i], MUIA_Width, &w), get(o[i], MUIA_Height, &h);
            printf("gmui: box %s %ld %ld %ld %ld\n", n[i], x, y, w, h);
        }
        {   /* the window's border gadgets (the border scrollers' prop and arrows: GACT_RIGHTBORDER, BOTTOMBORDER),
             * where Intuition has them, for the test's clicks on them */
            struct Window *w = 0;
            struct Gadget *g;
            get(win, MUIA_Window_Window, &w);
            for (g = w ? w->FirstGadget : 0; g; g = g->NextGadget)
                if (g->Activation & (GACT_RIGHTBORDER | GACT_BOTTOMBORDER)) {
                    WORD x = g->LeftEdge + (g->Flags & GFLG_RELRIGHT ? w->Width - 1 : 0);
                    WORD y = g->TopEdge + (g->Flags & GFLG_RELBOTTOM ? w->Height - 1 : 0);
                    WORD gw = g->Width + (g->Flags & GFLG_RELWIDTH ? w->Width : 0);
                    WORD gh = g->Height + (g->Flags & GFLG_RELHEIGHT ? w->Height : 0);
                    printf("gmui: border %s %d %d %d %d\n", g->Activation & GACT_RIGHTBORDER ? "right" : "bottom",
                           x, y, gw, gh);
                }
        }
        fflush(stdout);
    }
    while ((id = DoMethod(app, MUIM_Application_NewInput, &sigs)) != MUIV_Application_ReturnID_Quit) {
        /* (Quit itself: Ctrl-C or MUI's own quit, said as "gmui: end" alone) */
        switch (id) {
        case ID_ACTIVE: get(list, MUIA_List_Active, &v); say("active %ld", v); break;
        case ID_PAGE: get(reg, MUIA_Group_ActivePage, &v); say("page %ld", v); break;
        case ID_TOP: get(virt, MUIA_Virtgroup_Top, &v); say("top %ld", v); break;
        case ID_LEFT: get(virt, MUIA_Virtgroup_Left, &v); say("left %ld", v); break;
        case ID_STR1: get(s1, MUIA_String_Contents, &v); printf("gmui: string1 %s\n", (char *)v); fflush(stdout); break;
        case ID_STR2: get(s2, MUIA_String_Contents, &v); printf("gmui: string2 %s\n", (char *)v); fflush(stdout); break;
        case ID_ICON: get(app, MUIA_Application_Iconified, &v); say("iconified %ld", v); break;
        case ID_BUTTON: say("button %ld", 1); break;
        case ID_QUIT: say("quit %ld", 1); id = MUIV_Application_ReturnID_Quit; break;
        case ID_CLOSE: say("close %ld", 1); id = MUIV_Application_ReturnID_Quit; break;
        case ID_FOCUS:
            get(win, MUIA_Window_ActiveObject, &v);
            say("focus %ld", (Object *)v == s1 ? 1 : (Object *)v == s2 ? 2 : v ? 9 : 0);
            break;
        }
        if (id == MUIV_Application_ReturnID_Quit)
            break;
        {   /* the virtual group's place, said when it moved (the window's border scrollers move it through their
             * MUI prop objects without a notification on MUIA_Virtgroup_Left/Top) */
            static LONG ol, ot;
            LONG l = 0, t = 0;
            get(virt, MUIA_Virtgroup_Left, &l), get(virt, MUIA_Virtgroup_Top, &t);
            if (l != ol)
                say("virt left %ld", l), ol = l;
            if (t != ot)
                say("virt top %ld", t), ot = t;
        }
        if (sigs && ((sigs = Wait(sigs | SIGBREAKF_CTRL_C)) & SIGBREAKF_CTRL_C)) {
            say("ctrl-c %ld", 1);
            break;
        }
    }
    MUI_DisposeObject(app);
    CloseLibrary(MUIMasterBase);
    say("end %ld", 0);
    return 0;
}
