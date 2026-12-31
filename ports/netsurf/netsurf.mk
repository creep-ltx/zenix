# SPDX-License-Identifier: GPL-2.0-only
# ---- zenith-web, the web browser (DESIGN D82, docs/d82-browser.md; ports/netsurf/README): NetSurf 3.11's core and
# libraries pinned unchanged in ports/netsurf/upstream (tools/netsurf-vendor.sh), the files upstream's build generates
# in ports/netsurf/gen, and Zenix's front end in ports/netsurf/zenix (GPL-2.0-only). A program bound to the kit's
# shared library (ZEXL, as zenith-lua): every object compiled with -ffixed-a5, linked with the C library's -ffixed-a5
# build (libc-zl.a). Cold code: -Os everywhere (layout and the plotters are measured before any part goes -O2).
# Included by the Makefile; the package zenith-web (tools/mkzup.py). One program since D120 (docs/d120-js-module.md):
# JavaScript (QuickJS-ng and netsurf-switch's back end, docs/d82-browser.md section 14) is its part /lib/zenith-web/js,
# loaded at the first page that runs scripts (the package zenith-web-js; its FPU build the package zenith-web-js-fpu). ----
NS := ports/netsurf
NSU := $(NS)/upstream
NSG := $(NS)/gen
NSB := $(BUILD)/ns
# upstream's code is compiled as it is: its warnings are upstream's (-w); Zenix's files keep -Wall -Wextra.
# -fno-jump-tables: gcc puts a switch's table inside the code, and mkzexe's a5 check (it disassembles every function)
# read one table as an instruction naming a5 (a false alarm; 4 KB to avoid). _ALIGNED and STMTEXPR are what
# upstream's build system gives every library (buildsystem/makefiles/Makefile.gcc)
NS_BASE := $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -std=gnu99 -w -D_GNU_SOURCE -DNDEBUG -Iports/netsurf/zenix/shim \
           '-D_ALIGNED=__attribute__((aligned))' -DSTMTEXPR=1
NS_LIBINC := -I$(NSU)/libwapcaplet/include -I$(NSU)/libparserutils/include -I$(NSU)/libhubbub/include \
             -I$(NSU)/libdom/include -I$(NSU)/libcss/include -I$(NSU)/libnsutils/include -I$(NSU)/libnsgif/include \
             -I$(NSU)/libnsbmp/include

