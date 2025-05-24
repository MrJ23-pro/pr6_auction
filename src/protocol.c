#include "../include/peer.h"
#include "../include/log.h" // Ajout nécessaire
#include "../include/message.h" // Pour le type Message
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

// Appelle cette fonction dans la boucle de réception réseau
void handle_peer_protocol(int udp_sock, PeerList *peerlist, unsigned char *buf, ssize_t n, struct sockaddr_in6 *src)
{
    (void)n;
    if (buf[0] == 3) { // CODE 3 - Découverte de pairs
        // Quand on reçoit un CODE 3, on répond avec un CODE 4 pour indiquer notre présence
        // Le CODE 3 est juste un octet, pas besoin de traiter davantage
        extern uint32_t mon_id;
        extern int mon_tcp_port;
        
        // Envoyer un CODE 4 en réponse (notre ID et port TCP)
        Message msg = {0};
        msg.code = 4;
        msg.id = htonl(mon_id);
        msg.port = htons(mon_tcp_port);
        
        sendto(udp_sock, &msg, sizeof(msg), 0, (struct sockaddr*)src, sizeof(*src));
        verbose_printf("[DEBUG] Réponse CODE 4 envoyée avec ID=%u, PORT=%d\n", mon_id, mon_tcp_port);
    } else if (buf[0] == 16)
    { // PING reçu
        uint8_t ack[1] = {17};
        sendto(udp_sock, ack, 1, 0, (struct sockaddr *)src, sizeof(*src));
        verbose_printf("[PROTO] PING reçu, ACK envoyé\n");
    }
    else if (buf[0] == 17)
    { // ACK reçu
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p)
        {
            p->last_seen = time(NULL);
            p->actif = 1;
            verbose_printf("[PROTO] ACK reçu de pair %u, marqué actif\n", p->id);
        }
    }
    else if (buf[0] == 18)
    { // INACTIF
        Peer *p = peerlist_find_by_addr(peerlist, src);
        if (p)
        {
            p->actif = 0;
            verbose_printf("[PROTO] Notification d'inactivité reçue pour pair %u\n", p->id);
        }
    }
}
