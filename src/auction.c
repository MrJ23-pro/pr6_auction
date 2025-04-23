#include "auction.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <time.h>
#include <stdbool.h>




/**
 * Définition des constantes pour le nombre maximum de ventes et l'adresse de multidiffusion.
 * MAX_AUCTIONS : nombre maximum de ventes actives pouvant être gérées simultanément.
 * ENCHERES_IPV6 : adresse de multidiffusion pour les messages de vente.
 * ENCHERES_PORT : port utilisé pour les messages de vente.
 */
/// ATTENTION NORMALEMTN ON PEUT PAS ETRE EN ACCORD ON PEUT FACILEMENT CHANGER
// OBLIGER DE CHANGER ÇA
#define MAX_AUCTIONS 8
#define ENCHERES_IPV6 "ff15::1"   // Exemple d'adresse de multidiffusion
#define ENCHERES_PORT 12345        // Exemple de port

/**
 * Définition des variables globales.
 * mon_id : identifiant unique du superviseur, à définir dans le code principal.
 * mode_verbeux : mode de fonctionnement, 0 pour silencieux, 1 pour verbeux.
 */
extern uint16_t mon_id;           // À définir dans le code principal
int mode_verbeux;          // 0: silencieux, 1: verbeux  pour debugger 

/**
 * Définition des variables statiques pour gérer les ventes.
 * compteur_ventes : compteur interne pour générer des numéros uniques de vente.
 * ventes_actives : tableau des ventes actives, de taille MAX_AUCTIONS.
 * nb_ventes_actives : nombre de ventes actives en cours.
 */
static uint32_t compteur_ventes = 0; // Compteur interne pour générer des numéros uniques
static Auction ventes_actives[MAX_AUCTIONS];
static int nb_ventes_actives = 0;

/**
 * Fonction utilitaire pour ajouter une vente à la liste des ventes actives.
 *  vente : structure Auction représentant la vente à ajouter.
 * return 0 si l'ajout est réussi, -1 si le nombre maximum de ventes est atteint.
 */
static int ajouter_vente(Auction* vente) {
    // Vérification si le nombre maximum de ventes est atteint
    if (nb_ventes_actives >= MAX_AUCTIONS) return -1;
    // Ajout de la vente au tableau des ventes actives
    ventes_actives[nb_ventes_actives++] = *vente;
    return 0;
}

// Convertit un uint32_t en big-endian (réseau)
static void write_uint32_be(uint32_t val, unsigned char *buf) {
    uint32_t net_val = htonl(val);
    memcpy(buf, &net_val, sizeof(net_val));
}

// Convertit un uint16_t en big-endian (réseau)
static void write_uint16_be(uint16_t val, unsigned char *buf) {
    uint16_t net_val = htons(val);
    memcpy(buf, &net_val, sizeof(net_val));
}

// Démarre une vente aux enchères
void start_auction(Auction* auction, uint32_t numero_vente, uint16_t id_superviseur, uint32_t prix_initial, int duree_expiration) {
    // Génère le numéro unique de la vente
    compteur_ventes++;
    uint32_t numv = ((uint32_t)id_superviseur << 16) | (compteur_ventes & 0xFFFF);

    // Initialise la structure Auction
    auction->numero_vente = numv;
    auction->id_superviseur = id_superviseur;
    auction->prix_initial = prix_initial;
    auction->prix_courant = prix_initial;
    auction->id_meilleur_encherisseur = 0; // Pas d'enchérisseur au début
    auction->active = true;
    auction->derniere_activite = time(NULL);
    auction->duree_expiration = duree_expiration;

    // Ajoute la vente à la liste des ventes actives
    if (ajouter_vente(auction) != 0) {
        // Erreur si trop de ventes actives
        if (mode_verbeux)
            fprintf(stderr, "[ERREUR] Nombre maximal de ventes atteintes.\n");
        return;
    }

    // Prépare le message de création de vente (CODE=8)
    unsigned char msg[1+2+4+4];
    msg[0] = 8; // CODE
    write_uint16_be(id_superviseur, msg+1); // ID
    write_uint32_be(numv, msg+3);           // NUMV
    write_uint32_be(prix_initial, msg+7);   // PRIX

    // Prépare l'adresse de multidiffusion IPv6
    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);

    // Crée une socket UDP IPv6
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        if (mode_verbeux)
            perror("[ERREUR] Création socket UDP");
        return;
    }

    // Envoie le message sur le réseau
    int sent = sendto(sock, msg, sizeof(msg), 0, (struct sockaddr*)&addr, sizeof(addr));
    if (sent != sizeof(msg)) {
        if (mode_verbeux)
            perror("[ERREUR] Échec multidiffusion vente");
        close(sock);
        return;
    }
    close(sock);

    // Affiche un message si le mode verbeux est activé
    if (mode_verbeux) {
        printf("[INFO] Vente créée : NUMV=%u, ID superviseur=%u, prix initial=%u\n", numv, id_superviseur, prix_initial);
    }
}




// Diffuse le début d'une vente aux enchères en multicast (CODE 8)
void broadcast_auction_start(uint16_t id_superviseur, uint32_t prix_initial) {
    // Génère le numéro unique NUMV (ID superviseur sur 16 bits + compteur local sur 16 bits)
    static uint32_t cpt = 0; // Compteur interne statique propre à la fonction
    cpt++;
    uint32_t numv = ((uint32_t)id_superviseur << 16) | (cpt & 0xFFFF);

    // Prépare le message CODE 8 : | CODE | ID | NUMV | PRIX |
    unsigned char msg[1 + 2 + 4 + 4];
    msg[0] = 8; // CODE
    write_uint16_be(id_superviseur, msg + 1); // ID (2 octets)
    write_uint32_be(numv, msg + 3);           // NUMV (4 octets)
    write_uint32_be(prix_initial, msg + 7);   // PRIX (4 octets)

    // Prépare l'adresse de multidiffusion IPv6
    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);

    // Crée la socket UDP IPv6
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        if (mode_verbeux)
            perror("[ERREUR] Création socket UDP");
        return;
    }

    // Option : autoriser la multidiffusion sur toutes les interfaces
    int hop = 1; // Limite de portée (TTL pour IPv6)
    setsockopt(sock, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hop, sizeof(hop));

    // Envoie le message en multicast
    int sent = sendto(sock, msg, sizeof(msg), 0, (struct sockaddr*)&addr, sizeof(addr));
    if (sent != sizeof(msg)) {
        if (mode_verbeux)
            perror("[ERREUR] Échec envoi multicast vente");
        close(sock);
        return;
    }
    close(sock);

    // Mode verbeux : affiche les détails de l'envoi
    if (mode_verbeux) {
        printf("[INFO] Diffusion CODE8 : NUMV=%u, ID=%u, PRIX=%u\n", numv, id_superviseur, prix_initial);
    }
}

