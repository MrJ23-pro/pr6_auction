#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include "auction.h"
#include "network.h"
#include "message.h"
#include "peer.h"
#include "protocol.h"
#include <time.h>
#include "retry.h"

#define MCAST_ADDR ENCHERES_IPV6
#define MCAST_PORT ENCHERES_PORT

int mode_verbeux = 1; // 1 pour debug, 0 sinon
uint16_t mon_id = 42; // identifiant arbitraire pour ce terminal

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

    printf("Prêt. Commandes : JOIN , START <prix>, BID <numv> <prix>, QUIT\n");

    fd_set readfds;
    char cmd[128];
    PeerList peerlist;
    peerlist_init(&peerlist);
    time_t last_ping = time(NULL);
    retry_init();
    #define TIMEOUT 10
    #define PING_INTERVAL 5

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(udp_sock, &readfds);
        FD_SET(0, &readfds); // stdin

        int maxfd = udp_sock > 0 ? udp_sock : 0;
        struct timeval tv;
        tv.tv_sec = 1; tv.tv_usec = 0;
        if (select(maxfd+1, &readfds, NULL, NULL, &tv) < 0) break;

        // Gestion du ping/timeout pairs (toutes les secondes)
        time_t now = time(NULL);
        if (now - last_ping >= PING_INTERVAL) {
            peer_ping_all(udp_sock, &peerlist);
            last_ping = now;
        }
        for (int i = 0; i < peerlist.count; ++i) {
            if (peerlist.peers[i].actif && (now - peerlist.peers[i].last_seen) > TIMEOUT) {
                peer_mark_inactive(&peerlist.peers[i]);
                uint8_t msg[1] = {18};
                sendto(udp_sock, msg, 1, 0, (struct sockaddr*)&peerlist.peers[i].addr, sizeof(peerlist.peers[i].addr));
                printf("[PROTO] Pair %u inactif, CODE 18 envoyé\n", peerlist.peers[i].id);
            }
        }
        // Tick relance UDP CODE 4/7
        retry_tick(udp_sock);

        // Réception message réseau
        if (FD_ISSET(udp_sock, &readfds)) {
            unsigned char buf[64];
            struct sockaddr_in6 src;
            socklen_t slen = sizeof(src);
            ssize_t n = recvfrom(udp_sock, buf, sizeof(buf), 0, (struct sockaddr*)&src, &slen);
            if (n > 0) {
                // Gestion protocoles pairs (PING/ACK/INACTIF)
                handle_peer_protocol(udp_sock, &peerlist, buf, n, &src);
                if (buf[0] == 8 && n >= 11) {
                    // START reçu : parser et ajouter à ventes_actives
                    uint16_t id; uint32_t numv, prix;
                    memcpy(&id, buf+1, 2); id = ntohs(id);
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    Auction vente;
                    vente.numero_vente = numv;
                    vente.id_superviseur = id;
                    vente.prix_initial = prix;
                    vente.prix_courant = prix;
                    vente.id_meilleur_encherisseur = 0;
                    vente.active = 1; // Correction : la vente est active
                    ajouter_vente(&vente);
                    if (mode_verbeux)
                        printf("[RECU] START: NUMV=%u ID=%u PRIX=%u (ajouté à ventes_actives)\n", numv, id, prix);
                } else if (buf[0] == 9 && n >= 11) {
                    // BID reçu : déléguer au module auction
                    handle_incoming_bid(buf, n);
                } else if (buf[0] == 10 && n >= 11) {
                    printf("[RECU] Enchère acceptée (CODE 10)\n");
                } else if (buf[0] == 14 && n >= 11) {
                    printf("[RECU] Enchère concurrente (CODE 14)\n");
                } else if (buf[0] == 15 && n >= 11) {
                    printf("[RECU] Enchère invalide (CODE 15)\n");
                } else if (buf[0] == 3 && n >= 12) {
                    char addr_str[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, &src.sin6_addr, addr_str, sizeof(addr_str));
                    printf("[RECU] Découverte reçue (JOIN, CODE 3) depuis %s\n", addr_str);
                } else if (buf[0] == 4 && n >= 12) {
                    // CODE 4 reçu : acquitte toute relance CODE 4 en attente de ce pair
                    retry_ack(4, &src);
                    char addr_str[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, &src.sin6_addr, addr_str, sizeof(addr_str));
                    printf("[RECU] Réponse à JOIN reçue (CODE 4) depuis %s\n", addr_str);
                } else if (buf[0] == 7 && n >= 12) {
                    // CODE 7 reçu : acquitte toute relance CODE 7 en attente de ce pair
                    retry_ack(7, &src);
                    printf("[RECU] Confirmation TCP reçue (CODE 7)\n");
                } else {
                    printf("[RECU] Message inconnun (code=%d, len=%zd)\n", buf[0], n);
                }
            }
        }

        // Commande utilisateur
        if (FD_ISSET(0, &readfds)) {
            if (!fgets(cmd, sizeof(cmd), stdin)) break;
            if (strncmp(cmd, "JOIN", 4) == 0) {
                printf("-> Découverte du réseau (JOIN)...\n");
                struct sockaddr_in6 mcast_addr = {0};
                mcast_addr.sin6_family = AF_INET6;
                mcast_addr.sin6_port = htons(MCAST_PORT);
                inet_pton(AF_INET6, MCAST_ADDR, &mcast_addr.sin6_addr);
                handle_code3_discovery(udp_sock, &mcast_addr, mon_id, MCAST_PORT);
                // Ajoute une relance CODE 4 pour chaque pair cible potentiel (ici, le groupe)
                retry_add(4, &mcast_addr, mon_id, MCAST_PORT);
                printf("Message CODE 3 envoyé (JOIN) + relance CODE 4 armée\n");
                // Optionnel : écouter les réponses CODE 4 ici
            } else if (strncmp(cmd, "START", 5) == 0) {
                int prix = atoi(cmd+6);
                broadcast_auction_start(udp_sock, mon_id, prix);
                printf("[ENVOYE] START envoyé\n");
            } else if (strncmp(cmd, "BID", 3) == 0) {
                uint32_t numv, prix;
                if (sscanf(cmd+4, "%u %u", &numv, &prix) != 2) {
                    printf("Usage: BID <numv> <prix>\n");
                    continue;
                }
                broadcast_bid(udp_sock, mon_id, numv, prix);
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