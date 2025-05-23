#include "../include/peer.h"
#include "../include/log.h"  // Ajout nécessaire
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <errno.h>
#include <arpa/inet.h>
#include "auction.h"  // 👈 rend visible le type Auction et ventes_actives


// Appelle cette fonction dans la boucle de réception réseau
void handle_peer_protocol(int udp_sock, PeerList *peerlist, unsigned char *buf, ssize_t n, struct sockaddr_in6 *src) {
    if (n < 1) return; // Message vide
    
    // Afficher les messages seulement pour les codes autres que PING/ACK en mode normal
    if (mode_verbeux > 1 || (buf[0] != 16 && buf[0] != 17)) {
        char addrstr[INET6_ADDRSTRLEN];
        inet_ntop(AF_INET6, &(src->sin6_addr), addrstr, INET6_ADDRSTRLEN);
        verbose_printf("[PROTO] Message reçu code=%d depuis %s:%d\n", 
                      buf[0], addrstr, ntohs(src->sin6_port));
    }

    if (buf[0] == 16) { // PING reçu
        uint8_t ack[1] = {17}; // CODE 17 = ACK
        int sent = sendto(udp_sock, ack, 1, 0, (struct sockaddr*)src, sizeof(*src));
        if (sent < 0) {
            verbose_printf("[PROTO] Erreur envoi ACK: %s\n", strerror(errno));
        } else if (mode_verbeux > 1) {
            verbose_printf("[PROTO] PING reçu, ACK envoyé (retour=%d)\n", sent);
        }
    }  else if (buf[0] == 17) { // ACK reçu
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p) {
            p->last_seen = time(NULL);
            // Afficher le message seulement si le pair était inactif
            if (!p->actif) {
                p->actif = 1;
                verbose_printf("[PROTO] ACK reçu de pair %u, marqué actif\n", p->id);
            }
        } else {
            verbose_printf("[PROTO] ACK reçu d'un pair inconnu\n");
        }
    } else if (buf[0] == 18) { // INACTIF
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p) {
            p->actif = 0;
            verbose_printf("[PROTO] Notification d'inactivité reçue pour pair %u\n", p->id);
            
            // Vérifie si ce pair était superviseur d'une vente active
            extern int nb_ventes_actives;
            extern void send_code_16(uint16_t superviseur_id, uint32_t numv);
            for (int i = 0; i < nb_ventes_actives; ++i) {
    if (ventes_actives[i].id_superviseur == p->id && ventes_actives[i].active) {
        log_info("[PEER] Pair %u impliqué dans la vente active %u\n", p->id, ventes_actives[i].numero_vente);
        ventes_actives[i].active = 0;  // Marquer comme terminée
        send_code_16(p->id, ventes_actives[i].numero_vente);
    }
}

        }
    }
}
