#include "auction.h"
void liberer_superviseur(uint16_t id);
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <time.h>
#include <stdbool.h>
#include "network.h"
#include "log.h"
#include "../include/retry.h"

/**
 * Définition des constantes pour le nombre maximum de ventes et l'adresse de multidiffusion.
 * MAX_AUCTIONS : nombre maximum de ventes actives pouvant être gérées simultanément.
 * ENCHERES_IPV6 : adresse de multidiffusion pour les messages de vente.
 * ENCHERES_PORT : port utilisé pour les messages de vente.
 */
/// ATTENTION NORMALEMTN ON PEUT PAS ETRE EN ACCORD ON PEUT FACILEMENT CHANGER
// OBLIGER DE CHANGER ÇA
#define MAX_AUCTIONS 8
#define MAX_SUPERVISEURS 16 // Nombre max de superviseurs connus
#define ENCHERES_IPV6 "ff15::1" // Exemple d'adresse de multidiffusion
#define ENCHERES_PORT 12345     // Exemple de port

/**
 * Structure pour suivre l'état de chaque superviseur du réseau
 * - id : identifiant du pair
 * - occupe : true s'il supervise une vente
 * - numv_actif : numéro de la vente supervisée (0 si libre)
 * - dernier_numv : dernière vente supervisée (pour l'équilibrage)
 */
typedef struct {
    uint16_t id;
    bool occupe;
    uint32_t numv_actif;
    uint32_t dernier_numv;
} Superviseur;

Superviseur superviseurs[MAX_SUPERVISEURS];
int nb_superviseurs = 0; // À initialiser selon la découverte réseau

/**
 * Définition des variables globales.
 * mon_id : identifiant unique du superviseur, à définir dans le code principal.
 * mode_verbeux : mode de fonctionnement, 0 pour silencieux, 1 pour verbeux.
 */
extern uint16_t mon_id; // À définir dans le code principal
extern int mode_verbeux;       // 0: silencieux, 1: verbeux  pour debugger

/**
 * Définition des variables statiques pour gérer les ventes.
 * compteur_ventes : compteur interne pour générer des numéros uniques de vente.
 * ventes_actives : tableau des ventes actives, de taille MAX_AUCTIONS.
 * nb_ventes_actives : nombre de ventes actives en cours.
 */
static uint32_t compteur_ventes = 0; // Compteur interne pour générer des numéros uniques
Auction ventes_actives[MAX_AUCTIONS];
int nb_ventes_actives = 0;

// ================== GESTION DES SUPERVISEURS ==================

// ================== GESTION FIN DE VENTE (CODE 11/12) ==================
#include <sys/select.h>

#define T3_TIMEOUT 30 // Par défaut, t3=30s, à ajuster si besoin

// Prototypes internes
void send_code_11(uint16_t id_superviseur, uint32_t numv, uint32_t prix);
void send_code_12(uint16_t id_gagnant, uint32_t numv, uint32_t prix);
void handle_code_11(const unsigned char *msg, size_t msg_len);
void handle_code_12(const unsigned char *msg, size_t msg_len);
void send_code_14(int udp_sock, uint16_t id, uint32_t numv, uint32_t prix);
void send_code_15(int udp_sock, uint16_t id, uint32_t numv, uint32_t prix);
void handle_code_14(const unsigned char *msg, size_t msg_len);
void handle_code_15(const unsigned char *msg, size_t msg_len);

// Envoie CODE 14 (enchère concurrente)
void send_code_14(int udp_sock, uint16_t id, uint32_t numv, uint32_t prix) {
    unsigned char msg[11];
    msg[0] = 14;
    write_uint16_be(id, msg+1);
    write_uint32_be(numv, msg+3);
    write_uint32_be(prix, msg+7);
    send_multicast(udp_sock, msg, sizeof(msg), ENCHERES_IPV6, ENCHERES_PORT);
    if (mode_verbeux) verbose_printf("[CODE14] Enchère concurrente rejetée NUMV=%u, ID=%u, PRIX=%u\n", numv, id, prix);
}

