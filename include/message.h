#ifndef MESSAGE_H
#define MESSAGE_H

#include <stdint.h>
#include <netinet/in.h>
#include <stdbool.h>
#include "peer.h"
#include "auction.h"

// Structure de message générique pour le protocole P2P
#define SIG_SIZE 64

typedef struct __attribute__((packed)) {
    uint8_t code;      // Code du message (3, 4, 5, 7, etc.)
    uint32_t id;       // Identifiant du pair
    uint16_t port;     // Port du pair
    unsigned char signature[SIG_SIZE]; // Signature ED25519
} Message;

// Structures pour CODE 5 et CODE 7 avec clé publique

typedef struct __attribute__((packed)) {
    uint8_t code; // = 5
    uint32_t id;  // ID du pair qui rejoint
    uint16_t port; // Port du pair
    unsigned char pubkey[PUBKEY_SIZE]; // Clé publique du pair
} MsgCode5;

typedef struct __attribute__((packed)) {
    uint8_t code; // = 7
    uint32_t id;  // ID du pair confirmé
    unsigned char pubkey[PUBKEY_SIZE]; // Clé publique du pair
} MsgCode7;

// Définition du code de message heartbeat
#define MSGCODE_HEARTBEAT 32

// Structure pour le heartbeat du superviseur
// Utilisé pour signaler que le superviseur est toujours actif
// code = 32, id_superviseur = ID du superviseur, numv = numéro de la vente
typedef struct __attribute__((packed)) {
    uint8_t code; // = 32
    uint32_t id_superviseur;
    uint32_t numv;
} MsgCode32;

// Prototypes des handlers pour l’adhésion réseau
void handle_code3_discovery(int sockfd, struct sockaddr_in6 *mcast_addr, uint32_t local_id, uint16_t local_port);
void handle_code4_response(int sockfd, struct sockaddr_in6 *dest_addr, uint32_t local_id, uint16_t local_port); // (void)local_id; (void)local_port; dans l'implémentation
void handle_code5_join(int tcp_fd, PeerList *plist, Peer *new_peer);
void handle_code7_finalize(int tcp_fd, Peer *peer);

// --- Définition des tailles maximales (adaptées à la spécification)
#define MAX_MESS_SIZE 256
#define MAX_SIGNATURES 8

// Structure pour CODE 1 : Pair → Superviseur (Q)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 1
    uint32_t id;  // ID du pair P
    uint16_t lmess; // longueur du message mess
    unsigned char mess[MAX_MESS_SIZE]; // message mess
    uint16_t lsig; // longueur de la signature
    unsigned char sig[SIG_SIZE]; // signature du message mess
} MsgCode1;

// Structure pour CODE 2 : Q → Pairs (avec signatures multiples)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 2
    uint32_t id; // ID de Q
    uint16_t lmess;
    unsigned char mess[MAX_MESS_SIZE];
    uint16_t lsig;
    unsigned char sig[SIG_SIZE];
    uint8_t nb; // nombre de pairs ayant signé (hors Q)
    struct {
        uint32_t id;
        uint16_t lsig;
        unsigned char sig[SIG_SIZE];
    } signatures[MAX_SIGNATURES];
} MsgCode2;

// Structure pour CODE 20 : Q → Pairs (signatures supplémentaires)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 20
    uint32_t id; // ID de Q
    uint8_t nb; // nombre de signatures dans ce message
    struct {
        uint32_t id;
        uint16_t lsig;
        unsigned char sig[SIG_SIZE];
    } signatures[MAX_SIGNATURES];
} MsgCode20;

// Structure pour CODE 30 : Annulation de transaction (superviseur disparu)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 30
    uint32_t id_emetteur; // ID du pair qui a détecté la disparition
    uint32_t id_disparu; // ID du superviseur disparu
    uint32_t numv; // Numéro de la vente concernée
    uint16_t lsig; // longueur de la signature
    unsigned char sig[SIG_SIZE]; // signature du message
} MsgCode30;

// Structure pour CODE 31 : Annulation de sa propre demande de validation
typedef struct __attribute__((packed)) {
    uint8_t code; // = 31
    uint32_t id_emetteur; // ID du pair qui annule sa demande
    uint32_t numv; // Numéro de la vente concernée
    uint16_t lsig; // longueur de la signature
    unsigned char sig[SIG_SIZE]; // signature du message
} MsgCode31;

// Prototypes envoi/réception/traitement
int send_code1(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess);
int send_code2(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]);
int send_code20(int sockfd, struct sockaddr_in6 *dest, uint32_t id, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]);

// Prototypes pour les messages de gestion des superviseurs disparus
int send_code30(int sockfd, uint32_t id_emetteur, uint32_t id_disparu, uint32_t numv);
int send_code31(int sockfd, uint32_t id_emetteur, uint32_t numv);

// Prototypes pour le heartbeat superviseur
int send_code32_heartbeat(int udp_sock, Auction *ventes_actives, int nb_ventes_actives, PeerList *peerlist);
void handle_code32_heartbeat(const unsigned char *buf, size_t len, PeerList *peerlist);

void handle_code1(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code2(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code20(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code30(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code31(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);

// Vérification périodique des superviseurs
void check_supervisors(int udp_sock, PeerList *peerlist);

// Fonction pour vérifier si un superviseur est toujours actif
bool check_supervisor_active(uint16_t supervisor_id, PeerList *peerlist);

// Structure pour suivre les demandes d'annulation en cours
typedef struct {
    uint32_t numv;           // Numéro de la vente concernée
    uint32_t id_disparu;     // ID du superviseur disparu
    uint32_t id_demandeur;   // ID du pair qui a fait la demande
    time_t timestamp;        // Horodatage de la demande
    bool active;             // Si la demande est toujours active
} CancellationRequest;

// Variables globales pour gérer les demandes d'annulation
#define MAX_CANCELLATION_REQUESTS 10
extern CancellationRequest cancellation_requests[MAX_CANCELLATION_REQUESTS];
extern int nb_cancellation_requests;

#endif // MESSAGE_H