#ifndef NETWORK_H
#define NETWORK_H

#include <stdint.h>
#include <stddef.h>
#include <netinet/in.h>
#include <openssl/ssl.h>

// Configuration réseau
#define MULTICAST_GROUP "ff02::1"
#define MULTICAST_PORT 1234
#define TCP_PORT 4321

// Structure pour gérer les contextes TLS
typedef struct {
    SSL_CTX *ctx;
    SSL *ssl;
    int socket;
} TLSConnection;

// Socket IPv6 multicast
int create_multicast_socket(const char* multicast_ip, int port);
void send_multicast(int sock, const uint8_t* msg, size_t msg_len, const char* ip, int port);

// Socket TCP IPv6
// Modifier la signature pour récupérer le port dynamique
int create_tcp_server(int* port); // Prend un pointeur pour mettre à jour le port
int connect_to_peer(const char* ipv6_addr, int port);

// Nouvelles fonctions TLS
void init_openssl(void);
void cleanup_openssl(void);
SSL_CTX *create_server_context(void);
SSL_CTX *create_client_context(void);

// Serveur TLS
int create_tls_server(int* port, SSL_CTX **ctx);
TLSConnection *accept_tls_connection(int server_socket, SSL_CTX *ctx);

// Client TLS
TLSConnection *connect_tls_to_peer(const char* ipv6_addr, int port);

// Fonctions d'E/S TLS
int tls_read(TLSConnection *conn, void *buffer, size_t len);
int tls_write(TLSConnection *conn, const void *buffer, size_t len);
void tls_close(TLSConnection *conn);

#endif

