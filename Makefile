UNAME_S := $(shell uname -s)
BUILD_DIR := build
CORE_SRCS := src/core/key_map.c src/core/pack.c src/core/mixer.c
ENGINE_SRCS := src/engine/engine.c

ifeq ($(UNAME_S),Darwin)

.PHONY: all app build test run install setup-signing icon clean

all: app

setup-signing:
	./scripts/setup-signing.sh

app:
	./scripts/build-app.sh release

build:
	./scripts/build-app.sh debug

icon:
	swift scripts/generate-icon.swift

run: app
	open dist/Clackety.app

install: app
	rm -rf /Applications/Clackety.app
	cp -R dist/Clackety.app /Applications/Clackety.app
	@echo "Installed /Applications/Clackety.app"

TEST_OBJ := $(BUILD_DIR)/obj-test
MAC_TEST_FW := -framework AudioToolbox -framework CoreAudio -framework CoreGraphics \
	-framework CoreFoundation -framework ApplicationServices -framework Carbon \
	-framework AppKit -framework Foundation -framework ServiceManagement \
	-framework UniformTypeIdentifiers

test:
	@mkdir -p $(TEST_OBJ)
	/usr/bin/cc -std=c11 -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/core/key_map.c -o $(TEST_OBJ)/key_map.o
	/usr/bin/cc -std=c11 -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/core/pack.c -o $(TEST_OBJ)/pack.o
	/usr/bin/cc -std=c11 -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/core/mixer.c -o $(TEST_OBJ)/mixer.o
	/usr/bin/cc -std=c11 -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/engine/engine.c -o $(TEST_OBJ)/engine.o
	/usr/bin/cc -x objective-c -fobjc-arc -fobjc-weak -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/platform/audio_coreaudio.m -o $(TEST_OBJ)/audio_coreaudio.o
	/usr/bin/cc -x objective-c -fobjc-arc -fobjc-weak -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c src/platform/platform_macos.m -o $(TEST_OBJ)/platform_macos.o
	/usr/bin/cc -std=c11 -O2 -Wall -Wextra -Werror -mmacosx-version-min=15.0 -pthread -Isrc -c tests/test_core.c -o $(TEST_OBJ)/test_core.o
	/usr/bin/cc -mmacosx-version-min=15.0 -pthread $(TEST_OBJ)/*.o $(MAC_TEST_FW) -lm -o $(BUILD_DIR)/test_core
	./$(BUILD_DIR)/test_core Resources/Sounds

clean:
	rm -rf $(BUILD_DIR) dist .build

else

CC ?= cc
CXX ?= c++
VERSION ?= 2.0.4
CFLAGS ?= -O3 -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -Wno-format-truncation -pthread
CXXFLAGS ?= -O2 -std=c++17 -fPIC -Wall -Wextra -pthread
CFLAGS += -DCLACKETY_VERSION='"$(VERSION)"'
CXXFLAGS += -DCLACKETY_VERSION='"$(VERSION)"'
LDFLAGS ?= -lm -pthread
PREFIX ?= /usr/local

AUDIO_BACKEND ?= auto
ifeq ($(AUDIO_BACKEND),auto)
  HAVE_PW := $(shell pkg-config --exists libpipewire-0.3 2>/dev/null && echo 1 || echo 0)
  ifeq ($(HAVE_PW),1)
    AUDIO_BACKEND := pipewire
  else
    AUDIO_BACKEND := alsa
  endif
endif

ifeq ($(AUDIO_BACKEND),pipewire)
  AUDIO_CFLAGS := -DCLACKETY_USE_PIPEWIRE $(shell pkg-config --cflags libpipewire-0.3)
  AUDIO_LIBS   := $(shell pkg-config --libs libpipewire-0.3)
  AUDIO_SRC    := src/platform/audio_pipewire.c
else
  AUDIO_CFLAGS := -DCLACKETY_USE_ALSA $(shell pkg-config --cflags alsa 2>/dev/null)
  AUDIO_LIBS   := $(shell pkg-config --libs alsa 2>/dev/null || echo -lasound)
  AUDIO_SRC    := src/platform/audio_alsa.c
endif

WITH_GUI ?= auto
ifeq ($(WITH_GUI),auto)
  HAVE_QT6 := $(shell pkg-config --exists Qt6Widgets 2>/dev/null && echo 1 || echo 0)
else
  HAVE_QT6 := $(WITH_GUI)
endif

ifeq ($(HAVE_QT6),1)
  QT6_CFLAGS := $(shell pkg-config --cflags Qt6Widgets)
  QT6_LIBS   := $(shell pkg-config --libs Qt6Widgets)
  ALL_TARGETS := $(BUILD_DIR)/clacketyd $(BUILD_DIR)/clackety-gui
else
  ALL_TARGETS := $(BUILD_DIR)/clacketyd
endif

LINUX_OBJ := $(BUILD_DIR)/obj-linux
LINUX_C_OBJS := $(LINUX_OBJ)/key_map.o $(LINUX_OBJ)/pack.o $(LINUX_OBJ)/mixer.o \
	$(LINUX_OBJ)/engine.o $(LINUX_OBJ)/input_evdev.o $(LINUX_OBJ)/audio_backend.o

.PHONY: all daemon gui test install clean

all: $(ALL_TARGETS)

daemon: $(BUILD_DIR)/clacketyd

gui: $(BUILD_DIR)/clackety-gui

$(BUILD_DIR) $(LINUX_OBJ):
	mkdir -p $@

$(LINUX_OBJ)/%.o: src/core/%.c | $(LINUX_OBJ)
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

$(LINUX_OBJ)/engine.o: src/engine/engine.c | $(LINUX_OBJ)
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

$(LINUX_OBJ)/input_evdev.o: src/platform/input_evdev.c | $(LINUX_OBJ)
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

$(LINUX_OBJ)/audio_backend.o: $(AUDIO_SRC) | $(LINUX_OBJ)
	$(CC) $(CFLAGS) $(AUDIO_CFLAGS) -Isrc -c $< -o $@

$(BUILD_DIR)/clacketyd: $(LINUX_C_OBJS) src/daemon/main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -Isrc src/daemon/main.c $(LINUX_C_OBJS) $(AUDIO_LIBS) $(LDFLAGS) -o $@

$(BUILD_DIR)/clackety-gui: $(LINUX_C_OBJS) src/gui/backend_inproc.cpp src/gui/backend_socket.cpp src/gui/main.cpp src/gui/backend.h src/gui/widgets.h src/gui/main_window.h | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(QT6_CFLAGS) -Isrc -c src/gui/backend_inproc.cpp -o $(LINUX_OBJ)/backend_inproc.o
	$(CXX) $(CXXFLAGS) $(QT6_CFLAGS) -Isrc -c src/gui/backend_socket.cpp -o $(LINUX_OBJ)/backend_socket.o
	$(CXX) $(CXXFLAGS) $(QT6_CFLAGS) -Isrc -c src/gui/main.cpp -o $(LINUX_OBJ)/gui_main.o
	$(CXX) $(CXXFLAGS) $(LINUX_C_OBJS) $(LINUX_OBJ)/backend_inproc.o $(LINUX_OBJ)/backend_socket.o $(LINUX_OBJ)/gui_main.o $(QT6_LIBS) $(AUDIO_LIBS) $(LDFLAGS) -o $@

$(BUILD_DIR)/test_core: $(LINUX_C_OBJS) tests/test_core.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -Isrc tests/test_core.c $(LINUX_C_OBJS) $(AUDIO_LIBS) $(LDFLAGS) -o $@

test: $(BUILD_DIR)/test_core
	./$(BUILD_DIR)/test_core Resources/Sounds

install: all
	install -Dm755 $(BUILD_DIR)/clacketyd $(DESTDIR)$(PREFIX)/bin/clacketyd
	@if [ -x $(BUILD_DIR)/clackety-gui ]; then \
		install -Dm755 $(BUILD_DIR)/clackety-gui $(DESTDIR)$(PREFIX)/bin/clackety-gui; \
		install -Dm644 packaging/linux/clackety.desktop $(DESTDIR)$(PREFIX)/share/applications/clackety.desktop; \
		install -Dm644 packaging/linux/clackety.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/256x256/apps/clackety.png; \
	fi
	install -Dm755 bin/clackety $(DESTDIR)$(PREFIX)/bin/clackety
	install -Dm755 bin/clackety-import.py $(DESTDIR)$(PREFIX)/share/clackety/clackety-import.py
	install -dm755 $(DESTDIR)$(PREFIX)/share/clackety/sounds
	cp -R Resources/Sounds/* $(DESTDIR)$(PREFIX)/share/clackety/sounds/

clean:
	rm -rf $(BUILD_DIR)

endif
