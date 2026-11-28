VERSION ?= 0.1.0
CC ?= gcc
PKG_CONFIG ?= pkg-config

BUILD_DIR = build
TEST_BUILD_DIR = $(BUILD_DIR)/test

TARGET = $(BUILD_DIR)/blurred_panel
TEST_TARGET = $(BUILD_DIR)/test_panel

SRCS = src/main.c \
       src/panel_squircle.c \
       src/blurred_theme.c \
       src/panel_workspaces.c \
       src/panel_clock.c \
       src/panel_config.c \
       src/panel_tray.c \
       src/panel_clipboard.c \
       src/panel_keyboard.c \
       src/panel_audio.c \
       src/panel_network.c \
       src/panel_notifications.c \
       src/panel_bluetooth.c \
       src/panel_battery.c \
       src/panel_status.c \
       src/panel_ui.c

TEST_SRCS = $(SRCS) tests/test_main.c

OBJS = $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS))
TEST_OBJS = $(patsubst %.c,$(TEST_BUILD_DIR)/%.o,$(TEST_SRCS))

PKGS = gtk4 gtk4-layer-shell-0
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -O2 $(shell $(PKG_CONFIG) --cflags $(PKGS))
LDFLAGS += $(shell $(PKG_CONFIG) --libs $(PKGS)) -lm

PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share/blurred-panel

.PHONY: all clean sanitize test install

all: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

$(BUILD_DIR)/%.o: %.c src/panel.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(TEST_TARGET): $(TEST_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DUNIT_TEST -o $@ $(TEST_OBJS) $(LDFLAGS)

$(TEST_BUILD_DIR)/%.o: %.c src/panel.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DUNIT_TEST -c $< -o $@

sanitize: CFLAGS += -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
sanitize: LDFLAGS += -fsanitize=address,undefined
sanitize: clean $(TARGET) $(TEST_TARGET)

test: $(TEST_TARGET)
	@if command -v xvfb-run >/dev/null 2>&1; then \
		ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS=suppressions=tests/lsan.supp xvfb-run -a ./$(TEST_TARGET); \
	else \
		ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS=suppressions=tests/lsan.supp ./$(TEST_TARGET); \
	fi

install: $(TARGET)
	install -Dm755 $(TARGET) $(DESTDIR)$(BINDIR)/blurred_panel
	install -Dm644 src/panel.css $(DESTDIR)$(DATADIR)/panel.css

clean:
	rm -rf $(BUILD_DIR)