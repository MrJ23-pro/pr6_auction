#ifndef MESSAGE_H
#define MESSAGE_H

#include <stdint.h>
#include <netinet/in.h>
#include "peer.h"

// Structure de message générique pour le protocole P2P
typedef struct {
    uint8_t code;      // Code du message (3, 4, 5, 7, etc.)
    uint32_t id;       // Identifiant du pair
    uint16_t port;     // Port du pair
    // Ajoute d'autres champs si besoin (ex: données, signature, etc.)
} Message;

// Prototypes des handlers pour l’adhésion réseau
void handle_code3_discovery(int sockfd, struct sockaddr_in6 *mcast_addr, uint32_t local_id, uint16_t local_port);
void handle_code4_response(int sockfd, struct sockaddr_in6 *dest_addr, uint32_t local_id, uint16_t local_port); // (void)local_id; (void)local_port; dans l'implémentation
void handle_code5_join(int tcp_fd, PeerList *plist, Peer *new_peer);
void handle_code7_finalize(int tcp_fd, Peer *peer);

#endif // MESSAGE_H