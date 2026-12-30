#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "allocator.h"
#include "buddy.h"

#define LARGE_HEADER_SIZE 16
#define BITMAP_BYTES ((1u << (BUDDY_NUM_LEVELS + 1)) / 8)

static buddy_t   g_buddy;
static uint8_t   g_bitmap_buf[2 * BITMAP_BYTES];  
static uint8_t  *g_pool          = NULL;           // pool da 1 MB (mmap)
static size_t    g_threshold     = 0;              // pagesize / 4
static int       g_initialized   = 0;
struct large_header { size_t total_len;}; 
_Static_assert(sizeof(struct large_header) <= LARGE_HEADER_SIZE, "header troppo grande");


   

void allocator_init(void) {
    if (g_initialized) return;

    long pagesize = sysconf(_SC_PAGESIZE);
    if (pagesize <= 0) return;
    g_threshold = (size_t)pagesize / 4;

    uint8_t *pool = mmap(NULL, BUDDY_TOTAL_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (pool == MAP_FAILED) return;

    int ret = buddy_init(&g_buddy, g_bitmap_buf, sizeof g_bitmap_buf, pool, BUDDY_TOTAL_SIZE, BUDDY_NUM_LEVELS);
    if (ret != 0) {
        munmap(pool, BUDDY_TOTAL_SIZE);
        return;
    }

    g_pool = pool;
    g_initialized = 1;
}

void allocator_destroy(void) {
    if (!g_initialized) return;

    munmap(g_pool, BUDDY_TOTAL_SIZE);
    g_pool = NULL;
    g_initialized = 0;
}

void *my_malloc(size_t size) {
    if (size == 0) return NULL;

    if (!g_initialized) {
        allocator_init();
        if (!g_initialized) return NULL;
    }

    if (size < g_threshold) {
        return buddy_alloc(&g_buddy, size);
    }

    if (size > SIZE_MAX - LARGE_HEADER_SIZE) return NULL;

    size_t total = size + LARGE_HEADER_SIZE;
    uint8_t *base = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) return NULL;

    struct large_header header;
    header.total_len = total;
    memcpy(base, &header, sizeof header);

    return base + LARGE_HEADER_SIZE;
}

void my_free(void *ptr) {
    if (ptr == NULL) return;
    if (!g_initialized) return;

    uint8_t *p = (uint8_t *)ptr;
    if (p >= g_pool && p < g_pool + BUDDY_TOTAL_SIZE) {
        buddy_free(&g_buddy, ptr);
        return;
    }

    uint8_t *base = p - LARGE_HEADER_SIZE;
    struct large_header header;
    memcpy(&header, base, sizeof header);
    munmap(base, header.total_len);
}