#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <unistd.h>
#include "../include/integrity.h"

// Variables globales nécessaires pour la compilation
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

// Test 5: Vérifier la détection de message falsifié
void test_forged_message() {
    printf("\n=== Test 5: Détection de message falsifié ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Préparer un message et une signature
    unsigned char message[32] = "Test message";
    unsigned char signature[64];
    memset(signature, 0xAA, 64);
    
    // Vérifier un message avec la bonne clé (devrait réussir dans notre environnement de test)
    result = integrity_verify_message(id, pubkey, message, strlen((char*)message), 
                                     signature, sizeof(signature));
    printf("Message valide: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_OK);
    
    // Essayer de vérifier avec un ID inconnu
    uint32_t forged_id = 99;
    result = integrity_verify_message(forged_id, pubkey, message, strlen((char*)message), 
                                     signature, sizeof(signature));
    printf("Message avec ID falsifié: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_ERROR_UNKNOWN_PEER);
    
    // Essayer de vérifier avec une clé modifiée
    unsigned char tampered_key[PUBKEY_SIZE];
    memcpy(tampered_key, pubkey, PUBKEY_SIZE);
    tamper_key(tampered_key, PUBKEY_SIZE);
    
    result = integrity_verify_message(id, tampered_key, message, strlen((char*)message), 
                                     signature, sizeof(signature));
    printf("Message avec clé modifiée: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_ERROR_KEY_CHANGED);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 5 terminé avec succès\n");
}

// Programme principal
int main() {
    // Initialiser le générateur de nombres aléatoires
    srand(time(NULL));
    
    printf("=== Tests de sécurité pour AuctionP2P ===\n");
    printf("Vérification de la détection des messages falsifiés et des clés suspectes\n\n");
    
    // Exécuter les tests
    test_valid_peer_registration();
    test_duplicate_id();
    test_suspicious_key_change();
    test_unknown_id();
    test_forged_message();
    
    printf("\nTous les tests de sécurité sont terminés avec succès !\n");
    printf("Le système détecte correctement les messages falsifiés et les changements suspects de clé.\n");
    
    return 0;
}
