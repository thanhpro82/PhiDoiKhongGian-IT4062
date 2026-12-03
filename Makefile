CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon -Isrc/server

ifeq ($(OS),Windows_NT)
    LIBS = -lws2_32
    EXE = .exe
    CLEAN_CMD = cmd /C del /Q server.exe client.exe *.o src\server\*.o src\client\*.o 2>NUL
else
    LIBS =
    EXE =
    CLEAN_CMD = rm -f server client *.o src/server/*.o src/client/*.o
endif

SERVER_SRCS = src/server/main.c src/server/auth.c src/server/team.c src/server/chest.c src/server/shop.c src/server/battle.c
CLIENT_SRCS = src/client/main.c

all: server client

server: $(SERVER_SRCS) common/compat.h common/protocol.h common/models.h
	$(CC) $(CFLAGS) -o server$(EXE) $(SERVER_SRCS) $(LIBS)

client: $(CLIENT_SRCS) common/compat.h common/protocol.h
	$(CC) $(CFLAGS) -o client$(EXE) $(CLIENT_SRCS) $(LIBS)

clean:
	$(CLEAN_CMD)

.PHONY: all clean