// Envoie CODE 15 (enchère invalide)
void send_code_15(int udp_sock, uint16_t id, uint32_t numv, uint32_t prix) {
    unsigned char msg[11];
    msg[0] = 15;
    write_uint16_be(id, msg+1);
    write_uint32_be(numv, msg+3);
    write_uint32_be(prix, msg+7);
    send_multicast(udp_sock, msg, sizeof(msg), ENCHERES_IPV6, ENCHERES_PORT);
    if (mode_verbeux) verbose_printf("[CODE15] Enchère invalide rejetée NUMV=%u, ID=%u, PRIX=%u\n", numv, id, prix);
}

// Handler réception CODE 14
void handle_code_14(const unsigned char *msg, size_t msg_len) {
    if (msg_len != 11 || msg[0] != 14) { if (mode_verbeux) log_error("[ERREUR] CODE14 mal formé\n"); return; }
    uint16_t id; uint32_t numv, prix;
    memcpy(&id, msg+1, 2); id = ntohs(id);
    memcpy(&numv, msg+3, 4); numv = ntohl(numv);
    memcpy(&prix, msg+7, 4); prix = ntohl(prix);
    // Affiche seulement si c'est notre enchère qui est rejetée
    if (mon_id == id) {
        verbose_printf("[REJET] Votre enchère (NUMV=%u, PRIX=%u) a été rejetée (concurrente)\n", numv, prix);
    }
    if (mode_verbeux)
        verbose_printf("[RECU CODE14] Enchère concurrente rejetée NUMV=%u, ID=%u, PRIX=%u\n", numv, id, prix);
}

// Handler réception CODE 15
void handle_code_15(const unsigned char *msg, size_t msg_len) {
    if (msg_len != 11 || msg[0] != 15) { if (mode_verbeux) log_error("[ERREUR] CODE15 mal formé\n"); return; }
    uint16_t id; uint32_t numv, prix;
    memcpy(&id, msg+1, 2); id = ntohs(id);
    memcpy(&numv, msg+3, 4); numv = ntohl(numv);
    memcpy(&prix, msg+7, 4); prix = ntohl(prix);
    if (mon_id == id) {
        verbose_printf("[REJET] Votre enchère (NUMV=%u, PRIX=%u) a été rejetée (invalide)\n", numv, prix);
    }
    if (mode_verbeux)
        verbose_printf("[RECU CODE15] Enchère invalide rejetée NUMV=%u, ID=%u, PRIX=%u\n", numv, id, prix);
}

// Envoie CODE 11 (annonce fin de vente)
void send_code_11(uint16_t id_superviseur, uint32_t numv, uint32_t prix) {
    unsigned char msg[11];
    msg[0] = 11;
    write_uint16_be(id_superviseur, msg+1);
    write_uint32_be(numv, msg+3);
    write_uint32_be(prix, msg+7);
    
    // Créer un socket UDP pour l'envoi
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        if (mode_verbeux) verbose_printf("[ERREUR] Impossible de créer socket pour CODE 11\n");
        return;
    }
    
    // Préparer l'adresse multicast
    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);
    
    // Configurer le TTL multicast
    int hop = 1;
    setsockopt(sock, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hop, sizeof(hop));
    
    // Envoyer le message
    sendto(sock, msg, sizeof(msg), 0, (struct sockaddr *)&addr, sizeof(addr));
    
    // Ajouter au mécanisme de relance (mais sera traité spécialement)
    int ret = retry_add(REQ_CODE11, &addr, id_superviseur, ENCHERES_PORT);
    if (mode_verbeux) verbose_printf("[DEBUG] Ajout CODE 11 au mécanisme de relance: %s\n", ret == 0 ? "OK" : "ERREUR");
    
    close(sock);
    
    if (mode_verbeux) verbose_printf("[CODE11] Annonce fin vente NUMV=%u, PRIX=%u, SUP=%u\n", numv, prix, id_superviseur);
}

