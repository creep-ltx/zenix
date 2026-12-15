# canvas: a Zenith program (DESIGN D74). make builds it, make run runs it, make debug opens it in zenith-debug.
PROG = canvas
SRCS = main.c
CC = tcc
CFLAGS = -zenith -g

$(PROG): $(SRCS)
	$(CC) $(CFLAGS) -o $(PROG) $(SRCS)

run: $(PROG)
	./$(PROG)

debug: $(PROG)
	zenith-debug ./$(PROG)

install: $(PROG)
	mkdir -p $(HOME)/bin $(HOME)/.config/zenith/apps
	cp $(PROG) $(HOME)/bin/$(PROG)
	cp $(PROG).app $(HOME)/.config/zenith/apps/$(PROG).app

clean:
	rm -f $(PROG) $(PROG).map $(PROG).dbg

.PHONY: run debug install clean
