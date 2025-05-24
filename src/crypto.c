#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/err.h>
#include "../include/crypto.h"
#include "../include/log.h"
#include <string.h>  // pour strerror()
#include <errno.h>


#define KEY_PRIV_PATH "keys/private_ed25519.pem"
#define KEY_PUB_PATH "keys/public_ed25519.pem"

void generate_ed25519_keypair();

// Fonction pour signer un message
int sign_message(const unsigned char *msg, size_t msg_len, unsigned char *sig, size_t *sig_len) {
    // Afficher un message indiquant qu'un message est en cours de signature
    printf("[SIGNEE] Signature d'un message en cours...\n");
    
    FILE *fpriv = fopen(KEY_PRIV_PATH, "r");
    if (!fpriv) {
        log_error("[CRYPTO] Erreur ouverture clé privée: %s\n", strerror(errno));
        return 0;
    }
    EVP_PKEY *pkey = PEM_read_PrivateKey(fpriv, NULL, NULL, NULL);
    fclose(fpriv);
    if (!pkey) {
        log_error("[CRYPTO] Erreur lecture clé privée\n");
        ERR_print_errors_fp(stderr);
        return 0;
    }
    EVP_MD_CTX *mdctx = EVP_MD_CTX_new();
    if (!mdctx) {
        EVP_PKEY_free(pkey);
        return 0;
    }
    int ret = 0;
    if (EVP_DigestSignInit(mdctx, NULL, NULL, NULL, pkey) == 1) {
        size_t required = 0;
        if (EVP_DigestSign(mdctx, NULL, &required, msg, msg_len) == 1 && required <= *sig_len) {
            if (EVP_DigestSign(mdctx, sig, sig_len, msg, msg_len) == 1) {
                ret = 1;
                // Afficher un message de succès
                printf("[SIGNEE] Message signé avec succès\n");
            }
        }
    }
    
    if (ret == 0) {
        // Afficher un message d'échec
        printf("[SIGNEE] Échec de la signature du message\n");
    }
    
    EVP_MD_CTX_free(mdctx);
    EVP_PKEY_free(pkey);
    return ret;
}

// Fonction pour verifier une signature
int verify_message(const unsigned char *msg, size_t msg_len, const unsigned char *sig, size_t sig_len, const unsigned char *pubkey, size_t pubkey_len) {
    // Afficher un message indiquant qu'une vérification est en cours
    printf("[VERIF] Vérification d'une signature en cours...\n");
    
    EVP_PKEY *pkey = NULL;
    BIO *bio = BIO_new_mem_buf(pubkey, pubkey_len);
    if (!bio) {
        printf("[VERIF] Échec de la vérification: erreur BIO\n");
        return 0;
    }
    pkey = PEM_read_bio_PUBKEY(bio, NULL, NULL, NULL);
    BIO_free(bio);
    if (!pkey) {
        printf("[VERIF] Échec de la vérification: erreur de lecture de la clé publique\n");
        return 0;
    }
    EVP_MD_CTX *mdctx = EVP_MD_CTX_new();
    if (!mdctx) {
        EVP_PKEY_free(pkey);
        printf("[VERIF] Échec de la vérification: erreur de contexte\n");
        return 0;
    }
    int ret = 0;
    if (EVP_DigestVerifyInit(mdctx, NULL, NULL, NULL, pkey) == 1) {
        if (EVP_DigestVerify(mdctx, sig, sig_len, msg, msg_len) == 1) {
            ret = 1;
            printf("[VERIF] Signature vérifiée avec succès\n");
        } else {
            printf("[VERIF] Échec de la vérification: signature invalide\n");
        }
    } else {
        printf("[VERIF] Échec de la vérification: erreur d'initialisation\n");
    }
    EVP_MD_CTX_free(mdctx);
    EVP_PKEY_free(pkey);
    return ret;
}

// Fonction pour générer une clé ED25519
void generate_ed25519_keypair() {
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, NULL);
    if (!pctx) {
        log_error("[CRYPTO] Erreur création contexte clé\n");
        ERR_print_errors_fp(stderr);
        exit(1);
    }

    EVP_PKEY *pkey = NULL;
    if (EVP_PKEY_keygen_init(pctx) <= 0 ||
        EVP_PKEY_keygen(pctx, &pkey) <= 0) {
        log_error("[CRYPTO] Erreur génération clé ED25519\n");
        ERR_print_errors_fp(stderr);
        EVP_PKEY_CTX_free(pctx);
        exit(1);
    }
    EVP_PKEY_CTX_free(pctx);

    // Crée le dossier keys/ si besoin
    struct stat st = {0};
    if (stat("keys", &st) == -1) {
        mkdir("keys", 0700);
    }

    // Sauvegarde la clé privée en PEM
    FILE *fpriv = fopen(KEY_PRIV_PATH, "w");
    if (!fpriv) { log_error("[CRYPTO] Erreur ouverture %s: %s\n", KEY_PRIV_PATH, strerror(errno)); exit(1); }
    PEM_write_PrivateKey(fpriv, pkey, NULL, NULL, 0, NULL, NULL);
    fclose(fpriv);

    // Sauvegarde la clé publique en PEM
    FILE *fpub = fopen(KEY_PUB_PATH, "w");
    if (!fpub) { log_error("[CRYPTO] Erreur ouverture %s: %s\n", KEY_PUB_PATH, strerror(errno)); exit(1); }
    PEM_write_PUBKEY(fpub, pkey);
    fclose(fpub);

    EVP_PKEY_free(pkey);
    verbose_printf("[CRYPTO] Clés ED25519 générées et sauvegardées dans keys/\n");
}
