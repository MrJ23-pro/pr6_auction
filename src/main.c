#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>

#define MCAST_ADDR "ff15::1"
#define MCAST_PORT 12345

int main() {
    int udp_sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (udp_sock < 0) { perror("socket"); return 1; }

    // Réutilisation d'adresse
    int reuse = 1;
    setsockopt(udp_sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(udp_sock, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#endif

    // Bind sur le port multicast
    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(MCAST_PORT);
    addr.sin6_addr = in6addr_any;
    if (bind(udp_sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind"); close(udp_sock); return 1;
    }

    // Rejoindre le groupe multicast
    struct ipv6_mreq mreq;
    inet_pton(AF_INET6, MCAST_ADDR, &mreq.ipv6mr_multiaddr);
    mreq.ipv6mr_interface = 0;
    if (setsockopt(udp_sock, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq, sizeof(mreq)) < 0) {
        perror("join_group"); close(udp_sock); return 1;
    }

    printf("Prêt. Commandes : START <prix>, BID <numv> <prix>, QUIT\n");

    fd_set readfds;
    char cmd[128];
    while (1) {
        FD_ZERO(&readfds);
        FD_SET(udp_sock, &readfds);
        FD_SET(0, &readfds); // stdin

        int maxfd = udp_sock > 0 ? udp_sock : 0;
        if (select(maxfd+1, &readfds, NULL, NULL, NULL) < 0) break;

        // Réception message réseau
        if (FD_ISSET(udp_sock, &readfds)) {
            unsigned char buf[64];
            struct sockaddr_in6 src;
            socklen_t slen = sizeof(src);
            ssize_t n = recvfrom(udp_sock, buf, sizeof(buf), 0, (struct sockaddr*)&src, &slen);
            if (n > 0) {
                if (buf[0] == 8 && n >= 11) {
                    uint16_t id; uint32_t numv, prix;
                    memcpy(&id, buf+1, 2); id = ntohs(id);
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    printf("[RECU] START: NUMV=%u ID=%u PRIX=%u\n", numv, id, prix);
                } else if (buf[0] == 9 && n >= 11) {
                    uint16_t id; uint32_t numv, prix;
                    memcpy(&id, buf+1, 2); id = ntohs(id);
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    printf("[RECU] BID: NUMV=%u ID=%u PRIX=%u\n", numv, id, prix);
                } else {
                    printf("[RECU] Message inconnu (code=%d, len=%zd)\n", buf[0], n);
                }
            }
        }

        // Commande utilisateur
        if (FD_ISSET(0, &readfds)) {
            if (!fgets(cmd, sizeof(cmd), stdin)) break;
            if (strncmp(cmd, "START", 5) == 0) {
                int prix = atoi(cmd+6);
                static uint32_t numv = 1;
                unsigned char msg[11];
                msg[0] = 8;
                uint16_t id = htons(42); // id arbitraire
                memcpy(msg+1, &id, 2);
                uint32_t nnumv = htonl(numv++);
                memcpy(msg+3, &nnumv, 4);
                uint32_t nprix = htonl(prix);
                memcpy(msg+7, &nprix, 4);
                struct sockaddr_in6 mcast = {0};
                mcast.sin6_family = AF_INET6;
                mcast.sin6_port = htons(MCAST_PORT);
                inet_pton(AF_INET6, MCAST_ADDR, &mcast.sin6_addr);
                sendto(udp_sock, msg, sizeof(msg), 0, (struct sockaddr*)&mcast, sizeof(mcast));
                printf("[ENVOYE] START envoyé\n");
            } else if (strncmp(cmd, "BID", 3) == 0) {
                uint32_t numv, prix;
                if (sscanf(cmd+4, "%u %u", &numv, &prix) != 2) {
                    printf("Usage: BID <numv> <prix>\n");
                    continue;
                }
                unsigned char msg[11];
                msg[0] = 9;
                uint16_t id = htons(99); // id arbitraire
                memcpy(msg+1, &id, 2);
                uint32_t nnumv = htonl(numv);
                memcpy(msg+3, &nnumv, 4);
                uint32_t nprix = htonl(prix);
                memcpy(msg+7, &nprix, 4);
                struct sockaddr_in6 mcast = {0};
                mcast.sin6_family = AF_INET6;
                mcast.sin6_port = htons(MCAST_PORT);
                inet_pton(AF_INET6, MCAST_ADDR, &mcast.sin6_addr);
                sendto(udp_sock, msg, sizeof(msg), 0, (struct sockaddr*)&mcast, sizeof(mcast));
                printf("[ENVOYE] BID envoyé\n");
            } else if (strncmp(cmd, "QUIT", 4) == 0) {
                break;
            } else {
                printf("Commande inconnue.\n");
            }
        }
    }

    close(udp_sock);
    printf("Bye.\n");
    return 0;
}