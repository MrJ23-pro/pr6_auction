# Compilation
CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -Iinclude -I/opt/homebrew/opt/openssl@3/include
LDFLAGS = -L/opt/homebrew/opt/openssl@3/lib -lssl -lcrypto

# Sources principales
SRC = src/peer.c src/message.c src/auction.c src/network.c \
      src/retry.c src/protocol.c src/crypto.c src/integrity.c \
      src/log.c
MAIN_SRC = src/main.c
TARGET = auctionp2p

# Compilation principale
all: $(TARGET)

$(TARGET): $(SRC) $(MAIN_SRC)
	$(CC) $(CFLAGS) -o $@ $(MAIN_SRC) $(SRC) $(LDFLAGS)

# Nettoyage
clean:
	rm -f $(TARGET) $(TEST_TARGETS)
