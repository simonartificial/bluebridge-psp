TARGET = bbapp
OBJS = main.o ui.o gfx.o padview.o assets.o BlueBridge.o BlueBridgeSettings.o

BUILD_PRX = 1
PSP_FW_VERSION = 660

INCDIR = ../include ../../protocol
CFLAGS = -O2 -G0 -Wall -Werror -Wno-format-truncation
ASFLAGS = $(CFLAGS)

LIBS = -lpsppower -lpspdmac -lpspge

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = BlueBridge
# Made by art/make_art.py: the icon, and the background behind the menu.
PSP_EBOOT_ICON = ICON0.PNG
PSP_EBOOT_PIC1 = PIC1.PNG

EXTRA_CLEAN = BlueBridge.S BlueBridgeSettings.S

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

# User-mode import stubs for the plugin's libraries, one file each.
BlueBridge.S: ../plugin/exports.exp
	psp-build-exports -s $<
	rm -f BlueBridge_driver.S
BlueBridgeSettings.S: BlueBridge.S ;

# The shared headers hold structs that the app and the plugin both use.
$(OBJS): $(wildcard *.h ../include/*.h ../../protocol/*.h) Makefile