// Envoie CODE 12 (confirmation fin de vente)
void send_code_12(uint16_t id_gagnant, uint32_t numv, uint32_t prix) {
    unsigned char msg[11];
    msg[0] = 12;
    write_uint16_be(id_gagnant, msg+1);
    write_uint32_be(numv, msg+3);
    write_uint32_be(prix, msg+7);
    
    // Créer un socket UDP pour l'envoi
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        if (mode_verbeux) verbose_printf("[ERREUR] Impossible de créer socket pour CODE 12\n");
        return;
    }
    
    // Préparer l'adresse multicast
    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);
    
    // Configurer le TTL multicast
    int hop = 1;
    setsockopt(sock, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hop, sizeof(hop));
    
    // Envoyer le message
    sendto(sock, msg, sizeof(msg), 0, (struct sockaddr *)&addr, sizeof(addr));
    
    // Ajouter au mécanisme de relance (mais sera traité spécialement)
    int ret = retry_add(REQ_CODE12, &addr, id_gagnant, ENCHERES_PORT);
    if (mode_verbeux) verbose_printf("[DEBUG] Ajout CODE 12 au mécanisme de relance: %s\n", ret == 0 ? "OK" : "ERREUR");
    
    close(sock);
    
    if (mode_verbeux) verbose_printf("[CODE12] Vente terminée NUMV=%u, PRIX=%u, GAGNANT=%u\n", numv, prix, id_gagnant);
}

// Handler réception CODE 11
void handle_code_11(const unsigned char *msg, size_t msg_len) {
    if (msg_len != 11 || msg[0] != 11) { if (mode_verbeux) log_error("[ERREUR] CODE11 mal formé\n"); return; }
    uint16_t id_sup; uint32_t numv, prix;
    memcpy(&id_sup, msg+1, 2); id_sup = ntohs(id_sup);
    memcpy(&numv, msg+3, 4); numv = ntohl(numv);
    memcpy(&prix, msg+7, 4); prix = ntohl(prix);
    for (int i=0; i<nb_ventes_actives; ++i) {
        if (ventes_actives[i].numero_vente == numv && ventes_actives[i].active) {
            ventes_actives[i].active = false; // Marque "en clôture"
            if (mode_verbeux)
                verbose_printf("[RECU CODE11] Vente %u en clôture (prix=%u)\n", numv, prix);
            break;
        }
    }
}

// Handler réception CODE 12
void handle_code_12(const unsigned char *msg, size_t msg_len) {
    if (msg_len != 11 || msg[0] != 12) { if (mode_verbeux) log_error("[ERREUR] CODE12 mal formé\n"); return; }
    uint16_t id_gagnant; uint32_t numv, prix;
    memcpy(&id_gagnant, msg+1, 2); id_gagnant = ntohs(id_gagnant);
    memcpy(&numv, msg+3, 4); numv = ntohl(numv);
    memcpy(&prix, msg+7, 4); prix = ntohl(prix);
    for (int i=0; i<nb_ventes_actives; ++i) {
        if (ventes_actives[i].numero_vente == numv) {
            ventes_actives[i].active = false;
            if (mode_verbeux)
                verbose_printf("[RECU CODE12] Vente %u terminée. Gagnant=%u, Prix=%u\n", numv, id_gagnant, prix);
            if (mon_id == id_gagnant)
               verbose_printf("Bravo ! Vous avez gagné la vente %u au prix de %u !\n", numv, prix);
            liberer_superviseur(ventes_actives[i].id_superviseur);
            break;
        }
    }
}

// Gestion superviseur : timer t3 pour fin de vente
void superviseur_check_fin_vente() {
    time_t now = time(NULL);
    for (int i = 0; i < nb_ventes_actives; ++i) {
        Auction* v = &ventes_actives[i];
        if (!v->active || v->id_superviseur != mon_id)
            continue;

        // Si délai d'inactivité > T3 et CODE11 pas encore envoyé
        if (!v->code11_envoye && now - v->derniere_activite > v->duree_expiration) {
            send_code_11(mon_id, v->numero_vente, v->prix_courant);
            v->code11_envoye = true;
            if (mode_verbeux)
                verbose_printf("[INFO] CODE 11 envoyé pour NUMV=%u\n", v->numero_vente);
        }

        // Si CODE11 déjà envoyé ET encore inactif après 2*T3, envoie CODE12
        else if (v->code11_envoye && !v->code12_envoye &&
                 now - v->derniere_activite > 2 * v->duree_expiration) {
            uint16_t gagnant = v->id_meilleur_encherisseur ? v->id_meilleur_encherisseur : mon_id;
            uint32_t prix_final = v->prix_courant ? v->prix_courant : v->prix_initial;
            send_code_12(gagnant, v->numero_vente, prix_final);
            v->active = false;
            v->code12_envoye = true;
            liberer_superviseur(mon_id);
            if (mode_verbeux)
                verbose_printf("[INFO] CODE 12 envoyé pour NUMV=%u (fin de vente)\n", v->numero_vente);
        }
    }
}



