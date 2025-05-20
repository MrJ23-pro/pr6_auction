#ifndef INTEGRITY_H
#define INTEGRITY_H

#include <stdint.h>
#include "peer.h"

// Codes d'erreur pour la vérification d'intégrité
#define INTEGRITY_OK 0
#define INTEGRITY_ERROR_ID_MISMATCH 1
#define INTEGRITY_ERROR_KEY_CHANGED 2
#define INTEGRITY_ERROR_SIGNATURE 3
#define INTEGRITY_ERROR_UNKNOWN_PEER 4

// Structure pour stocker l'historique des clés
typedef struct {
    uint32_t id;                        // ID du pair
    unsigned char pubkey[PUBKEY_SIZE];  // Clé publique actuelle
    time_t first_seen;                  // Premier moment où ce pair a été vu
    time_t last_update;                 // Dernier moment où la clé a été mise à jour
    int key_changes;                    // Nombre de changements de clé détectés
} PeerIntegrity;

// Initialisation du système de vérification d'intégrité
void integrity_init(void);

// Enregistre un nouveau pair avec sa clé publique
// Retourne 0 si OK, code d'erreur sinon
int integrity_register_peer(uint32_t id, const unsigned char *pubkey);

// Vérifie l'intégrité d'un message signé
// Retourne 0 si OK, code d'erreur sinon
int integrity_verify_message(uint32_t id, const unsigned char *pubkey, 
                            const unsigned char *msg, size_t msg_len,
                            const unsigned char *sig, size_t sig_len);

// Vérifie si un ID est déjà utilisé
// Retourne 1 si l'ID est déjà utilisé, 0 sinon
int integrity_is_id_used(uint32_t id);

// Vérifie si une clé a changé pour un ID donné
// Retourne 0 si OK (pas de changement ou changement acceptable)
// Retourne code d'erreur si changement suspect
int integrity_check_key_change(uint32_t id, const unsigned char *new_pubkey);

// Obtient un message d'erreur lisible pour un code d'erreur
const char* integrity_error_string(int error_code);

// Libère les ressources du système de vérification d'intégrité
void integrity_cleanup(void);

#endif // INTEGRITY_H
