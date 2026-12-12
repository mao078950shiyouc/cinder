CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
LDLIBS ?= -lm

SOURCES = util.c value.c reader.c eval.c builtins.c embedded.c \
          repl.c http.c selftest.c main.c
TARGET = ../可执行文件/cinder-c

all: $(TARGET)

$(TARGET): $(SOURCES) cinder.h
	$(CC) $(CFLAGS) -o $@ $(SOURCES) $(LDLIBS)

test: $(TARGET)
	./$(TARGET) --selftest

clean:
	rm -f $(TARGET)

.PHONY: all test clean
