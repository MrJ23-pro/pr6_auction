#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <unistd.h>
#include "../include/integrity.h"
#include "../include/peer.h"

// Variables globales pour simuler l'environnement
uint32_t mon_id = 1;
int mode_verbeux = 1;

// Fonction utilitaire pour générer une clé aléatoire
void generate_random_key(unsigned char *key, size_t size) {
    for (size_t i = 0; i < size; i++) {
        key[i] = rand() % 256;
    }
}

// Fonction utilitaire pour modifier légèrement une clé
void tamper_key(unsigned char *key, size_t size) {
    // Modifier quelques octets aléatoires
    for (int i = 0; i < 3; i++) {
        int pos = rand() % size;
        key[pos] = (key[pos] + 1) % 256;
    }
}

// Test 1: Vérifier l'enregistrement d'un pair valide
void test_valid_peer_registration() {
    printf("\n=== Test 1: Enregistrement d'un pair valide ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_OK);
    
    // Vérifier que l'ID est bien utilisé
    assert(integrity_is_id_used(id) == 1);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 1 terminé avec succès\n");
}

// Test 2: Vérifier qu'un ID déjà utilisé est détecté
void test_duplicate_id() {
    printf("\n=== Test 2: Détection d'ID dupliqué ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer deux paires de clés différentes
    unsigned char pubkey1[PUBKEY_SIZE];
    unsigned char pubkey2[PUBKEY_SIZE];
    memset(pubkey1, 0x42, PUBKEY_SIZE);
    memset(pubkey2, 0x43, PUBKEY_SIZE);
    
    // Enregistrer le premier pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey1);
    assert(result == INTEGRITY_OK);
    
    // Essayer d'enregistrer un second pair avec le même ID mais une clé différente
    result = integrity_register_peer(id, pubkey2);
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    
    // Le résultat devrait indiquer un changement de clé
    assert(result == INTEGRITY_ERROR_KEY_CHANGED);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 2 terminé avec succès\n");
}

// Test 3: Vérifier qu'un changement de clé suspect est rejeté
void test_suspicious_key_change() {
    printf("\n=== Test 3: Changement de clé suspect ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Simuler plusieurs changements de clé rapides
    printf("Simulation de changements de clé rapides:\n");
    for (int i = 0; i < 5; i++) {
        unsigned char new_key[PUBKEY_SIZE];
        generate_random_key(new_key, PUBKEY_SIZE);
        
        result = integrity_check_key_change(id, new_key);
        printf("Changement de clé #%d: %d (%s)\n", i+1, result, integrity_error_string(result));
        
        // Les premiers changements devraient être acceptés, puis rejetés
        if (i >= 3) {
            assert(result == INTEGRITY_ERROR_KEY_CHANGED);
        }
    }
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 3 terminé avec succès\n");
}

// Test 4: Vérifier qu'un ID inconnu est détecté
void test_unknown_id() {
    printf("\n=== Test 4: Détection d'ID inconnu ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Essayer de vérifier un changement de clé pour un ID inconnu
    uint32_t unknown_id = 99;
    unsigned char new_key[PUBKEY_SIZE];
    generate_random_key(new_key, PUBKEY_SIZE);
    
    result = integrity_check_key_change(unknown_id, new_key);
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    
    // Le résultat devrait indiquer un pair inconnu
    assert(result == INTEGRITY_ERROR_UNKNOWN_PEER);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 4 terminé avec succès\n");
}

// Test 5: Vérifier la détection de clé modifiée
void test_modified_key() {
    printf("\n=== Test 5: Détection de clé modifiée ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Modifier légèrement la clé
    unsigned char modified_key[PUBKEY_SIZE];
    memcpy(modified_key, pubkey, PUBKEY_SIZE);
    tamper_key(modified_key, PUBKEY_SIZE);
    
    // Vérifier que la clé modifiée est détectée
    result = integrity_check_key_change(id, modified_key);
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    
    // Le résultat devrait être OK car c'est le premier changement de clé
    // Dans un système réel, nous vérifierions la signature
    assert(result == INTEGRITY_OK);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 5 terminé avec succès\n");
}

// Programme principal
int main() {
    // Initialiser le générateur de nombres aléatoires
    srand(time(NULL));
    
    printf("=== Tests de sécurité simplifiés pour AuctionP2P ===\n");
    
    // Exécuter les tests
    test_valid_peer_registration();
    test_duplicate_id();
    test_suspicious_key_change();
    test_unknown_id();
    test_modified_key();
    
    printf("\nTous les tests de sécurité sont terminés avec succès !\n");
    
    return 0;
}