/**
 * Ajoute un superviseur à la liste (découverte réseau ou statique)
 */
void ajouter_superviseur(uint16_t id) {
    for (int i = 0; i < nb_superviseurs; ++i) {
        if (superviseurs[i].id == id) return; // déjà présent
    }
    if (nb_superviseurs < MAX_SUPERVISEURS) {
        superviseurs[nb_superviseurs].id = id;
        superviseurs[nb_superviseurs].occupe = false;
        superviseurs[nb_superviseurs].numv_actif = 0;
        superviseurs[nb_superviseurs].dernier_numv = 0;
        nb_superviseurs++;
    }
}

/**
 * Trouve l'indice d'un superviseur libre (priorité à l'ID le plus bas)
 * Retourne -1 si aucun dispo.
 */
int trouver_superviseur_libre() {
    int idx = -1;
    uint16_t min_id = 0xFFFF;
    for (int i = 0; i < nb_superviseurs; ++i) {
        if (!superviseurs[i].occupe) {
            if (superviseurs[i].id < min_id) {
                min_id = superviseurs[i].id;
                idx = i;
            }
        }
    }
    return idx;
}

/**
 * Libère un superviseur à la fin d'une vente
 */
void liberer_superviseur(uint16_t id) {
    for (int i = 0; i < nb_superviseurs; ++i) {
        if (superviseurs[i].id == id) {
            superviseurs[i].occupe = false;
            superviseurs[i].numv_actif = 0;
            break;
        }
    }
}

/**
 * Fonction utilitaire pour ajouter une vente à la liste des ventes actives.
 *  vente : structure Auction représentant la vente à ajouter.
 * return 0 si l'ajout est réussi, -1 si le nombre maximum de ventes est atteint.
 */
int ajouter_vente(Auction *vente)
{
    // Vérification si le nombre maximum de ventes est atteint
    if (nb_ventes_actives >= MAX_AUCTIONS)
        return -1;
    // Ajout de la vente au tableau des ventes actives
    ventes_actives[nb_ventes_actives++] = *vente;
    return 0;
}

// Convertit un uint32_t en big-endian (réseau)
void write_uint32_be(uint32_t val, unsigned char *buf)
{
    uint32_t net_val = htonl(val);
    memcpy(buf, &net_val, sizeof(net_val));
}

// Convertit un uint16_t en big-endian (réseau)
void write_uint16_be(uint16_t val, unsigned char *buf)
{
    uint16_t net_val = htons(val);
    memcpy(buf, &net_val, sizeof(net_val));
}

// Démarre une vente aux enchères
/**
 * Démarre une nouvelle vente aux enchères avec attribution automatique d'un superviseur
 * - Vérifie qu'un superviseur est disponible (un pair ne peut superviser qu'une vente à la fois)
 * - Attribue la vente au superviseur libre avec l'ID le plus bas
 * - Refuse la création si tous les superviseurs sont occupés
 */
