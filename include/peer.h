#ifndef PEER_H
#define PEER_H

#include <stdint.h>
#include <netinet/in.h>

#define MAX_PEERS 8
#define PUBKEY_SIZE 64  // Taille pour la clé publique

// Structure représentant un pair
typedef struct {
    uint32_t id;                        // Identifiant unique du pair
    struct in6_addr ip;                 // Adresse IPv6 du pair
    uint16_t port;                      // Port d'écoute du pair
    unsigned char pubkey[PUBKEY_SIZE];  // Clé publique (pour extensions futures)
} Peer;

// Liste des pairs connus
typedef struct {
    Peer peers[MAX_PEERS];
    int count;
} PeerList;

// Initialise un pair local à partir de l'ID, IP et port
void create_local_peer(Peer *local, uint32_t id, struct in6_addr ip, uint16_t port);

#endif // PEER_H
