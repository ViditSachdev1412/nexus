# Makefile for nexus
# Targets Windows native build using MinGW-w64 gcc (or any gcc on PATH).
# Usage:
#   make          — build release binary (nexus.exe)
#   make debug    — build with debug logging enabled
#   make clean    — remove build artifacts

CC      = gcc
TARGET  = nexus.exe
SRCS    = main.c terminal.c buffer.c syntax.c history.c input.c editor.c render.c
OBJS    = $(SRCS:.c=.o)

# ── Base flags ────────────────────────────────────────────────
CFLAGS  = -std=c99 -Wall -Wextra -Wpedantic \
           -Wmissing-prototypes -Wstrict-prototypes \
           -Wshadow -Wconversion \
           -O2

# Windows: link against kernel32 (for Console API)
LDFLAGS = -lkernel32

# ── Release build ─────────────────────────────────────────────
.PHONY: all
all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Build complete: $(TARGET)"

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# ── Debug build (enables LOG() macro output) ──────────────────
.PHONY: debug
debug: CFLAGS += -g -DDEBUG_LOG -O0
debug: $(TARGET)

# ── Clean ─────────────────────────────────────────────────────
.PHONY: clean
clean:
	del /Q /F $(OBJS) $(TARGET) nexus_debug.log 2>nul || true
	@echo "Clean complete."

# ── Help ──────────────────────────────────────────────────────
.PHONY: help
help:
	@echo "nexus build targets:"
	@echo "  make         — release build (nexus.exe)"
	@echo "  make debug   — debug build with LOG() tracing"
	@echo "  make clean   — remove all build artifacts"
