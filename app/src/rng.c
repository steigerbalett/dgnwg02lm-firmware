/* Random numbers for the encrypted connections.
 *
 * The chip has no hardware generator that the SDK knows, so everything that
 * is not predictable goes into a pool: noise of the light sensor, the exact
 * times of network packets, what the RAM contained after switching on. On top
 * of that comes a seed in the flash that is renewed at every start, so the
 * generator also starts differently if the other sources are bad.
 */
#include <string.h>
#include <stdio.h>
#include <bearssl.h>
#include "dgw.h"

#define SEED_KEY "rng_seed"

static uint32_t pool[16];
static volatile unsigned pool_at;
static br_hmac_drbg_context drbg;
static os_mutex_t mutex;
static int ready;

/* microseconds since boot, a timer the SDK already runs (safe on the chip,
 * unlike a direct poke at the debug unit) */
unsigned int os_get_timestamp(void);
static uint32_t cycles(void)
{
	return os_get_timestamp();
}

/* anything unpredictable, from any thread. A race only mixes differently. */
void rnd_add(uint32_t v)
{
	unsigned i = pool_at++ % 16;
	uint32_t x = pool[i] ^ v;

	x = (x << 13 | x >> 19) + cycles();
	pool[i] = x * 0x9E3779B1u ^ pool[(i + 5) % 16];
}

/* once, before the first connection */
void rnd_init(void)
{
	br_sha256_context h;
	uint8_t seed[32], mac[6] = { 0 };
	char hex[65] = "";
	uint32_t t;
	void *ram;
	int i;

	if (ready)
		return;
	if (os_mutex_create(&mutex, "rng", OS_MUTEX_INHERIT) != WM_SUCCESS)
		return;
	br_sha256_init(&h);
	psm_get_single("dgw", SEED_KEY, hex, sizeof(hex));
	br_sha256_update(&h, hex, sizeof(hex));
	wlan_get_mac_address(mac);
	br_sha256_update(&h, mac, sizeof(mac));
	ram = os_mem_alloc(16384);	/* read as it is, on purpose */
	if (ram) {
		br_sha256_update(&h, ram, 16384);
		os_mem_free(ram);
	}
	for (i = 0; i < 16; i++) {
		os_thread_sleep(1);
		rnd_add(os_ticks_get());
	}
	br_sha256_update(&h, pool, sizeof(pool));
	t = cycles();
	br_sha256_update(&h, &t, sizeof(t));
	br_sha256_out(&h, seed);
	br_hmac_drbg_init(&drbg, &br_sha256_vtable, seed, sizeof(seed));

	br_hmac_drbg_generate(&drbg, seed, sizeof(seed));
	for (i = 0; i < 32; i++)
		snprintf(hex + 2 * i, 3, "%02x", seed[i]);
	psm_set_single("dgw", SEED_KEY, hex);
	ready = 1;
}

void rnd_bytes(void *out, int n)
{
	uint32_t t = cycles();

	rnd_init();
	os_mutex_get(&mutex, OS_WAIT_FOREVER);
	br_hmac_drbg_update(&drbg, pool, sizeof(pool));
	br_hmac_drbg_update(&drbg, &t, sizeof(t));
	br_hmac_drbg_generate(&drbg, out, n);
	os_mutex_put(&mutex);
}
