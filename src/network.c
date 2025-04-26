#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdint.h>
#include "../include/network.h"

#define MULTICAST_GROUP "ff02::1" // ✅ Groupe multicast standard IPv6
#define MULTICAST_PORT 1234       // Port multicast


// Crée un socket multicast IPv6
int create_multicast_socket(const char* multicast_ip, int port) {
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket() failed");
        return -1;
    }

    // Option pour réutiliser l'adresse
    int reuse = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt(SO_REUSEADDR) failed");
        close(sock);
        return -1;
    }
    #ifdef SO_REUSEPORT
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt(SO_REUSEPORT) failed");
        // Ne pas fermer le socket ici, SO_REUSEPORT n'est pas critique sur tous les OS
    }
    #endif

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    addr.sin6_addr = in6addr_any;  // Écoute sur toutes les interfaces

    if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind() failed");
        close(sock);
        return -1;
    }

    // Rejoindre le groupe multicast
    struct ipv6_mreq mreq;
    inet_pton(AF_INET6, multicast_ip, &mreq.ipv6mr_multiaddr);
    mreq.ipv6mr_interface = 0;

    if (setsockopt(sock, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq, sizeof(mreq)) < 0) {
        perror("setsockopt(IPV6_JOIN_GROUP) failed");
        close(sock);
        return -1;
    }

    // Autorise la réception des paquets multicast envoyés localement (loopback)
    unsigned int loop = 1;
    if (setsockopt(sock, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &loop, sizeof(loop)) < 0) {
        perror("setsockopt(IPV6_MULTICAST_LOOP) failed");
    }

    return sock;
}

// Envoie un message multicast
void send_multicast(int sock, const uint8_t* msg, size_t msg_len, const char* ip, int port) {
    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ip, &addr.sin6_addr);

    sendto(sock, msg, msg_len, 0, (struct sockaddr*)&addr, sizeof(addr));
}

// Crée un serveur TCP IPv6
int create_tcp_server(int* port) {
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket() TCP failed");
        return -1;
    }

    int optval = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(*port);
    addr.sin6_addr = in6addr_any;

    if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind() TCP failed");
        close(sock);
        return -1;
    }

    // Si port = 0, le système attribue un port libre
    if (*port == 0) {
        socklen_t len = sizeof(addr);
        if (getsockname(sock, (struct sockaddr*)&addr, &len) == 0)
            *port = ntohs(addr.sin6_port);
    }

    if (listen(sock, 5) < 0) {
        perror("listen() failed");
        close(sock);
        return -1;
    }

    return sock;
}


// Connexion TCP à un pair
int connect_to_peer(const char* ipv6_addr, int port) {
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket() failed");
        return -1;
    }

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ipv6_addr, &addr.sin6_addr);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("connect() failed");
        close(sock);
        return -1;
    }

    return sock;
}
