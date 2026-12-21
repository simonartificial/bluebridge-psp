# Builds the plugin and the BlueBridge app, and collects the files for the
# memory stick in out/. Needs the pspdev toolchain on PATH.

OUT = out

all: plugin app
	mkdir -p $(OUT)/PSP/GAME/BlueBridge $(OUT)/SEPLUGINS
	cp plugin/bluebridge.prx $(OUT)/SEPLUGINS/
	cp plugin/bluebridge.prx app/EBOOT.PBP $(OUT)/PSP/GAME/BlueBridge/

plugin:
	$(MAKE) -C plugin

app:
	$(MAKE) -C app

clean:
	$(MAKE) -C plugin clean
	$(MAKE) -C app clean
	rm -rf $(OUT)

.PHONY: all plugin app clean
