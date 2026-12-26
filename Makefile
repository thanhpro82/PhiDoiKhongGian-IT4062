CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon -Isrc/server

ifeq ($(OS),Windows_NT)
    LIBS = -lws2_32
    EXE = .exe
    PYTHON ?= python
    CLEAN_CMD = cmd /C del /Q server.exe client.exe *.o src\server\*.o src\client\*.o 2>NUL
else
    LIBS =
    CRYPTO = -lcrypto
    EXE =
    PYTHON ?= python3
    CLEAN_CMD = rm -f server client *.o src/server/*.o src/client/*.o
endif

SERVER_SRCS = src/server/main.c src/server/auth.c src/server/credentials.c src/server/team.c src/server/chest.c src/server/shop.c src/server/battle.c
SERVER_HDRS = src/server/auth.h src/server/credentials.h src/server/team.h src/server/chest.h src/server/shop.h src/server/battle.h
CLIENT_SRCS = src/client/main.c

all: server client

server: $(SERVER_SRCS) $(SERVER_HDRS) common/compat.h common/protocol.h common/models.h
	$(CC) $(CFLAGS) -o server$(EXE) $(SERVER_SRCS) $(LIBS) $(CRYPTO)

client: $(CLIENT_SRCS) common/compat.h common/protocol.h
	$(CC) $(CFLAGS) -o client$(EXE) $(CLIENT_SRCS) $(LIBS)

# Chay toan bo bo kiem thu (team, economy, battle, client, end-to-end) va luu log vao docs/test-logs/
test: all
	$(PYTHON) tests/run_all.py

clean:
	$(CLEAN_CMD)

.PHONY: all clean test
