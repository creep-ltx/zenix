# @NAME@: a Zenith program in Lua (zenith-new -l). make run runs it; make install puts it in ~/bin.
PROG = @NAME@

all:

run:
	zenith-lua main.lua

install:
	mkdir -p $(HOME)/bin $(HOME)/.config/zenith/apps
	(echo '#!/bin/zenith-lua'; cat main.lua) > $(HOME)/bin/$(PROG)
	chmod 755 $(HOME)/bin/$(PROG)
	cp $(PROG).app $(HOME)/.config/zenith/apps/$(PROG).app

.PHONY: all run install
