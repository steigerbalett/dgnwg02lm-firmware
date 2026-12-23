/* Encryption of the ESPHome protocol: Noise_NNpsk0_25519_ChaChaPoly_SHA256,
 * the side that is connected to (noiseprotocol.org, revision 34) */
#ifndef NOISE_H
#define NOISE_H

#include <stdint.h>

#define NOISE_NAME "Noise_NNpsk0_25519_ChaChaPoly_SHA256"
#define NOISE_KEY 32
#define NOISE_MSG 48		/* length of both messages of the handshake */
#define NOISE_TAG 16

struct noise {
	uint8_t rx[32], tx[32];	/* keys, before that: the hash so far */
	uint32_t nrx, ntx;
};

void noise_start(struct noise *n, const uint8_t *hello, int len);
/* reads the first message, writes the answer; -1 = wrong key */
int noise_answer(struct noise *n, const uint8_t *key,
		 const uint8_t in[NOISE_MSG], uint8_t out[NOISE_MSG]);
/* in place, the tag follows the data; decrypt returns the length or -1 */
void noise_encrypt(struct noise *n, uint8_t *b, int len);
int noise_decrypt(struct noise *n, uint8_t *b, int len);

#endif
