CC = gcc
CFLAGS = -Wall -Wextra -O2 -Icommon -Iserver

ifeq ($(OS),Windows_NT)
    LIBS = -lws2_32
    EXE = .exe
    CLEAN_CMD = cmd /C del /Q server.exe client.exe *.o server\*.o client\*.o 2>NUL
else
    LIBS =
    EXE =
    CLEAN_CMD = rm -f server client *.o server/*.o client/*.o
endif

SERVER_SRCS = server/main.c server/auth.c server/team.c server/chest.c server/shop.c server/battle.c
CLIENT_SRCS = client/main.c

all: server client

server: $(SERVER_SRCS) common/compat.h common/protocol.h common/models.h
	$(CC) $(CFLAGS) -o server$(EXE) $(SERVER_SRCS) $(LIBS)

client: $(CLIENT_SRCS) common/compat.h common/protocol.h
	$(CC) $(CFLAGS) -o client$(EXE) $(CLIENT_SRCS) $(LIBS)

clean:
	$(CLEAN_CMD)

.PHONY: all clean
