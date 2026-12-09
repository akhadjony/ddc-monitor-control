.PHONY: all test native-test js-test hardware-test install uninstall icons webstore store-assets

all:
	$(MAKE) -C native

# Unit + integration tests; no monitor changes.
test: native-test js-test

native-test:
	$(MAKE) -C native test

js-test: all
	node --test 'tests/*.test.mjs'

# Changes the real monitor's picture for ~30 s, then restores the original values.
hardware-test: all
	node tests/hardware.mjs

install:
	./scripts/install.sh

uninstall:
	./scripts/uninstall.sh

icons:
	python3 scripts/make_icons.py extension/icons

# Chrome Web Store: the upload zip (dist/) and the listing images (docs/webstore/).
webstore:
	./scripts/package-webstore.sh

store-assets:
	node scripts/store-assets.mjs
