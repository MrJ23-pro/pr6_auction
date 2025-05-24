#include "../include/peer.h"
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include "../include/log.h"

// Variables externes déclarées dans main.c
extern uint32_t mon_id;
extern int mode_verbeux;

// Envoie un PING (CODE 5) à un pair
void peer_send_ping(int udp_sock, Peer *p) {
    uint8_t msg[1] = {5}; // Utiliser CODE 5 pour les pings
    sendto(udp_sock, msg, 1, 0, (struct sockaddr*)&(p->addr), sizeof(p->addr));
    p->last_ping = time(NULL);
    // verbose_printf("[PING] Envoyé à pair ID=%u, port=%u\n", p->id, p->port);
}

// Marque un pair comme inactif
void peer_mark_inactive(Peer *p) {
    p->actif = 0;
    printf("[INFO] Pair ID=%u a quitté le système (inactif)\n", p->id);
    verbose_printf("[PEER] Pair ID=%u marqué comme inactif\n", p->id);
}

// Vérifie si un pair est actif en fonction de son dernier temps d'activité
int peer_is_active(Peer *p) {
    time_t now = time(NULL);
    return (now - p->last_seen) <= TIMEOUT;
}

// Supprime les pairs inactifs de la liste
// Retourne le nombre de pairs supprimés
// Note: Cette fonction ne supprime plus immédiatement les pairs inactifs
// pour permettre de vérifier d'abord s'ils sont superviseurs d'une vente
int peerlist_remove_inactive(PeerList *plist, uint16_t mon_id) {
    int removed = 0;    
    int i = 0;
    
    // Compter le nombre de pairs inactifs pour le rapport
    for (i = 0; i < plist->count; i++) {
        // Ne pas compter notre propre ID
        if (plist->peers[i].id == mon_id) {
            continue;
        }
        
        // Si le pair est inactif, l'ajouter au compteur
        if (!plist->peers[i].actif) {
            removed++;
        }
    }
    
    // Ne plus supprimer les pairs inactifs ici
    // Cela sera fait plus tard, après avoir vérifié s'ils sont superviseurs
    
    return removed;
}

// Supprime réellement les pairs inactifs de la liste
// À appeler après avoir vérifié s'ils sont superviseurs
void peerlist_actually_remove_inactive(PeerList *plist, uint16_t mon_id) {
    int i = 0;
    
    while (i < plist->count) {
        // Ne pas supprimer notre propre ID
        if (plist->peers[i].id == mon_id) {
            i++;
            continue;
        }
        
        // Si le pair est inactif, le supprimer de la liste
        if (!plist->peers[i].actif) {
            // Afficher un message indiquant que le pair a été supprimé
            verbose_printf("[PEERLIST] Pair ID=%u supprimé de la liste\n", plist->peers[i].id);
            
            // Décaler tous les éléments suivants vers la gauche
            for (int j = i; j < plist->count - 1; j++) {
                plist->peers[j] = plist->peers[j + 1];
            }
            
            // Décrémenter le compteur de pairs
            plist->count--;
            
            // Ne pas incrémenter i car nous avons décalé les éléments
        } else {
            i++;
        }
    }
}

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
            // N'envoyer un ping que si le dernier ping a été envoyé il y a plus de 5 secondes
            // ou si c'est un nouveau pair (last_ping == 0)
            if (plist->peers[i].last_ping == 0 || (now - plist->peers[i].last_ping) > 5) {
                peer_send_ping(udp_sock, &plist->peers[i]);
                plist->peers[i].last_ping = now;
                // verbose_printf("[PING ALL] Ping pair ID=%u\n", plist->peers[i].id);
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

// Initialise un Peer avec id, ip, port, pubkey optionnelle
void peer_init(Peer *p, uint32_t id, struct in6_addr ip, uint16_t port, const unsigned char *pubkey) {
    memset(&(p->addr), 0, sizeof(p->addr));
    p->addr.sin6_family = AF_INET6;
    p->addr.sin6_addr = ip;
    p->addr.sin6_port = htons(port);
    
    // Initialiser last_seen et last_ping avec le temps actuel
    // pour éviter que le pair ne soit marqué comme inactif trop rapidement
    time_t now = time(NULL);
    p->last_seen = now;
    p->last_ping = now;  // Déjà considéré comme pingé
    
    p->actif = 1;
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
        if (plist->peers[i].id == p->id ||
            memcmp(&plist->peers[i].addr, &p->addr, sizeof(struct sockaddr_in6)) == 0) {
            verbose_printf("[PEERLIST] Pair ID=%u déjà dans la liste, pas ajouté\n", p->id);
            return -1;
        }
    }

    if (plist->count >= MAX_PEERS) return -1;
    plist->peers[plist->count++] = *p;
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