# the libraries: every .c of their source folders (as upstream's lists), each with its own src/ first in the path
NS_LIBS := libwapcaplet libparserutils libhubbub libdom libcss libnsutils libnsgif libnsbmp
NS_SRC_libwapcaplet := $(wildcard $(NSU)/libwapcaplet/src/*.c)
NS_SRC_libparserutils := $(wildcard $(NSU)/libparserutils/src/*/*.c $(NSU)/libparserutils/src/*/*/*.c)
NS_SRC_libhubbub := $(wildcard $(NSU)/libhubbub/src/*.c $(NSU)/libhubbub/src/*/*.c)
NS_SRC_libdom := $(wildcard $(NSU)/libdom/src/*/*.c $(NSU)/libdom/bindings/hubbub/*.c)
NS_SRC_libcss := $(wildcard $(NSU)/libcss/src/*.c $(NSU)/libcss/src/*/*.c $(NSU)/libcss/src/*/*/*.c) \
                 $(wildcard $(NSG)/libcss/parse/properties/*.c)
# (D95: time.c's one function, nsu_getmonotonic_ms, is zweb.c's on Zenix, linked before the library: time.c's Zenix
# path was gettimeofday's whole seconds; the PC's test keeps time.c)
NS_SRC_libnsutils := $(wildcard $(NSU)/libnsutils/src/*.c)
NS_SRC_libnsgif := $(wildcard $(NSU)/libnsgif/src/*.c)
NS_SRC_libnsbmp := $(wildcard $(NSU)/libnsbmp/src/*.c)
NS_DEF_libparserutils := -DWITHOUT_ICONV_FILTER -I$(NSG)/libparserutils
NS_DEF_libhubbub := -I$(NSG)/libhubbub
NS_DEF_libcss := -I$(NSU)/libcss/src/parse/properties
NS_DEF_libdom := -I$(NSU)/libdom -DWITH_HUBBUB_BINDING
NS_DEF_libnsgif := -DNSGIF_NAME=libnsgif -DNSGIF_VERSION=1.0.0
NS_LIBOBJ = $(patsubst $(NS)/%.c,$(NSB)/%.o,$(NS_SRC_$(1)))
define NS_LIB_RULES
$$(call NS_LIBOBJ,$(1)): $$(NSB)/%.o: $$(NS)/%.c $$(LIBC_HDRS) $$(NS)/netsurf.mk
	@mkdir -p $$(dir $$@)
	$$(CC) $$(NS_BASE) -I$$(NSU)/$(1)/src $$(NS_DEF_$(1)) $$(NS_LIBINC) -c $$< -o $$@
endef
$(foreach l,$(NS_LIBS),$(eval $(call NS_LIB_RULES,$(l))))
$(NSB)/libnslibs.a: $(foreach l,$(NS_LIBS),$(call NS_LIBOBJ,$(l)))
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $^

# the core: upstream's lists (content, its fetchers and handlers, desktop, utils; NETSURF_USE_* as docs/d82-browser.md
# section 3: BMP, GIF, ICO; no curl (zenix/fetch_http.c), no JavaScript yet (javascript/none), no nslog, no psl, no
# utf8proc, no PDF export)
NSC := $(NSU)/netsurf
NS_CORE_SRCS := $(addprefix content/,content.c content_factory.c fetch.c hlcache.c llcache.c mimesniff.c textsearch.c \
                  urldb.c no_backing_store.c fetchers/data.c fetchers/resource.c) \
                $(addprefix content/fetchers/about/,about.c blank.c certificate.c chart.c choices.c config.c imagecache.c \
                  nscolours.c query.c query_auth.c query_fetcherror.c query_privacy.c query_timeout.c testament.c) \
                $(addprefix content/fetchers/file/,dirlist.c file.c) \
                $(addprefix content/handlers/image/,image.c image_cache.c bmp.c gif.c ico.c) \
                $(addprefix content/handlers/css/,css.c dump.c internal.c hints.c select.c) \
                content/handlers/javascript/fetcher.c \
                $(addprefix content/handlers/html/,box_construct.c box_inspect.c box_manipulate.c box_normalise.c \
                  box_special.c box_textarea.c css.c css_fetcher.c dom_event.c font.c form.c forms.c html.c imagemap.c \
                  interaction.c layout.c layout_flex.c object.c rebuild.c redraw.c redraw_border.c script.c table.c \
                  textselection.c) \
                content/handlers/text/textplain.c \
                $(addprefix utils/,bloom.c corestrings.c file.c filename.c filepath.c hashmap.c hashtable.c idna.c \
                  libdom.c log.c messages.c nscolour.c nsoption.c punycode.c ssl_certs.c talloc.c time.c url.c \
                  useragent.c utf8.c utils.c) \
                $(addprefix utils/http/,challenge.c generics.c primitives.c parameter.c cache-control.c \
                  content-disposition.c content-type.c strict-transport-security.c www-authenticate.c) \
                utils/nsurl/nsurl.c utils/nsurl/parse.c \
                $(addprefix desktop/,cookie_manager.c knockout.c hotlist.c mouse.c plot_style.c print.c search.c \
                  searchweb.c scrollbar.c textarea.c version.c system_colour.c local_history.c global_history.c \
                  treeview.c page-info.c bitmap.c browser.c browser_window.c browser_history.c download.c frames.c \
                  netsurf.c cw_helper.c save_complete.c save_text.c selection.c textinput.c gui_factory.c save_pdf.c)
NS_CORE_FLAGS := $(NS_BASE) -I$(NS)/zenix/override -I$(NSC) -I$(NSC)/include -I$(NSC)/content/handlers -I$(NS)/zenix $(NS_LIBINC) \
                 -DWITH_BMP -DWITH_GIF -DSTMTEXPR=1 -DNETSURF_LOG_LEVEL=WARNING \
                 '-DNETSURF_UA_FORMAT_STRING="Mozilla/5.0 (%s) NetSurf/%d.%d"' '-DNETSURF_HOMEPAGE="about:welcome"' \
                 '-DNETSURF_BUILTIN_LOG_FILTER="(level:WARNING)"' '-DNETSURF_BUILTIN_VERBOSE_FILTER="(level:VERBOSE)"'
NS_CORE_OBJS := $(NS_CORE_SRCS:%.c=$(NSB)/core/%.o)
$(NS_CORE_OBJS): $(NSB)/core/%.o: $(NSC)/%.c $(LIBC_HDRS) $(NS)/zenix/testament.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_CORE_FLAGS) -c $< -o $@
# upstream registers the curl fetcher only WITH_CURL (fetch.c), and that call is Zenix's fetcher's
# (zenix/override/content/fetchers/curl.h); everywhere else WITH_CURL would pull in curl (utils/time.c's dates)
$(NSB)/core/content/fetch.o: NS_CORE_FLAGS += -DWITH_CURL
$(NSB)/libnscore.a: $(NS_CORE_OBJS)
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $^
# JavaScript (zenith-web-js; docs/d82-browser.md section 14): QuickJS-ng (upstream/quickjs, MIT; no threads: the
# release's own no-thread platform switch, __DJGPP, keeps out pthreads and C11 atomics; QJS_LE_TYPED_ARRAYS: typed arrays
# little-endian as on every browser's CPU, Zenix patch 0012; -fno-strict-aliasing: QuickJS passes a uint32_t's address
# as an int * (string_getc), and uint32_t is unsigned long on m68k-elf, so with strict aliasing GCC dropped the string
# iterator's step and iterating a string never ended: D92), netsurf-switch's QuickJS back
# end for NetSurf's js.h (content/handlers/javascript/quickjs, GPL-2.0, adapted to 3.11 by Zenix patch 0004; its
# runtime.js as gen/quickjs/runtime.js.inc) and NetSurf's script content handler (content.c)
NSJ := $(NSC)/content/handlers/javascript
NSQ := $(NSU)/quickjs
NS_JS_FLAGS := $(NS_CORE_FLAGS) -I$(NSG) -I$(NSU)
NS_QJS_FLAGS := $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -fno-strict-aliasing -std=gnu11 -w -D_GNU_SOURCE -DNDEBUG -D__DJGPP=1 -I$(NSQ) -DQJS_LE_TYPED_ARRAYS -DQJS_HOT_O2 -DQJS_PLATFORM_CLOCK
NS_JS_SRCS := $(NSJ)/content.c $(addprefix $(NSJ)/quickjs/,quickjs.c qjs_dom.c qjs_native.c qjs_module.c qjs_canvas.c) \
              $(NSC)/content/handlers/html/canvas.c
NS_QJS_SRCS := $(addprefix $(NSQ)/,quickjs.c libregexp.c libunicode.c dtoa.c)
# inline SVG (section 16): NetSurf's SVG handler and libsvgtiny (MIT, read with libdom's HTML parser: patch 0006)
NS_SVG_SRCS := $(NSC)/content/handlers/image/svg.c $(wildcard $(NSU)/libsvgtiny/src/*.c)
NS_SVG_FLAGS := $(NS_CORE_FLAGS) -DSVGTINY_HUBBUB -I$(NSU)/libsvgtiny/include -I$(NSU)/libsvgtiny/src -I$(NSG)/libsvgtiny
NS_JS_OBJS := $(patsubst $(NS)/%.c,$(NSB)/js/%.o,$(NS_JS_SRCS) $(NS_QJS_SRCS))
# (D111: SVG in both browsers, an archive of its own: zenith-web's <img src=x.svg>, inline <svg>, a shop's logo)
NS_SVG_OBJS := $(patsubst $(NS)/%.c,$(NSB)/svg/%.o,$(NS_SVG_SRCS))
$(NS_SVG_OBJS): $(NSB)/svg/%.o: $(NS)/%.c $(LIBC_HDRS) $(NSG)/libsvgtiny/autogenerated_colors.c $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_SVG_FLAGS) -c $< -o $@
$(NSB)/libnssvg.a: $(NS_SVG_OBJS)
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $^
$(patsubst $(NS)/%.c,$(NSB)/js/%.o,$(NS_JS_SRCS)): $(NSB)/js/%.o: $(NS)/%.c $(LIBC_HDRS) $(NSG)/quickjs/runtime.js.inc $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_JS_FLAGS) -aux-info $(@:.o=.aux) -c $< -o $@
$(patsubst $(NS)/%.c,$(NSB)/js/%.o,$(NS_QJS_SRCS)): $(NSB)/js/%.o: $(NS)/%.c $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_QJS_FLAGS) -aux-info $(@:.o=.aux) -c $< -o $@
$(NSB)/libnsjs.a: $(NS_JS_OBJS)
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $^

# Zenix's front end (ports/netsurf/zenix, GPL-2.0-only): the window, drawing, the HTTP fetcher, PNG/JPEG through the
# decoder programs, what the C library lacks; compiled against the kit (display/zt), libdisplay's headers and the
# system calls (user/usys.h through Lua's libz shim, ports/lua/zenix/shim: the same stand-in for libz.h), with the HTTP
# core (net/http/http.c) and the picture loader (display/lib/imgload.c) built again for the C library
# (zslim.c, D85's page slimming: only pages without scripts, D120)
NS_FE := zplot fetch_http zimage zsys zmem zstore zdl zdlcore zauth zinflate zpool zset zlogin
NS_FE_FLAGS := $(subst -w ,,$(NS_CORE_FLAGS)) -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
               -Iports/lua/zenix/shim -Iuser -Idisplay -Idisplay/zt -Inet/http -Iuser/miniz
NS_FE_HDRS := $(wildcard $(NS)/zenix/*.h) display/lib/zpart.h display/ttf/ttf.h display/zt/zt.h display/display.h display/proto.h user/usys.h user/socket.h \
              user/zkr.h user/krproto.h display/keys.h \
              net/http/http.h display/imgload.h $(LIBC_HDRS)
NS_FE_OBJS := $(NS_FE:%=$(NSB)/fe/%.o) $(NSB)/fe/http.o $(NSB)/fe/imgload.o $(NSB)/fe/imgkind.o $(NSB)/fe/zkr.o $(NSB)/fe/zttfimp.o $(NSB)/fe/zpart.o $(BUILD)/zenc.uo
$(NS_FE:%=$(NSB)/fe/%.o) $(NSB)/fe/zweb.o $(NSB)/fe/zslim.o: $(NSB)/fe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) $(if $(and $(ZWEB_MEMPROF),$(filter zmem,$*)),-DZWEB_MEMPROF) -c $< -o $@
# the part loader (D127: shared with Zenith Office)
$(NSB)/fe/zpart.o: display/lib/zpart.c display/lib/zpart.h $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -c $< -o $@
# (D116) the symbols font's glyphs (zplot.c): ttf2font's TrueType reader and rasteriser (display/ttf/ttf.c, run once
# a glyph and size: -Os) as a part of its own, /lib/zenith-web/ttf, loaded at a page's first symbol (zpart.c, as the
# SVG part below): both browsers hold its import table (zttfimp.c), not the rasteriser
NS_TTFP_OBJS := $(NSB)/ttfp/ttf.o $(NSB)/ttfp/zttfpart.o    # (the entry not at 0: mkpart.py takes 0 for none)
$(NSB)/ttfp/zttfpart.o: $(NS)/zenix/zttfpart.c $(NS)/zenix/zttf.h display/ttf/ttf.h $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_BASE) -c $< -o $@
$(NSB)/ttfp/ttf.o: display/ttf/ttf.c display/ttf/ttf.h $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_BASE) -c $< -o $@
$(NSB)/ttfpart.elf: $(NS_TTFP_OBJS) link/user.ld
	$(CC) $(LIBC_PFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    -Wl,-e,zttfpart_start -Wl,--unresolved-symbols=ignore-all -Wl,--no-warn-rwx-segments $(NS_TTFP_OBJS) -o $@
$(NSB)/ttfpart.names: $(NSB)/ttfpart.elf tools/mkpart.py
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py --names $< $@
$(NSB)/fe/zttfimp.c: $(NSB)/ttfpart.names tools/mkpart.py
	tools/mkpart.py --table $< zttfimp $@
$(NSB)/fe/zttfimp.o: $(NSB)/fe/zttfimp.c
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -w -c $< -o $@
$(BUILD)/zenith-web-ttf: $(NSB)/ttfpart.elf $(NSB)/ttfpart.names tools/mkpart.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py $< $(NSB)/ttfpart.names $@
$(NSB)/fe/http.o: net/http/http.c net/http/http.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -c $< -o $@
$(NSB)/fe/imgload.o: display/lib/imgload.c display/imgload.h display/img/img.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -Iports/lua/zenix/shim -Iuser -Idisplay -include ports/netsurf/zenix/shim/imgload-pre.h -c $< -o $@

# the keyring's client (user/zkr.c, as zenith-mail's): its libz calls through Lua's shim, as libdisplay's here
$(NSB)/fe/zkr.o: user/zkr.c user/zkr.h user/krproto.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -Iports/lua/zenix/shim -Iuser -c $< -o $@

$(NSB)/fe/imgkind.o: display/img/imgkind.c display/img/img.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -c $< -o $@

# (D120) the JavaScript part's front-end files: zjs.c (QuickJS's runtimes counted and capped, the time limit, the
# memory a page needs to start), its entry and the float shim; -aux-info for the float check (mkpart --floats)
$(NSB)/fe/zjs.o: $(NS)/zenix/zjs.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -I$(NSU) -aux-info $(@:.o=.aux) -c $< -o $@
$(NSB)/fe/zjspart.o $(NSB)/fe/zjsabi.o: $(NSB)/fe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -I$(NSU) -aux-info $(@:.o=.aux) -c $< -o $@
$(NSB)/fe/zanim.o: $(NS)/zenix/zanim.c $(NS)/zenix/zanim.h $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_CORE_FLAGS) -aux-info $(@:.o=.aux) -c $< -o $@
$(NSB)/fe/zsvg.o: $(NS)/zenix/zsvg.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -c $< -o $@
# zenith-web's SVG part, loaded on demand (docs/d94-render.md section 21): NetSurf's SVG handler (zsvgpart.c holds
# svg.c) and libsvgtiny linked at 0 with the program's symbols left open (tools/mkpart.py: the part names them by
# their place in the program's table, zsvgimp.c, generated from the part's list); the program links the table
# instead of libnssvg.a, its stand-in handler (zsvg.c with ZWEB_SVGPART) loads /lib/zenith-web/svg at the first SVG
# (round 14) the paths' scan conversion (zpath.c) is the part's too, at -O2 (its loops run for every row of every
# path): only a page with SVG loads it; the part's entry hands it to zplot.c (zplot_path_draw)
NS_SVGP_OBJS := $(NSB)/svgp/zsvgpart.o $(NSB)/svgp/zpath.o $(filter-out %/image/svg.o,$(NS_SVG_OBJS))
$(NSB)/svgp/zpath.o: $(NS)/zenix/zpath.c $(NS)/zenix/zpath.h $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_SVG_FLAGS) -O2 -c $< -o $@
$(NSB)/svgp/zsvgpart.o: $(NS)/zenix/zsvgpart.c $(NSC)/content/handlers/image/svg.c $(LIBC_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_SVG_FLAGS) -c $< -o $@
$(NSB)/svgpart.elf: $(NS_SVGP_OBJS) link/user.ld
	$(CC) $(LIBC_PFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    -Wl,-e,zsvgpart_start -Wl,--unresolved-symbols=ignore-all -Wl,--no-warn-rwx-segments $(NS_SVGP_OBJS) -o $@
$(NSB)/svgpart.names: $(NSB)/svgpart.elf tools/mkpart.py
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py --names $< $@
$(NSB)/fe/zsvgimp.c: $(NSB)/svgpart.names tools/mkpart.py
	tools/mkpart.py --table $< zsvgimp $@
$(NSB)/fe/zsvgimp.o: $(NSB)/fe/zsvgimp.c
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -w -c $< -o $@
$(NSB)/fe/zsvg-part.o: $(NS)/zenix/zsvg.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -DZWEB_SVGPART -c $< -o $@
$(BUILD)/zenith-web-svg: $(NSB)/svgpart.elf $(NSB)/svgpart.names tools/mkpart.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py $< $(NSB)/svgpart.names $@
# (D90, step 4: Web Audio's sound, zwebaudio.c the page's natives and zaudio.c one sndd stream through user/sndlib.c,
# its libz calls through Lua's shim as zkr.o's)
$(NSB)/fe/zwebaudio.o $(NSB)/fe/zaudio.o: $(NSB)/fe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) user/sndlib.h user/sndproto.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -I$(NSU) -aux-info $(@:.o=.aux) -c $< -o $@
$(NSB)/fe/sndlib.o: user/sndlib.c user/sndlib.h user/sndproto.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -Iports/lua/zenix/shim -Iuser -aux-info $(@:.o=.aux) -c $< -o $@
NS_AUDIO_OBJS := $(NSB)/fe/zwebaudio.o $(NSB)/fe/zaudio.o $(NSB)/fe/sndlib.o
# (D90: CSS custom properties, var(), calc, gap and grid as flex, through Zenix patch 0010's rewrite hook)
$(NSB)/fe/zcssvar.o: $(NS)/zenix/zcssvar.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -c $< -o $@
# (section 18: window.open's new tab and print() saving the page, Zenix patch 0013's natives)
# (and localStorage's files, zjsstore.c, patch 0048)
$(NSB)/fe/zpopup.o $(NSB)/fe/zjsstore.o: $(NSB)/fe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -I$(NSU) -aux-info $(@:.o=.aux) -c $< -o $@

# the program: a ZEXL bound to /lib/libzt.1 (zenith-lua's way: crt0-zl.o, the kit's imports without the C library's
# names, libc-zl.a; NetSurf's constructors: mkzexe --ctors). Its stack: STACK_zenith-web (the layout recurses once
# per nested box: an ordinary page takes 7-17 KB, the test's deep page (100 nested blocks, 20 tables, 30 lists) 59 KB,
# measured with -v; 128 KB leaves room for twice that depth; docs/d82-browser.md section 13)
STACK_zenith-web := 131072
# the low-memory path (zenix/zmem.c, docs/d82-browser.md section 12): every call of the allocator's three entries
# goes through the front end's wrappers, NetSurf's sources unchanged
NS_WRAP := -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=malloc_usable_size
# (D120, docs/d120-js-module.md 3) JavaScript is a part of the program, /lib/zenith-web/js (ZPT1, tools/mkpart.py, as
# the SVG part): QuickJS-ng, netsurf-switch's back end and NetSurf's script handler (libnsjs.a), the canvas, zjs.c,
# window.open and print, localStorage, Web Audio, the running CSS animations (zanim.c), its entry (zjspart.c, the table of
# zjsmod.h) and the float shim (zjsabi.c), with its own pure helpers: libm, the number reading (strtod: it returns a
# double, so the FPU part needs its own; difftime too) and libgcc. Everything else it names is the program's, through the import
# table zjsimp.c. Its FPU build (/usr/lib/fpu/zenith-web/js) is the same made with FPU=1 in $(BUILD)/fpu; both parts
# are made for one list of names (the union of the two), so one table fits both. The program links zjsmod.c (the
# js.h stand-ins) in place of upstream's javascript/none.
NS_JSP_OBJS := $(NSB)/fe/zjsabi.o $(NSB)/fe/zjspart.o $(NSB)/fe/zanim.o $(NSB)/fe/zjs.o $(NSB)/fe/zpopup.o $(NSB)/fe/zjsstore.o $(NS_AUDIO_OBJS) $(NS_JS_OBJS)    # (the entry not first: mkpart.py takes 0 for none)
NS_JSOWN = $(filter $(BUILD)/lcl/newlib/libm/% $(addprefix $(BUILD)/lcl/newlib/libc/tinystdio/,strtod.o atod_ryu.o ryu_%.o) \
             $(BUILD)/lcl/newlib/libc/time/difftime.o \
             %/fltdi.o,$(LIBCZL_OBJS))
$(NSB)/libjsown.a: $(NS_JSOWN) $(NS)/netsurf.mk
	rm -f $@
	$(TOOLPREFIX)ar rcs $@ $(NS_JSOWN)
$(NSB)/jspart.elf: $(NS_JSP_OBJS) $(NSB)/libjsown.a link/user.ld
	$(CC) $(LIBC_PFLAGS) -nostartfiles -T link/user.ld -Wl,--build-id=none -Wl,-q -Wl,--gc-sections \
	    -Wl,-e,zjspart_start -Wl,--unresolved-symbols=ignore-all -Wl,--no-warn-rwx-segments $(NS_JSP_OBJS) \
	    $(NSB)/libjsown.a $(LIBGCC) -o $@
$(NSB)/jspart.own: $(NSB)/jspart.elf tools/mkpart.py
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py --names $< $@
# (the FPU part's objects and list, made by a make of their own: the FPU build's tree)
$(BUILD)/fpu/ns/jspart.own: FORCE
	$(MAKE) -s BUILD=$(BUILD)/fpu FPU=1 $(BUILD)/fpu/ns/jspart.own
$(NSB)/jspart.names: $(NSB)/jspart.own $(if $(FPU),,$(BUILD)/fpu/ns/jspart.own)
	sort -u $^ > $@.new
	cmp -s $@.new $@ || mv $@.new $@
	rm -f $@.new
$(NSB)/fe/zjsimp.c: $(NSB)/jspart.names tools/mkpart.py
	tools/mkpart.py --table $< zjsimp $@
$(NSB)/fe/zjsimp.o: $(NSB)/fe/zjsimp.c
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -w -c $< -o $@
$(NSB)/fe/zjsmod.o: $(NS)/zenix/zjsmod.c user/fpupart.h $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -c $< -o $@
# the part files, each checked: the 68020-60 rule, no float returned by a function of the program it calls (the
# prototypes its sources saw, -aux-info), the FPU one held to tools/check-fpu.py
NS_JSP_AUX = $(patsubst %.o,%.aux,$(filter %.o,$(NS_JSP_OBJS)))
$(BUILD)/zenith-web-js-part: $(NSB)/jspart.elf $(NSB)/jspart.names tools/mkpart.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkpart.py --floats $(NSB)/jspart.own $(filter-out %/fe/sndlib.aux,$(NS_JSP_AUX))
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py $< $(NSB)/jspart.names $@
$(BUILD)/zenith-web-js-fpu-part: $(BUILD)/fpu/ns/jspart.own $(NSB)/jspart.names tools/mkpart.py tools/check-68020-60.sh tools/check-fpu.py
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $(BUILD)/fpu/ns/jspart.elf
	TOOLPREFIX=$(TOOLPREFIX) tools/check-fpu.py --fpu $(BUILD)/fpu/ns/jspart.elf
	tools/mkpart.py --floats $(BUILD)/fpu/ns/jspart.own $(filter-out %/fe/sndlib.aux,$(subst $(NSB)/,$(BUILD)/fpu/ns/,$(NS_JSP_AUX)))
	TOOLPREFIX=$(TOOLPREFIX) tools/mkpart.py $(BUILD)/fpu/ns/jspart.elf $(NSB)/jspart.names $@
$(BUILD)/zenith-web.uelf: $(NS_FE_OBJS) $(NSB)/fe/zweb.o $(NSB)/fe/zslim.o $(NSB)/fe/zsvg-part.o $(NSB)/fe/zsvgimp.o $(NSB)/fe/zcssvar.o \
                          $(NSB)/fe/zjsmod.o $(NSB)/fe/zjsimp.o $(NSB)/libnscore.a \
                          $(NSB)/libnslibs.a $(BUILD)/crt0-zl.o $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(ZLARRAYS) $(NS_WRAP) $(BUILD)/crt0-zl.o $(NSB)/fe/zweb.o \
	    $(NSB)/fe/zslim.o $(NSB)/fe/zsvg-part.o $(NSB)/fe/zsvgimp.o $(NSB)/fe/zcssvar.o $(NSB)/fe/zjsmod.o $(NSB)/fe/zjsimp.o \
	    $(NS_FE_OBJS) -Wl,--start-group $(NSB)/libnscore.a $(NSB)/libnslibs.a -Wl,--end-group \
	    $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a $(LIBGCC) -o $@
$(BUILD)/zenith-web.zx: $(BUILD)/zenith-web.uelf tools/mkzexe.py tools/check-68020-60.sh $(BUILD)/zenith-web-svg $(BUILD)/zenith-web-ttf
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split --ctors $< $@ $(STACK_zenith-web)
# (D120, section 8) the old name, kept for a while: /bin/zenith-web-js starts zenith-web -j with its arguments
$(BUILD)/zenith-web-js.uo: $(NS)/zenix/zwebjs.c user/libz.h user/usys.h | $(BUILD)
	$(CC) $(UCFLAGS) -Iuser -c $< -o $@

# the source lists and each library's own flags, for the PC's build of the same files (tools/browser-host-test.sh;
# its front end without JavaScript takes upstream's javascript/none, the one with it the part's sources as one program)
.PHONY: ns-sources
ns-sources:
	@$(foreach l,$(NS_LIBS),echo "def $(l) $(NS_DEF_$(l))";)
	@$(foreach l,$(NS_LIBS),$(foreach f,$(NS_SRC_$(l)),echo "src $(l) $(f)";))
	@$(foreach f,$(NS_CORE_SRCS),echo "src core $(NSC)/$(f)";)
	@echo "src nojs $(NSC)/content/handlers/javascript/none/none.c"
	@$(foreach f,$(NS_JS_SRCS),echo "src js $(f)";)
	@$(foreach f,$(NS_QJS_SRCS),echo "src qjs $(f)";)
	@$(foreach f,$(NS_SVG_SRCS),echo "src svg $(f)";)

# (D116) the package zenith-web carries the symbols font and its licence (tools/mkzup.py)
$(BUILD)/pkg/list: display/ttf/zenix-symbols.ttf display/ttf/zenix-symbols.LICENSE

# DESIGN D119 (docs/d119-remote-render.md): zenith-web-remote, external rendering's viewer (zenix/zremote.c): the
# browser's window, keys, settings (zset.c), bookmarks and history (zstore.c without the cookies: ZWEB_REMOTE) over
# the kit and the C library, no NetSurf; the decoders (zrdec.c) at -O2, the token's proof by user/sha256.c. In the
# package zenith-web
# (D124, docs/d124-remote-full.md) the seal (zrseal.c over Monocypher's ChaCha20 and Poly1305), downloads, uploads and
# the clipboard (zrxfer.c over zdlcore.c, zenith-web's own download handling), the sound (zrsnd.c over user/sndlib.c)
NS_RFE_OBJS := $(NSB)/rfe/zremote.o $(NSB)/rfe/zstore.o $(NSB)/fe/zset.o $(NSB)/rfe/zrdec.o $(NSB)/rfe/sha256.o \
    $(NSB)/rfe/zrseal.o $(NSB)/rfe/zrxfer.o $(NSB)/rfe/zrsnd.o $(NSB)/fe/zdlcore.o $(NSB)/fe/sndlib.o \
    $(NSB)/rfe/monocypher.o
$(NSB)/rfe/zremote.o $(NSB)/rfe/zstore.o $(NSB)/rfe/zrxfer.o $(NSB)/rfe/zrsnd.o: $(NSB)/rfe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) user/sha256.h \
    user/sndlib.h $(NS)/zenix/zrint.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) -DZWEB_REMOTE -I$(NSU) -c $< -o $@
$(NSB)/rfe/zrdec.o: $(NS)/zenix/zrdec.c $(NS)/zenix/zrdec.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -O2 -ffixed-a5 -fno-jump-tables -c $< -o $@
$(NSB)/rfe/zrseal.o: $(NS)/zenix/zrseal.c $(NS)/zenix/zrint.h crypto/monocypher/monocypher.h user/sha256.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -Icrypto/monocypher -Iuser -c $< -o $@
$(NSB)/rfe/monocypher.o: crypto/monocypher/monocypher.c crypto/monocypher/monocypher.h $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -O2 -ffixed-a5 -fno-jump-tables -w -c $< -o $@
$(NSB)/rfe/sha256.o: user/sha256.c user/sha256.h $(LIBC_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(LIBC_PFLAGS) -ffixed-a5 -fno-jump-tables -c $< -o $@
$(BUILD)/zenith-web-remote.uelf: $(NS_RFE_OBJS) $(BUILD)/crt0-zl.o $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(ZLARRAYS) $(BUILD)/crt0-zl.o $(NS_RFE_OBJS) \
	    $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a $(LIBGCC) -o $@
$(BUILD)/zenith-web-remote.zx: $(BUILD)/zenith-web-remote.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --split --ctors $< $@ 16384
$(BUILD)/pkg/list: $(BUILD)/zenith-web-remote.zx
