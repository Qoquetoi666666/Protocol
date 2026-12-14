# web_service - Nguoi 4 (Le Xuan Huan)
# Build:  make            -> ../build/bin/aq-web
# Tren Pi 5 can: sudo apt install libmosquitto-dev libsqlite3-dev
# Co the tro sang sysroot khac: make EXTRA_CFLAGS=-I... EXTRA_LDFLAGS=-L...

CC      ?= gcc
ROOT    := ..
BUILD   := $(ROOT)/build/web_service
BIN     := $(ROOT)/build/bin/aq-web

CFLAGS  ?= -O2
CFLAGS  += -std=c11 -D_GNU_SOURCE -Wall -Wextra -MMD -MP \
           -Iinclude -Isrc -I$(ROOT)/common/include -I$(ROOT)/common/src \
           -DMG_ENABLE_LINES=0 $(EXTRA_CFLAGS)
LDFLAGS += $(EXTRA_LDFLAGS)
LDLIBS  += -lmosquitto -lsqlite3 -lm

SRCS := src/main.c src/api_handlers.c src/mongoose.c $(ROOT)/common/src/cJSON.c
OBJS := $(patsubst %.c,$(BUILD)/%.o,$(notdir $(SRCS)))
vpath %.c src $(ROOT)/common/src

all: $(BIN)

$(BIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Thu vien ben ngoai: tat canh bao de log build gon
$(BUILD)/mongoose.o $(BUILD)/cJSON.o: CFLAGS += -w

$(BUILD)/%.o: %.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(BIN)
	cd $(ROOT) && ./build/bin/aq-web -r web_service/static -d data/airguard.db

clean:
	rm -rf $(BUILD) $(BIN)

-include $(OBJS:.o=.d)
.PHONY: all run clean
