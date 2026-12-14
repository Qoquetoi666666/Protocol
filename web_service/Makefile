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

APP_SRCS := src/main.c src/api_handlers.c src/web_validate.c src/aq_buf.c src/aq_time.c
SRCS := $(APP_SRCS) src/mongoose.c $(ROOT)/common/src/cJSON.c
OBJS := $(patsubst %.c,$(BUILD)/%.o,$(notdir $(SRCS)))
vpath %.c src $(ROOT)/common/src

all: $(BIN)

$(BIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Ma cua nhom: canh bao chat, coi canh bao la loi
APP_OBJS := $(patsubst %.c,$(BUILD)/%.o,$(notdir $(APP_SRCS)))
$(APP_OBJS): CFLAGS += -Wconversion -Wshadow -Wpedantic -Werror
# Thu vien ben ngoai (DEV-01): tat canh bao de log build gon
$(BUILD)/mongoose.o $(BUILD)/cJSON.o: CFLAGS += -w

$(BUILD)/%.o: %.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(BIN)
	cd $(ROOT) && ./build/bin/aq-web -r web_service/static -d data/airguard.db

# ---- Kiem thu don vi (chay tren laptop, co AddressSanitizer + UBSan) ----
TBIN     := $(ROOT)/build/tests
TFLAGS   := -std=c11 -D_GNU_SOURCE -g -O1 -Wall -Wextra -fsanitize=address,undefined \
            -fno-omit-frame-pointer -Iinclude -Isrc -Itests -I$(ROOT)/common/include \
            -I$(ROOT)/common/src -DMG_ENABLE_LINES=0 $(EXTRA_CFLAGS)
CORE     := src/web_validate.c src/aq_buf.c src/aq_time.c

$(TBIN)/test_validate: tests/test_validate.c $(CORE)
	@mkdir -p $(TBIN)
	$(CC) $(TFLAGS) -o $@ $^

$(TBIN)/test_mqtt_core: tests/test_mqtt_core.c src/api_handlers.c $(CORE) src/mongoose.c $(ROOT)/common/src/cJSON.c
	@mkdir -p $(TBIN)
	$(CC) $(TFLAGS) -w -o $@ $^ $(EXTRA_LDFLAGS) $(LDLIBS)

test: $(TBIN)/test_validate $(TBIN)/test_mqtt_core
	$(TBIN)/test_validate
	$(TBIN)/test_mqtt_core

# ---- Kiem tra MISRA C:2012 bang cppcheck (quy uoc chung: docs/MISRA_C.md) ----
CPPCHECK ?= cppcheck
misra:
	$(ROOT)/tools/misra_check.sh $(APP_SRCS)

clean:
	rm -rf $(BUILD) $(BIN) $(TBIN)

-include $(OBJS:.o=.d)
.PHONY: all run test misra clean