void start_auction(Auction* auction, uint32_t numero_vente, uint16_t id_superviseur, uint32_t prix_initial, int duree_expiration) {
    (void)numero_vente;
   // Vérifie si le superviseur local est déjà occupé
for (int i = 0; i < nb_superviseurs; ++i) {
    if (superviseurs[i].id == mon_id && superviseurs[i].occupe) {
        if (mode_verbeux)
           log_error("[ERREUR] Superviseur %u déjà occupé par NUMV=%u\n", mon_id, superviseurs[i].numv_actif);
        return;
    }
}

    // 🔍 Recherche d'un superviseur libre
    int idx = trouver_superviseur_libre();
    if (idx == -1) {
        if (mode_verbeux)
           log_error("[ERREUR] Tous les superviseurs sont occupés, impossible de démarrer une nouvelle vente.\n");
        return;
    }

    id_superviseur = superviseurs[idx].id;
    superviseurs[idx].occupe = true;

    // 🔢 Génère un numéro unique pour la vente
    compteur_ventes++;
    uint32_t numv = ((uint32_t)id_superviseur << 16) | (compteur_ventes & 0xFFFF);
    superviseurs[idx].numv_actif = numv;
    superviseurs[idx].dernier_numv = numv;

    // 🏗️ Initialise la structure Auction
    auction->numero_vente = numv;
    auction->id_superviseur = id_superviseur;
    auction->prix_initial = prix_initial;
    auction->prix_courant = prix_initial;
    auction->id_meilleur_encherisseur = 0;
    auction->active = true;
    auction->derniere_activite = time(NULL);
    auction->duree_expiration = duree_expiration;
    auction->code11_envoye = false;
    auction->code12_envoye = false;

    if (ajouter_vente(auction) != 0) {
        if (mode_verbeux)
           log_error("[ERREUR] Nombre maximal de ventes atteintes.\n");
        liberer_superviseur(id_superviseur);
        return;
    }

verbose_printf("[DEBUG] Nouvelle vente démarrée NUMV=%u\n", numv);

    // 📡 Prépare le message CODE 8 à envoyer
    unsigned char msg[1+2+4+4];
    msg[0] = 8;
    write_uint16_be(id_superviseur, msg+1);
    write_uint32_be(numv, msg+3);
    write_uint32_be(prix_initial, msg+7);

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);

    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        if (mode_verbeux)
           log_error("[ERREUR] Création socket UDP\n");
        liberer_superviseur(id_superviseur);
        return;
    }

    int sent = sendto(sock, msg, sizeof(msg), 0, (struct sockaddr*)&addr, sizeof(addr));
    if (sent != sizeof(msg)) {
        if (mode_verbeux)
            log_error("[ERREUR] Échec multidiffusion vente\n");
        close(sock);
        liberer_superviseur(id_superviseur);
        return;
    }
    close(sock);

    if (mode_verbeux) {
       verbose_printf("[SUPERVISION] Superviseur %u attribué à la vente %u\n", id_superviseur, numv);
        verbose_printf("[INFO] Vente créée : NUMV=%u, ID superviseur=%u, prix initial=%u\n", numv, id_superviseur, prix_initial);
    }
}


// Compteur interne du nombre de ventes initiées par ce pair (unique pour chaque pair)
static uint32_t cpt = 0;

// Diffuse le début d'une vente aux enchères en multicast (CODE 8)
// Retourne le numéro de vente généré
uint32_t broadcast_auction_start(int udp_sock, uint16_t id_superviseur, uint32_t prix_initial, const char* nom_produit)
{
    // Génère le numéro de vente unique : concaténation de l'identifiant du pair et de cpt (ex: mon_id=123, cpt=1 => numv=1231)
    cpt++;
    char numv_str[32];
    snprintf(numv_str, sizeof(numv_str), "%u%u", mon_id, cpt);
    uint32_t numv = (uint32_t)strtoul(numv_str, NULL, 10);
    // Exemple : mon_id=123, cpt=1 => numv=1231 (concaténation réelle)

    // Prépare le message CODE 8 : | CODE | ID | NUMV | PRIX | NOM_PRODUIT |
    // Inclure le nom du produit dans le message
    size_t nom_len = strlen(nom_produit);
    size_t msg_size = 1 + 2 + 4 + 4 + nom_len + 1; // +1 pour le caractère nul
    unsigned char *msg = malloc(msg_size);
    if (!msg) {
        if (mode_verbeux) verbose_printf("[ERREUR] Impossible d'allouer de la mémoire pour le message\n");
        return numv;
    }
    
    msg[0] = 8;                               // CODE
    write_uint16_be(id_superviseur, msg + 1); // ID (2 octets)
    write_uint32_be(numv, msg + 3);           // NUMV (4 octets)
    write_uint32_be(prix_initial, msg + 7);   // PRIX (4 octets)
    memcpy(msg + 11, nom_produit, nom_len + 1); // NOM_PRODUIT (taille variable + caractère nul)
    
    send_multicast(udp_sock, msg, msg_size, ENCHERES_IPV6, ENCHERES_PORT);
    free(msg);

    // Mode verbeux : affiche les détails de l'envoi
    if (mode_verbeux)
    {
        verbose_printf("[INFO] Diffusion CODE8 : NUMV=%u, ID=%u, PRIX=%u, PRODUIT='%s'\n", 
                      numv, id_superviseur, prix_initial, nom_produit);
    }
    
    // Retourne le numéro de vente généré pour être utilisé localement
    return numv;
}

