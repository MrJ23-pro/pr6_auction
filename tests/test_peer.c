#include "../include/peer.h"
#include "../include/message.h"
#include <stdio.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

int main() {
    // Simule la création d'un pair local
    Peer local;
    struct in6_addr ip;
    inet_pton(AF_INET6, "::1", &ip);
    create_local_peer(&local, 42, ip, 12345);

    // Simule une PeerList
    PeerList plist;
    peerlist_init(&plist);

    // Simule l'ajout d'un pair distant
    Peer remote;
    inet_pton(AF_INET6, "fe80::1", &ip);
    peer_init(&remote, 99, ip, 54321, NULL);

    // Ajoute le pair distant à la PeerList via le handler CODE 5
    int fake_tcp_fd[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fake_tcp_fd) == -1) {
        perror("socketpair");
        return 1;
    }
    handle_code5_join(fake_tcp_fd[0], &plist, &remote);

    // Vérifie que le pair a bien été ajouté
    Peer *found = peerlist_find_by_id(&plist, 99);
    if (found) {
        printf("Peer ajouté : id=%u, port=%u\n", found->id, found->port);
    } else {
        printf("Erreur : pair non ajouté\n");
    }

    // Simule l'envoi d'une découverte (CODE 3) sur un socket UDP local
    int udp_sock = socket(AF_INET6, SOCK_DGRAM, 0);
    struct sockaddr_in6 mcast_addr = {0};
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(12345);
    inet_pton(AF_INET6, "ff15::1", &mcast_addr.sin6_addr);

    handle_code3_discovery(udp_sock, &mcast_addr, local.id, local.port);
    printf("Message CODE 3 envoyé (simulation)\n");

    // Simule la réponse à une découverte (CODE 4)
    handle_code4_response(udp_sock, &mcast_addr, remote.id, remote.port);
    printf("Message CODE 4 envoyé (simulation)\n");

    // Simule la finalisation (CODE 7)
    handle_code7_finalize(fake_tcp_fd[0], &remote);
    printf("Message CODE 7 envoyé (simulation)\n");

    close(fake_tcp_fd[0]);
    close(fake_tcp_fd[1]);
    close(udp_sock);

    return 0;
}