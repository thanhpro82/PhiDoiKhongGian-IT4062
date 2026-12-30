CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon
LDFLAGS =

# Bien dich tung tep nguon rieng: "make -j8" chay song song, va chi bien dich lai tep da thay doi.
# Tep trung gian mang duoi khac nhau (.obj / .o) de Windows va WSL dung chung mot thu muc ma khong lan lon.
ifeq ($(OS),Windows_NT)
    LIBS = -lws2_32
    EXE = .exe
    OBJ = obj
    PYTHON ?= python
    REMOVE = cmd /C del /Q $(subst /,\,$(GENERATED))
else
    LIBS = -pthread
    CRYPTO = -lcrypto
    CFLAGS += -pthread
    EXE =
    OBJ = o
    PYTHON ?= python3
    REMOVE = rm -f $(GENERATED)
endif

HEADERS = $(wildcard common/*.h src/server/*.h src/services/*.h src/client/*.h)
COMMON_OBJS = $(patsubst %.c,%.$(OBJ),$(wildcard common/*.c))
SERVER_OBJS = $(patsubst %.c,%.$(OBJ),$(wildcard src/server/*.c src/services/*.c)) $(COMMON_OBJS)
CLIENT_OBJS = $(patsubst %.c,%.$(OBJ),$(wildcard src/client/*.c)) $(COMMON_OBJS)

all: server client

server: $(SERVER_OBJS)
	$(CC) $(LDFLAGS) -o server$(EXE) $(SERVER_OBJS) $(LIBS) $(CRYPTO)

client: $(CLIENT_OBJS)
	$(CC) $(LDFLAGS) -o client$(EXE) $(CLIENT_OBJS) $(LIBS)

# Client va server moi ben co mot services.h rieng nen khong dung chung duong dan tim header
INCLUDE = $(if $(filter src/client/%,$<),-Isrc/client,-Isrc/server -Isrc/services)

%.$(OBJ): %.c $(HEADERS)
	$(CC) $(CFLAGS) $(INCLUDE) -c -o $@ $<

# Ban server cho bo kiem thu: cung ma nguon, chi khac cac moc hen gio (ms, giay) de khong phai cho that lau
FAST_TIMERS = -DRECOVERY_MS=2000 -DLOBBY_TTL_MS=6000 -DBATTLE_TURN_MS=1000 -DACCOUNT_LOCK_SECONDS=3 \
              -DSEND_STALL_MS=1500 -DHEARTBEAT_MS=2000 -DUPLOAD_TICKET_MS=2000 \
              -DPORTAL_IDLE_MS=2000 -DVAULT_IDLE_MS=2000 -DSTP_IDLE_MS=2000
# Chi cac file dung moc hen gio can bien dich rieng (tests/test_expiry.py kiem tra danh sach nay)
TIMED = common/link src/server/auth src/server/battle src/server/main src/server/net src/server/team \
        src/services/archive src/services/portal src/services/vault_poll src/services/vault_threads
FAST_OBJS = $(filter-out $(TIMED:=.$(OBJ)),$(SERVER_OBJS)) $(TIMED:=.fast.$(OBJ))

server_fast: $(FAST_OBJS)
	$(CC) $(LDFLAGS) -o server_fast$(EXE) $(FAST_OBJS) $(LIBS) $(CRYPTO)

%.fast.$(OBJ): %.c $(HEADERS)
	$(CC) $(CFLAGS) $(INCLUDE) $(FAST_TIMERS) -c -o $@ $<

# server_fast coi client im lang 2 giay la mat mang, con client thuong moi 2 giay moi gui PING: can mot client cung nhip
CLIENT_TIMED = common/link src/client/session
FAST_CLIENT_OBJS = $(filter-out $(CLIENT_TIMED:=.$(OBJ)),$(CLIENT_OBJS)) $(CLIENT_TIMED:=.fast.$(OBJ))

server_fast: | client_fast
client_fast: $(FAST_CLIENT_OBJS)
	$(CC) $(LDFLAGS) -o client_fast$(EXE) $(FAST_CLIENT_OBJS) $(LIBS)

# Chay toan bo bo kiem thu, moi bo mot tien trinh rieng, tren ban sao tam cua data/
test: all server_fast
	$(PYTHON) tests/run_all.py

# Chi xoa cac tep dang co, nen khong can bo qua loi bang 2>NUL: sh cua Git Bash bien no thanh mot tep rac ten NUL
GENERATED = $(wildcard $(addsuffix $(EXE),server server_fast client client_fast) \
              $(addsuffix /*.$(OBJ),common src/server src/services src/client))
clean:
	$(if $(GENERATED),$(REMOVE))

.PHONY: all clean test
