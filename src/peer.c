#include "../include/peer.h"
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include "../include/log.h"
#include <errno.h>
#include <arpa/inet.h>

extern uint16_t mon_id;  // ← AJOUTE CECI


// Envoie un PING (CODE 16) à un pair
void peer_send_ping(int udp_sock, Peer *p) {
    uint8_t msg[1] = {16}; // CODE 16 = PING
    struct sockaddr_in6 dest = p->addr;
    
    int sent = sendto(udp_sock, msg, 1, 0, (struct sockaddr*)&dest, sizeof(dest));
    if (sent < 0) {
        verbose_printf("[PING] Erreur envoi PING à %u: %s\n", p->id, strerror(errno));
    } else {
        p->last_ping = time(NULL);
        // Message PING moins verbeux (seulement en mode très verbeux)
        if (mode_verbeux > 1) {
            verbose_printf("[PING] Envoyé à pair ID=%u, port=%u (retour=%d)\n", 
                          p->id, ntohs(dest.sin6_port), sent);
        }
    }
}

// Marque un pair comme inactif
void peer_mark_inactive(Peer *p) {
    p->actif = 0;
    verbose_printf("[PEER] Pair ID=%u marqué comme inactif\n", p->id);
}

// Variable externe déclarée dans main.c
// Boucle utilitaire pour pinger tous les pairs actifs
void peer_ping_all(int udp_sock, PeerList *plist) {
    time_t now = time(NULL);
    for (int i = 0; i < plist->count; ++i) {
        // Ne pas pinger soi-même
        if (plist->peers[i].id == mon_id) {
            // Mise à jour de last_seen pour éviter de se marquer comme inactif
            plist->peers[i].last_seen = now;
            continue;
        }
        
        if (plist->peers[i].actif) {
            // Envoie un ping à chaque pair actif (la fréquence est contrôlée par la boucle principale)
            peer_send_ping(udp_sock, &plist->peers[i]);
            plist->peers[i].last_ping = now;
            // Message PING moins verbeux (seulement en mode très verbeux)
            if (mode_verbeux > 1) {
                log_info("[PING ALL] Ping pair ID=%u", plist->peers[i].id);
            }
        }
    }
}

// Recherche un Peer par adresse
Peer* peerlist_find_by_addr(PeerList *plist, struct sockaddr_in6 *addr) {
    for (int i = 0; i < plist->count; ++i) {
        if (memcmp(&plist->peers[i].addr, addr, sizeof(struct sockaddr_in6)) == 0)
            return &plist->peers[i];
    }
    return NULL;
}

// Initialise une PeerList vide
void peerlist_init(PeerList *plist) {
    plist->count = 0;
}

// Initialise un Peer avec id, ip, port, pubkey optionnelle ( a utiliser dans le sprint 3)
void peer_init(Peer *p, uint32_t id, struct in6_addr ip, uint16_t port, const unsigned char *pubkey) {
    memset(&(p->addr), 0, sizeof(p->addr));
    p->addr.sin6_family = AF_INET6;
    p->addr.sin6_addr = ip;
    p->addr.sin6_port = htons(port);
    p->last_seen = time(NULL);
    p->last_ping = 0;  // Initialise à 0 pour permettre le premier ping immédiatement
    p->actif = 1;
    p->est_superviseur = 0;
    p->id = id;
    p->ip = ip;
    p->port = port;
    if (pubkey) memcpy(p->pubkey, pubkey, PUBKEY_SIZE);
    else memset(p->pubkey, 0, PUBKEY_SIZE);
}

// Ajoute un Peer à la PeerList (retourne 0 si succès, -1 si plein)
int peerlist_add(PeerList *plist, const Peer *p) {
    // Vérifie si le pair existe déjà (même ID ou même adresse)
    for (int i = 0; i < plist->count; ++i) {
        if (plist->peers[i].id == p->id) {
            // Mise à jour du last_seen si le pair existe déjà
            plist->peers[i].last_seen = time(NULL);
            plist->peers[i].actif = 1;  // Réactive le pair s'il était inactif
            verbose_printf("[PEERLIST] Mise à jour du pair existant ID=%u\n", p->id);
            return 0;
        }
    }

    if (plist->count >= MAX_PEERS) return -1;
    
    // Copie du pair avec le temps actuel
    plist->peers[plist->count] = *p;
    plist->peers[plist->count].last_seen = time(NULL);  // Mise à jour explicite
    plist->peers[plist->count].actif = 1;  // S'assurer qu'il est marqué comme actif
    plist->count++;
    
    verbose_printf("[PEERLIST] Pair ID=%u ajouté à la liste\n", p->id);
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
void create_local_peer(Peer *local, uint32_t id, struct in6_addr ip, int port) {
    peer_init(local, id, ip, port, NULL);
}

#include <stdbool.h>

#define LOG_SPAM_INTERVAL 5  // secondes

void peerlist_keep_alive(PeerList *plist, uint32_t id) {
    static time_t last_log_time[MAX_PEERS] = {0}; // Anti-spam log
    time_t now = time(NULL);

    for (int i = 0; i < plist->count; ++i) {
        if (plist->peers[i].id == id) {
            plist->peers[i].last_seen = now;
            plist->peers[i].actif = 1;

            // Affichage anti-spam
            if (now - last_log_time[i] >= LOG_SPAM_INTERVAL) {
                if (plist->peers[i].est_superviseur) {
                    verbose_printf("[PEER] Pair %u est superviseur de ventes actives, maintenu actif\n", id);
                } else {
                    verbose_printf("[PEER] Pair %u maintenu actif (délai de grâce après ventes)\n", id);
                }
                last_log_time[i] = now;
            }

            return;
        }
    }
}
