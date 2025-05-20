CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -Iinclude
SRC = src/main.c src/peer.c src/message.c src/auction.c src/network.c src/retry.c src/protocol.c src/crypto.c
TARGET = auctionp2p

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $(SRC) -lssl -lcrypto

clean:
	rm -f $(TARGET)