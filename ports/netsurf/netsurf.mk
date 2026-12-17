# SPDX-License-Identifier: GPL-2.0-only
# ---- zenith-web, the web browser (DESIGN D82, docs/d82-browser.md; ports/netsurf/README): NetSurf 3.11's core and
# libraries pinned unchanged in ports/netsurf/upstream (tools/netsurf-vendor.sh), the files upstream's build generates
# in ports/netsurf/gen, and Zenix's front end in ports/netsurf/zenix (GPL-2.0-only). A program bound to the kit's
# shared library (ZEXL, as zenith-lua): every object compiled with -ffixed-a5, linked with the C library's -ffixed-a5
# build (libc-zl.a). Cold code: -Os everywhere (layout and the plotters are measured before any part goes -O2).
# Included by the Makefile; the package zenith-web (tools/mkzup.py). ----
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
                content/handlers/javascript/fetcher.c content/handlers/javascript/none/none.c \
                $(addprefix content/handlers/html/,box_construct.c box_inspect.c box_manipulate.c box_normalise.c \
                  box_special.c box_textarea.c css.c css_fetcher.c dom_event.c font.c form.c forms.c html.c imagemap.c \
                  interaction.c layout.c layout_flex.c object.c redraw.c redraw_border.c script.c table.c \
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

# Zenix's front end (ports/netsurf/zenix, GPL-2.0-only): the window, drawing, the HTTP fetcher, PNG/JPEG through the
# decoder programs, what the C library lacks; compiled against the kit (display/zt), libdisplay's headers and the
# system calls (user/usys.h through Lua's libz shim, ports/lua/zenix/shim: the same stand-in for libz.h), with the HTTP
# core (net/http/http.c) and the picture loader (display/lib/imgload.c) built again for the C library
NS_FE := zweb zplot fetch_http zimage zsys zmem zstore zdl zauth zinflate zpool zslim
NS_FE_FLAGS := $(subst -w ,,$(NS_CORE_FLAGS)) -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
               -Iports/lua/zenix/shim -Iuser -Idisplay -Idisplay/zt -Inet/http -Iuser/miniz
NS_FE_HDRS := $(wildcard $(NS)/zenix/*.h) display/zt/zt.h display/display.h display/proto.h user/usys.h user/socket.h \
              user/zkr.h user/krproto.h display/keys.h \
              net/http/http.h display/imgload.h $(LIBC_HDRS)
NS_FE_OBJS := $(NS_FE:%=$(NSB)/fe/%.o) $(NSB)/fe/http.o $(NSB)/fe/imgload.o $(NSB)/fe/imgkind.o $(NSB)/fe/zkr.o
$(NS_FE:%=$(NSB)/fe/%.o): $(NSB)/fe/%.o: $(NS)/zenix/%.c $(NS_FE_HDRS) $(NS)/netsurf.mk
	@mkdir -p $(dir $@)
	$(CC) $(NS_FE_FLAGS) $(if $(and $(ZWEB_MEMPROF),$(filter zmem,$*)),-DZWEB_MEMPROF) -c $< -o $@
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

# the program: a ZEXL bound to /lib/libzt.1 (zenith-lua's way: crt0-zl.o, the kit's imports without the C library's
# names, libc-zl.a; NetSurf's constructors: mkzexe --ctors). Its stack: STACK_zenith-web (the layout recurses once
# per nested box: an ordinary page takes 7-17 KB, the test's deep page (100 nested blocks, 20 tables, 30 lists) 59 KB,
# measured with -v; 128 KB leaves room for twice that depth; docs/d82-browser.md section 13)
STACK_zenith-web := 131072
# the low-memory path (zenix/zmem.c, docs/d82-browser.md section 12): every call of the allocator's three entries
# goes through the front end's wrappers, NetSurf's sources unchanged
NS_WRAP := -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=malloc_usable_size
$(BUILD)/zenith-web.uelf: $(NS_FE_OBJS) $(NSB)/libnscore.a $(NSB)/libnslibs.a $(BUILD)/crt0-zl.o \
                          $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a link/user.ld
	$(CC) $(LIBC_PFLAGS) $(ULDFLAGS) $(LIBC_FLOATLD) $(ZLARRAYS) $(NS_WRAP) $(BUILD)/crt0-zl.o $(NS_FE_OBJS) \
	    -Wl,--start-group $(NSB)/libnscore.a $(NSB)/libnslibs.a -Wl,--end-group \
	    $(BUILD)/zl/libzt-lua.imp.ld $(BUILD)/libc-zl.a $(LIBGCC) -o $@
$(BUILD)/zenith-web.zx: $(BUILD)/zenith-web.uelf tools/mkzexe.py tools/check-68020-60.sh
	TOOLPREFIX=$(TOOLPREFIX) tools/check-68020-60.sh $<
	tools/mkzexe.py --ctors $< $@ $(STACK_zenith-web)

# the source lists and each library's own flags, for the PC's build of the same files (tools/browser-host-test.sh)
.PHONY: ns-sources
ns-sources:
	@$(foreach l,$(NS_LIBS),echo "def $(l) $(NS_DEF_$(l))";)
	@$(foreach l,$(NS_LIBS),$(foreach f,$(NS_SRC_$(l)),echo "src $(l) $(f)";))
	@$(foreach f,$(NS_CORE_SRCS),echo "src core $(NSC)/$(f)";)
