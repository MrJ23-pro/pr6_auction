#include "../include/peer.h"
#include <string.h>

// Initialise une PeerList vide
void peerlist_init(PeerList *plist) {
    plist->count = 0;
}

// Initialise un Peer avec id, ip, port, pubkey optionnelle ( a utiliser dans le sprint 3)
void peer_init(Peer *p, uint32_t id, struct in6_addr ip, uint16_t port, const unsigned char *pubkey) {
    p->id = id;
    p->ip = ip;
    p->port = port;
    if (pubkey) memcpy(p->pubkey, pubkey, PUBKEY_SIZE);
    else memset(p->pubkey, 0, PUBKEY_SIZE);
}

// Ajoute un Peer à la PeerList (retourne 0 si succès, -1 si plein)
int peerlist_add(PeerList *plist, const Peer *p) {
    if (plist->count >= MAX_PEERS) return -1;
    plist->peers[plist->count++] = *p;
    return 0;
}

// Recherche un Peer par id dans la PeerList (retourne pointeur ou NULL)
Peer *peerlist_find_by_id(PeerList *plist, uint32_t id) {
    for (int i = 0; i < plist->count; ++i) {
        if (plist->peers[i].id == id) return &plist->peers[i];
    }
    return NULL;
}

// Initialise le pair local à partir de l'ID, IP et port
void create_local_peer(Peer *local, uint32_t id, struct in6_addr ip, uint16_t port) {
    peer_init(local, id, ip, port, NULL);
}
