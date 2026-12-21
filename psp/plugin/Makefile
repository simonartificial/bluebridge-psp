TARGET = bluebridge
# exports.o is generated from exports.exp by a rule in build_prx.mak.
OBJS = main.o usb.o ctrl.o pops.o hook.o log.o config.o standby.o cfw_imports.o \
       exports.o

USE_KERNEL_LIBS = 1
PSP_FW_VERSION = 660
EXTRA_CLEAN = clean-exports

INCDIR = ../include ../../protocol
CFLAGS = -Os -G0 -Wall -Werror -Wno-format-truncation -fno-builtin-printf -fno-pic
ASFLAGS = $(CFLAGS)

LIBS = -lpspusbbus_driver -lpspusb_driver

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak

clean-exports:
	rm -f exports.c

.PHONY: clean-exports

# The shared headers hold structs that the app and the plugin both use.
$(OBJS): $(wildcard *.h ../include/*.h ../../protocol/*.h) Makefile
