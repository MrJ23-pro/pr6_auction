#include "../include/message.h"
#include "../include/peer.h"

#include <string.h>
#include <arpa/inet.h>
#include <unistd.h>

// CODE 3 : Envoi d'une demande de découverte (multicast)
void handle_code3_discovery(int sockfd, struct sockaddr_in6 *mcast_addr, uint32_t local_id, uint16_t local_port)
{
    Message msg = {0};
    msg.code = 3;
    msg.id = local_id;
    msg.port = htons(local_port);
    sendto(sockfd, &msg, sizeof(msg), 0, (struct sockaddr *)mcast_addr, sizeof(*mcast_addr));
}

// CODE 4 : Réponse à une découverte (unicast)
void handle_code4_response(int sockfd, struct sockaddr_in6 *dest_addr, uint32_t local_id, uint16_t local_port)
{
    Message msg = {0};
    msg.code = 4;
    msg.id = local_id;
    msg.port = htons(local_port);
    sendto(sockfd, &msg, sizeof(msg), 0, (struct sockaddr *)dest_addr, sizeof(*dest_addr));
}

// CODE 5 : Ajout d'un pair à la PeerList (intégration via TCP)
void handle_code5_join(int tcp_fd, PeerList *plist, Peer *new_peer)
{
    peerlist_add(plist, new_peer);
    // Envoie une confirmation (CODE 7)
    Message msg = {0};
    msg.code = 7;
    msg.id = new_peer->id;
    send(tcp_fd, &msg, sizeof(msg), 0);
}

// CODE 7 : Finalisation de l'intégration (confirmation via TCP)
void handle_code7_finalize(int tcp_fd, Peer *peer)
{
    Message msg = {0};
    msg.code = 7;
    msg.id = peer->id;
    send(tcp_fd, &msg, sizeof(msg), 0);
}