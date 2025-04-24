#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "peer.h"
#include "message.h"
#include "auction.h"

#define CMD_LEN 64
#define MCAST_ADDR "ff15::1"
#define MCAST_PORT 12345
#include "network.h"
#include "auction.h"

int main(int argc, char* argv[]) {
    char cmd[CMD_LEN];
    Peer local;
    PeerList plist;
    peerlist_init(&plist);

    // Choix du port d'écoute : argument ou valeur par défaut
    int port = 0;
    if (argc >= 2) {
        port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            printf("Usage: %s [port] (port > 0)\n", argv[0]);
            return 1;
        }
    } else {
        srand(time(NULL) ^ getpid());
        port = MCAST_PORT + (rand() % 100);
    }

    // Initialisation du pair local (à personnaliser pour chaque terminal)
    struct in6_addr local_ip;
    inet_pton(AF_INET6, "::1", &local_ip); // Remplace par l'IP réelle si besoin
    create_local_peer(&local, 1, local_ip, port); // ID/port différents pour chaque pair

    printf("Bienvenue dans la CLI P2P Auction !\n");
    printf("Commandes : JOIN | START <prix> | BID <prix> | QUIT\n");
    printf("Port d'écoute local: %d\n", port);

    // Utilise network.c pour la création du socket multicast
    int udp_sock = create_multicast_socket(MCAST_ADDR, local.port);
    if (udp_sock < 0) {
        fprintf(stderr, "[ERREUR] Echec création socket multicast\n");
        return 1;
    }

    // Variable globale pour stocker le numéro de vente courant
    uint32_t current_numv = 0;
    
    while (1) {
        // Réception non bloquante de messages UDP (pour détecter CODE 8 et 10, etc.)
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(udp_sock, &readfds);
        struct timeval tv = {0, 100000}; // 0.1s timeout
        int ready = select(udp_sock+1, &readfds, NULL, NULL, &tv);
        if (ready > 0 && FD_ISSET(udp_sock, &readfds)) {
            unsigned char buf[64];
            struct sockaddr_in6 src_addr;
            socklen_t addrlen = sizeof(src_addr);
            ssize_t n = recvfrom(udp_sock, buf, sizeof(buf), 0, (struct sockaddr*)&src_addr, &addrlen);
            if (n > 0) {
                // Affiche les messages reçus
                if (buf[0] == 8 && n >= 11) { // CODE 8: début de vente
                    uint16_t id_superviseur;
                    uint32_t numv, prix;
                    memcpy(&id_superviseur, buf+1, 2);
                    memcpy(&numv, buf+3, 4);
                    memcpy(&prix, buf+7, 4);
                    id_superviseur = ntohs(id_superviseur);
                    numv = ntohl(numv);
                    prix = ntohl(prix);
                    printf("[RECU] Nouvelle vente: NUMV=%u, superviseur=%u, prix initial=%u\n", numv, id_superviseur, prix);
                    current_numv = numv;
                } else if (buf[0] == 10 && n >= 11) {
                    printf("[RECU] Enchère acceptée (CODE 10)\n");
                } else if (buf[0] == 14 && n >= 11) {
                    printf("[RECU] Enchère concurrente (CODE 14)\n");
                } else if (buf[0] == 15 && n >= 11) {
                    printf("[RECU] Enchère invalide (CODE 15)\n");
                } else if (buf[0] == 9 && n >= 11) {
                    printf("[RECU] BID d'un pair\n");
                } // Ajoute d'autres cas si besoin
            }
        }

        printf("> ");
        if (!fgets(cmd, CMD_LEN, stdin)) break;

        if (strncmp(cmd, "JOIN", 4) == 0) {
            printf("-> Découverte du réseau (JOIN)...\n");
            struct sockaddr_in6 mcast_addr = {0};
            mcast_addr.sin6_family = AF_INET6;
            mcast_addr.sin6_port = htons(MCAST_PORT);
            inet_pton(AF_INET6, MCAST_ADDR, &mcast_addr.sin6_addr);
            handle_code3_discovery(udp_sock, &mcast_addr, local.id, local.port);
            printf("Message CODE 3 envoyé (JOIN)\n");
            // TODO: écouter les réponses CODE 4 (recvfrom)
        }
        else if (strncmp(cmd, "START", 5) == 0) {
            int prix = atoi(cmd + 6);
            printf("-> Démarrage d'une vente à %d\n", prix);
            broadcast_auction_start(local.id, prix); // id_superviseur = local.id
        }
        else if (strncmp(cmd, "BID", 3) == 0) {
            int prix = atoi(cmd + 4);
            printf("-> Enchère proposée : %d\n", prix);
            if (current_numv == 0) {
                printf("Aucune vente active détectée, impossible d'enchérir.\n");
            } else {
                broadcast_bid(local.id, current_numv, prix);
                printf("[INFO] Enchère envoyée sur la vente NUMV=%u\n", current_numv);
            }
        }
        else if (strncmp(cmd, "QUIT", 4) == 0) {
            printf("Fermeture de la CLI.\n");
            break;
        }
        else {
            printf("Commande inconnue.\n");
        }
    }

    close(udp_sock);
    printf("A bientôt !\n");
    return 0;
}