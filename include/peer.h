#ifndef PEER_H
#define PEER_H

#include <stdint.h>
#include <netinet/in.h>
#include <stdbool.h>

#define MAX_PEERS 8
#define PUBKEY_SIZE 64  // Taille pour la clé publique
#define TIMEOUT 80  // Délai avant de marquer un pair comme inactif (augmenté à 30 secondes pour les tests)

// Structure représentant un pair
typedef struct {
    uint32_t id;                        // Identifiant unique du pair
    struct in6_addr ip;                 // Adresse IPv6 du pair
    uint16_t port;                      // Port d'écoute du pair
    unsigned char pubkey[PUBKEY_SIZE];  // Clé publique (pour extensions futures)
    struct sockaddr_in6 addr;           // Adresse complète (pour envoi direct)
    time_t last_seen;                   // Dernière activité (ACK)
    time_t last_ping;                   // Dernier envoi de ping
    int actif;                          // 1 = actif, 0 = inactif
} Peer;

// Liste des pairs connus
typedef struct {
    Peer peers[MAX_PEERS];
    int count;
} PeerList;

// Fonctions de gestion des pairs
void peerlist_init(PeerList *plist);
void peer_init(Peer *p, uint32_t id, struct in6_addr ip, uint16_t port, const unsigned char *pubkey);
int peerlist_add(PeerList *plist, const Peer *p);
Peer *peerlist_find_by_id(PeerList *plist, uint32_t id);
void create_local_peer(Peer *local, uint32_t id, struct in6_addr ip, int port);

// --- Fonctions P2P robustesse ---
void peer_send_ping(int udp_sock, Peer *p);
void peer_mark_inactive(Peer *p, PeerList *plist);
void peer_ping_all(int udp_sock, PeerList *plist);
Peer* peerlist_find_by_addr(PeerList *plist, struct sockaddr_in6 *addr);
int peer_is_active(Peer *p);
int peerlist_remove_inactive(PeerList *plist, uint16_t mon_id);
void peerlist_actually_remove_inactive(PeerList *plist, uint16_t mon_id);

#endif // PEER_H