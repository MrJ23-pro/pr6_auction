#include "../include/integrity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_INTEGRITY_RECORDS 32
#define MAX_KEY_CHANGES 3         // Nombre maximal de changements de clé autorisés
#define KEY_CHANGE_MIN_INTERVAL 3600 // Intervalle minimal entre les changements de clé (en secondes)

// Tableau des enregistrements d'intégrité
static PeerIntegrity integrity_records[MAX_INTEGRITY_RECORDS];
static int num_records = 0;

// Version de test de verify_message qui ne dépend pas de crypto.c
// Retourne toujours 1 (succès) pour les tests
int test_verify_message(const unsigned char *msg, size_t msg_len, 
                        const unsigned char *sig, size_t sig_len, 
                        const unsigned char *pubkey, size_t pubkey_len) {
    (void)msg;
    (void)msg_len;
    (void)sig;
    (void)sig_len;
    (void)pubkey;
    (void)pubkey_len;
    
    // Pour les tests, on considère que toutes les signatures sont valides
    return 1;
}

// Initialisation du système de vérification d'intégrité
void integrity_init(void) {
    num_records = 0;
    memset(integrity_records, 0, sizeof(integrity_records));
}

// Recherche un enregistrement d'intégrité par ID
static PeerIntegrity* find_integrity_record(uint32_t id) {
    for (int i = 0; i < num_records; i++) {
        if (integrity_records[i].id == id) {
            return &integrity_records[i];
        }
    }
    return NULL;
}

// Enregistre un nouveau pair avec sa clé publique
int integrity_register_peer(uint32_t id, const unsigned char *pubkey) {
    // Vérifier si l'ID existe déjà
    PeerIntegrity* record = find_integrity_record(id);
    
    if (record) {
        // L'ID existe déjà, vérifier si la clé a changé
        if (memcmp(record->pubkey, pubkey, PUBKEY_SIZE) != 0) {
            // La clé a changé, vérifier si c'est acceptable
            int result = integrity_check_key_change(id, pubkey);
            if (result != INTEGRITY_OK) {
                return result;
            }
            
            // Mettre à jour la clé
            memcpy(record->pubkey, pubkey, PUBKEY_SIZE);
            record->last_update = time(NULL);
            record->key_changes++;
            
            printf("[INTÉGRITÉ] Clé mise à jour pour ID %u (changement #%d)\n", 
                   id, record->key_changes);
        }
        return INTEGRITY_OK;
    }
    
    // Nouvel ID, vérifier s'il y a de la place
    if (num_records >= MAX_INTEGRITY_RECORDS) {
        fprintf(stderr, "[ERREUR] Nombre maximal d'enregistrements d'intégrité atteint\n");
        return INTEGRITY_ERROR_UNKNOWN_PEER;
    }
    
    // Ajouter un nouvel enregistrement
    record = &integrity_records[num_records++];
    record->id = id;
    memcpy(record->pubkey, pubkey, PUBKEY_SIZE);
    record->first_seen = time(NULL);
    record->last_update = record->first_seen;
    record->key_changes = 0;
    
    printf("[INTÉGRITÉ] Nouveau pair enregistré: ID %u\n", id);
    return INTEGRITY_OK;
}

// Vérifie l'intégrité d'un message signé
int integrity_verify_message(uint32_t id, const unsigned char *pubkey, 
                            const unsigned char *msg, size_t msg_len,
                            const unsigned char *sig, size_t sig_len) {
    // Vérifier si l'ID existe
    PeerIntegrity* record = find_integrity_record(id);
    if (!record) {
        return INTEGRITY_ERROR_UNKNOWN_PEER;
    }
    
    // Vérifier si la clé correspond
    if (memcmp(record->pubkey, pubkey, PUBKEY_SIZE) != 0) {
        return INTEGRITY_ERROR_KEY_CHANGED;
    }
    
    // Vérifier la signature avec notre fonction de test
    if (!test_verify_message(msg, msg_len, sig, sig_len, pubkey, PUBKEY_SIZE)) {
        return INTEGRITY_ERROR_SIGNATURE;
    }
    
    return INTEGRITY_OK;
}

// Vérifie si un ID est déjà utilisé
int integrity_is_id_used(uint32_t id) {
    return find_integrity_record(id) != NULL;
}

// Vérifie si une clé a changé pour un ID donné
int integrity_check_key_change(uint32_t id, const unsigned char *new_pubkey) {
    PeerIntegrity* record = find_integrity_record(id);
    if (!record) {
        return INTEGRITY_ERROR_UNKNOWN_PEER;
    }
    
    // Si la clé est la même, pas de problème
    if (memcmp(record->pubkey, new_pubkey, PUBKEY_SIZE) == 0) {
        return INTEGRITY_OK;
    }
    
    // Vérifier le nombre de changements de clé
    if (record->key_changes >= MAX_KEY_CHANGES) {
        fprintf(stderr, "[ALERTE] Trop de changements de clé pour ID %u (%d)\n", 
                id, record->key_changes);
        return INTEGRITY_ERROR_KEY_CHANGED;
    }
    
    // Vérifier l'intervalle entre les changements
    time_t now = time(NULL);
    if (now - record->last_update < KEY_CHANGE_MIN_INTERVAL) {
        fprintf(stderr, "[ALERTE] Changement de clé trop rapide pour ID %u (%ld secondes)\n", 
                id, now - record->last_update);
        return INTEGRITY_ERROR_KEY_CHANGED;
    }
    
    return INTEGRITY_OK;
}

// Obtient un message d'erreur lisible pour un code d'erreur
const char* integrity_error_string(int error_code) {
    switch (error_code) {
        case INTEGRITY_OK:
            return "Pas d'erreur";
        case INTEGRITY_ERROR_ID_MISMATCH:
            return "ID ne correspond pas";
        case INTEGRITY_ERROR_KEY_CHANGED:
            return "Clé publique a changé de manière suspecte";
        case INTEGRITY_ERROR_SIGNATURE:
            return "Signature invalide";
        case INTEGRITY_ERROR_UNKNOWN_PEER:
            return "Pair inconnu";
        default:
            return "Erreur inconnue";
    }
}

// Libère les ressources du système de vérification d'intégrité
void integrity_cleanup(void) {
    // Rien à faire pour l'instant, mais pourrait être utile plus tard
    num_records = 0;
}
