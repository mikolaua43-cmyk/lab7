CC = gcc
TARGET = lab7
SRC = lab7.c lab7_core.c
MODE ?= debug

CSTD = -std=c11 -pedantic
CWARN = -W -Wall -Wextra
COMMON = $(CSTD) $(CWARN)

ifeq ($(MODE),debug)
CFLAGS = -g -ggdb $(COMMON)
else ifeq ($(MODE),release)
CFLAGS = -O2 -DNDEBUG $(COMMON) -Werror
else
$(error MODE must be debug or release)
endif

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET)

clean:
	rm -f $(TARGET)

.PHONY: all clean
