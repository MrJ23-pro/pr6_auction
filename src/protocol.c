#include "../include/peer.h"
#include "../include/log.h"  // Ajout nécessaire
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

// Appelle cette fonction dans la boucle de réception réseau
void handle_peer_protocol(int udp_sock, PeerList *peerlist, unsigned char *buf, ssize_t n, struct sockaddr_in6 *src) {
    (void)n;
    if (buf[0] == 16) { // PING reçu
        uint8_t ack[1] = {17};
        sendto(udp_sock, ack, 1, 0, (struct sockaddr*)src, sizeof(*src));
        verbose_printf("[PROTO] PING reçu, ACK envoyé\n");
    } else if (buf[0] == 17) { // ACK reçu
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p) {
            p->last_seen = time(NULL);
            p->actif = 1;
            verbose_printf("[PROTO] ACK reçu de pair %u, marqué actif\n", p->id);
        }
    } else if (buf[0] == 18) { // INACTIF
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p) {
            p->actif = 0;
            verbose_printf("[PROTO] Notification d'inactivité reçue pour pair %u\n", p->id);
        }
    } else if (buf[0] == 13) { // QUIT reçu
        handle_code13(buf, n, src, peerlist);
    }
}
