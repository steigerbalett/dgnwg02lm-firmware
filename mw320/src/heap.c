/* Memory: heap_5 of FreeRTOS (MIT) and what the SDK wants on top of it. The heap of
 * the SDK is under the GPL and must not get into a finished firmware. */
#include <string.h>
#include <wm_os.h>
#include "../portable/MemMang/heap_5.c"

/* free RAM between the parts of the program, from the linker script */
extern char _heap_start[], _heap_end[], _heap_2_start[], _heap_2_end[];

void heap_start(void)
{
	/* ascending addresses */
	const HeapRegion_t r[] = {
		{ (uint8_t *)_heap_start, _heap_end - _heap_start },
		{ (uint8_t *)_heap_2_start, _heap_2_end - _heap_2_start },
		{ NULL, 0 }
	};

	vPortDefineHeapRegions(r);
}

static size_t size_of(void *p)
{
	BlockLink_t *b = (BlockLink_t *)((uint8_t *)p - xHeapStructSize);

	return (b->xBlockSize & ~xBlockAllocatedBit) - xHeapStructSize;
}

void *pvPortReAlloc(void *p, size_t n)
{
	size_t have = p ? size_of(p) : 0;
	void *q;

	if (!n) {
		vPortFree(p);
		return NULL;
	}
	if (n <= have)
		return p;
	q = pvPortMalloc(n);
	if (q && p) {
		memcpy(q, p, have);
		vPortFree(p);
	}
	return q;
}

void *dgw_calloc(size_t n, size_t size)
{
	void *p = size && n > SIZE_MAX / size ? NULL : pvPortMalloc(n * size);

	if (p)
		memset(p, 0, n * size);
	return p;
}

/* what the os_...() functions of the SDK ask for */
const heapAllocatorInfo_t *getheapAllocInfo(void)
{
	static heapAllocatorInfo_t info;
	HeapStats_t h;

	vPortGetHeapStats(&h);
	info.heapSize = (_heap_end - _heap_start) + (_heap_2_end - _heap_2_start);
	info.freeSize = h.xAvailableHeapSpaceInBytes;
	info.biggestFreeBlockAvailable = h.xSizeOfLargestFreeBlockInBytes;
	info.peakHeapUsage = info.heapSize - h.xMinimumEverFreeBytesRemaining;
	info.totalAllocations = h.xNumberOfSuccessfulAllocations;
	return &info;
}
