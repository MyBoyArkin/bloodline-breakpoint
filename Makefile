TARGET = bloodline
OBJS = main.o
CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgu -lpspdisplay -lpspge -lpspctrl -lm
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP isoart
PSP_EBOOT_TITLE = BLOODLINE BREAKPOINT
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

isoart:
	mkdir -p iso/PSP_GAME
	cp ICON0.PNG PIC1.PNG iso/PSP_GAME/
