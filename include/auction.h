#ifndef AUCTION_H
#define AUCTION_H

#define ENCHERES_IPV6 "ff15::1"
#define ENCHERES_PORT 12345

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "peer.h"

// Structure représentant une vente aux enchères

typedef struct {
    uint32_t numero_vente;           // Numéro unique de la vente
    uint16_t id_superviseur;         // ID du pair superviseur de la vente
    uint32_t prix_initial;           // Prix initial de la vente
    uint32_t prix_courant;           // Prix actuel de l'enchère
    uint16_t id_meilleur_encherisseur; // ID du meilleur enchérisseur actuel
    bool active;                     // État de la vente (en cours/terminée)
    time_t derniere_activite;        // Timestamp de la dernière activité
    int duree_expiration;  
    bool code11_envoye;          // Durée maximale sans nouvelle enchère (secondes)
    bool code12_envoye;
    char nom_produit[64];           // Nom du produit mis en vente
} Auction;

// Prototypes des fonctions de gestion d'une vente aux enchères
void start_auction(Auction* auction, uint32_t numero_vente, uint16_t id_superviseur, uint32_t prix_initial, int duree_expiration);
bool handel_auction_bid(Auction* auction, uint16_t id_encherisseur, uint32_t prix_enchere, time_t temps_actuel);
void end_auction(Auction* auction);
// Prototype pour la diffusion du début de vente
// Retourne le numéro de vente généré
uint32_t broadcast_auction_start(int udp_sock, uint16_t id_superviseur, uint32_t prix_initial, const char* nom_produit);
void broadcast_bid(int udp_sock, uint16_t id_encherisseur, uint32_t numv, uint32_t prix);
int ajouter_vente(Auction *vente);

// Accès aux ventes actives pour les tests
extern Auction ventes_actives[];
extern int nb_ventes_actives;
// Fonctions utilitaires pour les tests
void write_uint16_be(uint16_t val, unsigned char *buf);
void write_uint32_be(uint32_t val, unsigned char *buf);
void handle_incoming_bid(const unsigned char *msg, size_t msg_len, PeerList *peerlist);


// --- Gestion CODE 11/12 (fin de vente)
void send_code_11(uint16_t id_superviseur, uint32_t numv, uint32_t prix);
void send_code_12(uint16_t id_gagnant, uint32_t numv, uint32_t prix);
void handle_code_11(const unsigned char *msg, size_t msg_len);
void handle_code_12(const unsigned char *msg, size_t msg_len);
void superviseur_check_fin_vente();
void send_code_16(uint16_t superviseur_id, uint32_t numv);
void handle_code_16(const unsigned char *msg, size_t msg_len);
bool pair_est_superviseur(uint16_t id);


#endif // AUCTION_H

