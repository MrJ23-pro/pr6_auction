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

# Tests
TEST_AUCTION = tests/test_auction.c
TEST_SECURITY = tests/test_security.c
TEST_SECURITY_SIMPLE = tests/test_security_simple.c
TEST_SECURITY_BASIC = tests/test_security_basic.c
TEST_INTEGRITY = tests/test_integrity.c
TEST_TARGETS = test_auction test_security test_security_simple test_security_basic

# Compilation principale
all: $(TARGET)

$(TARGET): $(SRC) $(MAIN_SRC)
	$(CC) $(CFLAGS) -o $@ $(MAIN_SRC) $(SRC) $(LDFLAGS)

# Cible pour les tests d'enchères
test_auction: $(SRC) $(TEST_AUCTION)
	$(CC) $(CFLAGS) -o $@ $(TEST_AUCTION) $(SRC) $(LDFLAGS)

# Cible pour les tests de sécurité
test_security: $(SRC) $(TEST_SECURITY)
	$(CC) $(CFLAGS) -o $@ $(TEST_SECURITY) $(SRC) $(LDFLAGS)

# Cible pour les tests de sécurité simplifiés
test_security_simple: $(TEST_SECURITY_SIMPLE) src/integrity.c src/peer.c
	$(CC) $(CFLAGS) -o $@ $(TEST_SECURITY_SIMPLE) src/integrity.c src/peer.c

# Cible pour les tests de sécurité basiques
test_security_basic: $(TEST_SECURITY_BASIC) $(TEST_INTEGRITY)
	$(CC) $(CFLAGS) -o $@ $(TEST_SECURITY_BASIC) $(TEST_INTEGRITY)

# Exécuter tous les tests
test: test_auction test_security_basic
	./test_auction
	./test_security_basic

# Nettoyage
clean:
	rm -f $(TARGET) $(TEST_TARGETS)
