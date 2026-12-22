TARGET = bloodline
OBJS = main.o
CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgu -lpspdisplay -lpspge -lpspctrl -lm
BUILD_PRX = 1
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = BLOODLINE BREAKPOINT
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
