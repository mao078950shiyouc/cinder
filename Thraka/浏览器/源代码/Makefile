CC ?= cc
CORE = ../../../解释器/源代码
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -I$(CORE) -DCINDER_WITH_GFX
LDLIBS ?= -lm -framework AppKit -framework Foundation \
          -framework CoreGraphics -framework CoreText

SOURCES = $(CORE)/util.c $(CORE)/value.c $(CORE)/reader.c \
          $(CORE)/eval.c $(CORE)/builtins.c $(CORE)/embedded.c \
          $(CORE)/selftest.c gfx.c browser.c main_browser.c
TARGET = ../可执行文件/cinder-browser

all: $(TARGET)

$(TARGET): $(SOURCES) $(CORE)/cinder.h
	$(CC) $(CFLAGS) -o $@ $(SOURCES) $(LDLIBS)

test: $(TARGET)
	./$(TARGET) --selftest

clean:
	rm -f $(TARGET)

.PHONY: all test clean
