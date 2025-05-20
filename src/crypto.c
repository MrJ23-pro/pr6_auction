#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/err.h>
#include "../include/crypto.h"

#define KEY_PRIV_PATH "keys/private_ed25519.pem"
#define KEY_PUB_PATH "keys/public_ed25519.pem"

void generate_ed25519_keypair() {
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, NULL);
    if (!pctx) {
        fprintf(stderr, "[CRYPTO] Erreur création contexte clé\n");
        ERR_print_errors_fp(stderr);
        exit(1);
    }

    EVP_PKEY *pkey = NULL;
    if (EVP_PKEY_keygen_init(pctx) <= 0 ||
        EVP_PKEY_keygen(pctx, &pkey) <= 0) {
        fprintf(stderr, "[CRYPTO] Erreur génération clé ED25519\n");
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
    if (!fpriv) { perror(KEY_PRIV_PATH); exit(1); }
    PEM_write_PrivateKey(fpriv, pkey, NULL, NULL, 0, NULL, NULL);
    fclose(fpriv);

    // Sauvegarde la clé publique en PEM
    FILE *fpub = fopen(KEY_PUB_PATH, "w");
    if (!fpub) { perror(KEY_PUB_PATH); exit(1); }
    PEM_write_PUBKEY(fpub, pkey);
    fclose(fpub);

    EVP_PKEY_free(pkey);
    printf("[CRYPTO] Clés ED25519 générées et sauvegardées dans keys/\n");
}