// Diffuse une enchère (CODE 9) sur le réseau
#include "network.h"
void broadcast_bid(int udp_sock, uint16_t id_encherisseur, uint32_t numv, uint32_t prix)
{
    unsigned char msg[1 + 2 + 4 + 4];
    msg[0] = 9;
    write_uint16_be(id_encherisseur, msg + 1);
    write_uint32_be(numv, msg + 3);
    write_uint32_be(prix, msg + 7);
    send_multicast(udp_sock, msg, sizeof(msg), ENCHERES_IPV6, ENCHERES_PORT);
    if (mode_verbeux)
    {
        verbose_printf("[INFO] BID envoyé : NUMV=%u, ID=%u, PRIX=%u\n", numv, id_encherisseur, prix);
    }
}

// Traite une enchère reçue (CODE 9)
/**
 * Traite une enchère reçue (message CODE 9 du protocole AuctionP2P).
 * Si la vente se termine, libère le superviseur associé.
 */
void handle_incoming_bid(const unsigned char *msg, size_t msg_len) {
    if (!msg || msg_len < 11 || msg[0] != 9)
        return;

    uint16_t id_encherisseur;
    uint32_t numv, prix;
    memcpy(&id_encherisseur, msg + 1, 2);
    memcpy(&numv, msg + 3, 4);
    memcpy(&prix, msg + 7, 4);
    id_encherisseur = ntohs(id_encherisseur);
    numv = ntohl(numv);
    prix = ntohl(prix);

    if (mode_verbeux) {
        verbose_printf("[DEBUG] BID reçu : NUMV=%u, ID=%u, PRIX=%u\n", numv, id_encherisseur, prix);
    }

    Auction *vente = NULL;
    for (int i = 0; i < nb_ventes_actives; ++i) {
        if (ventes_actives[i].numero_vente == numv && ventes_actives[i].active) {
            vente = &ventes_actives[i];
            break;
        }
    }

    uint8_t code_reponse;
    if (!vente) {
        if (mode_verbeux) verbose_printf("[ERREUR] Vente NUMV=%u non trouvée ou inactive\n", numv);
        code_reponse = 15; // Vente inconnue
    } else if (id_encherisseur == vente->id_superviseur) {
        // Le superviseur ne peut pas enchérir sur sa propre vente
        if (mode_verbeux) verbose_printf("[ERREUR] Le superviseur (ID=%u) ne peut pas enchérir sur sa propre vente NUMV=%u\n", id_encherisseur, numv);
        code_reponse = 15; // Enchère invalide (superviseur)
    } else if (prix <= vente->prix_courant) {
        code_reponse = 15; // Enchère trop basse
    } else {
        static time_t last_bid_time = 0;
        static uint32_t last_bid_numv = 0;
        time_t now = time(NULL);

        if (vente->prix_courant != vente->prix_initial &&
            last_bid_numv == numv && (now - last_bid_time) < 1) {
            code_reponse = 14; // Enchère concurrente
        } else {
            vente->prix_courant = prix;
            vente->id_meilleur_encherisseur = id_encherisseur;
            vente->derniere_activite = now;
            last_bid_time = now;
            last_bid_numv = numv;
            code_reponse = 10; // Acceptée
        }
    }

    // Préparer réponse
    unsigned char rep[11];
    rep[0] = code_reponse;
    memcpy(rep + 1, msg + 1, 10);

    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &addr.sin6_addr);

    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock >= 0) {
        int hop = 1;
        setsockopt(sock, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hop, sizeof(hop));
        sendto(sock, rep, sizeof(rep), 0, (struct sockaddr *)&addr, sizeof(addr));
        close(sock);
    }

    if (mode_verbeux) {
        if (code_reponse == 10) verbose_printf("[INFO] CODE10 envoyé (enchère acceptée)\n");
        else if (code_reponse == 14) verbose_printf("[INFO] CODE14 envoyé (enchère concurrente)\n");
        else if (code_reponse == 15) verbose_printf("[INFO] CODE15 envoyé (enchère invalide)\n");
    }
}

