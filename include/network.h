#ifndef NETWORK_H
#define NETWORK_H

#include <stdint.h>
#include <stddef.h>

#include <netinet/in.h>

// Configuration réseau
#define MULTICAST_GROUP "ff02::1"
#define MULTICAST_PORT 1234
#define TCP_PORT 4321

// Socket IPv6 multicast
int create_multicast_socket(const char* multicast_ip, int port);
void send_multicast(int sock, const uint8_t* msg, size_t msg_len, const char* ip, int port);
// Socket TCP IPv6
// Modifier la signature pour récupérer le port dynamique
int create_tcp_server(int* port); // Prend un pointeur pour mettre à jour le port
int connect_to_peer(const char* ipv6_addr, int port);

#endif

