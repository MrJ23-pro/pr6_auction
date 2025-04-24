#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "peer.h"
#include "message.h"

#define CMD_LEN 64
#define MCAST_ADDR "ff15::1"
#define MCAST_PORT 12345

int main() {
    char cmd[CMD_LEN];
    Peer local;
    PeerList plist;
    peerlist_init(&plist);

    // Initialisation du pair local (à personnaliser pour chaque terminal)
    struct in6_addr local_ip;
    inet_pton(AF_INET6, "::1", &local_ip); // Remplace par l'IP réelle si besoin
    create_local_peer(&local, 1, local_ip, MCAST_PORT + (rand() % 100)); // ID/port différents pour chaque pair

    printf("Bienvenue dans la CLI P2P Auction !\n");
    printf("Commandes : JOIN | START <prix> | BID <prix> | QUIT\n");

    // Prépare le socket UDP pour JOIN
    int udp_sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (udp_sock < 0) {
        perror("socket");
        return 1;
    }
    struct sockaddr_in6 mcast_addr = {0};
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(MCAST_PORT);
    inet_pton(AF_INET6, MCAST_ADDR, &mcast_addr.sin6_addr);

    while (1) {
        printf("> ");
        if (!fgets(cmd, CMD_LEN, stdin)) break;

        if (strncmp(cmd, "JOIN", 4) == 0) {
            printf("-> Découverte du réseau (JOIN)...\n");
            handle_code3_discovery(udp_sock, &mcast_addr, local.id, local.port);
            printf("Message CODE 3 envoyé (JOIN)\n");
            // TODO: écouter les réponses CODE 4 (recvfrom)
        }
        else if (strncmp(cmd, "START", 5) == 0) {
            int prix = atoi(cmd + 6);
            printf("-> Démarrage d'une vente à %d\n", prix);
            // TODO: envoyer message de début de vente (broadcast_auction_start)
        }
        else if (strncmp(cmd, "BID", 3) == 0) {
            int prix = atoi(cmd + 4);
            printf("-> Enchère proposée : %d\n", prix);
            // TODO: envoyer message d'enchère (handle_incoming_bid)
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