#ifndef CRYPTO_H
#define CRYPTO_H

void generate_ed25519_keypair();
int sign_message(const unsigned char *msg, size_t msg_len, unsigned char *sig, size_t *sig_len);
int verify_message(const unsigned char *msg, size_t msg_len, const unsigned char *sig, size_t sig_len, const unsigned char *pubkey, size_t pubkey_len);

#endif
