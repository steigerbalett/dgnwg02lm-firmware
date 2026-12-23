/* lwIP: compiler and chip */
#ifndef ARCH_CC_H
#define ARCH_CC_H
#include <stdint.h>
#include <sys/time.h>
#include "netz_hook.h"

void dgw_assert(const char *file, int line);
int wmprintf(const char *format, ...);

#define LWIP_PLATFORM_ASSERT(x)	do { wmprintf("[lwip] %s\r\n", x); \
				     dgw_assert(__FILE__, __LINE__); } while (0)
#define LWIP_PLATFORM_DIAG(x)	do { wmprintf x; } while (0)
#define LWIP_RAND()		netz_random()
#ifndef BYTE_ORDER
#define BYTE_ORDER		LITTLE_ENDIAN
#endif
#endif
