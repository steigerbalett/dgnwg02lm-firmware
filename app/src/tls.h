/* TLS for sound from the network. Every certificate is accepted, also self
 * signed ones: nobody can listen, but the server is not checked. */
#ifndef TLS_H
#define TLS_H

struct tls;
/* both transfer at least one byte or return -1 */
typedef int (*tls_io)(uint8_t *b, int n);

/* NULL = no memory or no connection, then *err is a BR_ERR_ code or 0 */
struct tls *tls_open(const char *host, tls_io rd, tls_io wr, int *err);
int tls_read(struct tls *t, uint8_t *b, int n);	/* 0 = the end, -1 = error */
int tls_write(struct tls *t, const uint8_t *b, int n);
void tls_close(struct tls *t);

#endif
