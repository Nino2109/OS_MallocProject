#include <stdio.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include "buddy.h"
#include "allocator.h"

static size_t threshold(void)
{
    long page_size = sysconf(_SC_PAGESIZE);
    assert(page_size > 0);
    return (size_t)page_size / 4;
}

//test1
static void test_init_destroy_idemp(void)
{
    allocator_init();
    allocator_init();
    allocator_destroy();
    allocator_destroy();
    printf("test_init_destroy_idemp: OK\n");
}

//test2
static void test_lazy_init(void)
{
    void *p;
    allocator_destroy();
    p = my_malloc(10);
    assert(p != NULL);
    memset(p, 0xAA, 10);
    my_free(p);
    printf("test_lazy_init: OK\n");
}

//test3
static void test_malloc_zero(void)
{
    assert(my_malloc(0) == NULL);
    printf("test_malloc_zero: OK\n");
}

//test4
static void test_sizes(void){
    size_t sizes[] = {1, threshold()-1, threshold(), 4096, 100000, BUDDY_TOTAL_SIZE, 5*BUDDY_TOTAL_SIZE};
    
    for(size_t i=0; i< sizeof(sizes)/sizeof(sizes[0]); i++){
        unsigned char *p = my_malloc(sizes[i]);
        assert(p != NULL);
        memset(p, 0x5A, sizes[i]);
        for (size_t j = 0; j < sizes[i]; ++j)
            assert(p[j] == 0x5A);
        my_free(p);
    }
    printf("test_sizes: OK\n");
}

//test5
static void test_reuse_buddy(void){
    void *p1 = my_malloc(100);
    assert(p1 != NULL);
    my_free(p1);
    void *p2 = my_malloc(100);
    assert(p2 != NULL && p1 == p2);
    my_free(p2);
    printf("test_reuse_buddy: OK\n");
}

//test6
static void test_dispatch(void){
    allocator_destroy();

    size_t limit = threshold();

    size_t block = BUDDY_MIN_BLOCK_SIZE;
    while(block<(limit-1)+BUDDY_HEADER_SIZE){
        block*=2;
    }
    size_t n_buddy = BUDDY_TOTAL_SIZE / block; 

    if(limit == 1024){
        assert(block==2048);
        assert(n_buddy == 512);
    }

    static void *ptrs[BUDDY_TOTAL_SIZE / BUDDY_MIN_BLOCK_SIZE];
    size_t count = 0;

    //sotto soglia buddy
    while(count< n_buddy + 10){
        void* p = my_malloc(limit-1);
        if(p==NULL) break;
        ptrs[count++] = p;
    }

    assert(count==n_buddy);
    for(size_t i=0; i<count;i++){
        my_free(ptrs[i]);
    }

    //soprasoglia mmap
    for(size_t i=0; i<n_buddy+9;i++){
        ptrs[i] = my_malloc(limit);
        assert(ptrs[i]!=NULL);
    }

    size_t n_big = n_buddy + 10;
    for (size_t i = 0; i < n_big; i++) { ptrs[i] = my_malloc(limit); assert(ptrs[i] != NULL); }
    for (size_t i = 0; i < n_big; i++) { my_free(ptrs[i]); }

    printf("test_dispatch: OK\n");
}


//test7
static void test_many_small(void){
    int count = 1000;
    static void *ptrs[1000];
    size_t sizes[count];

    for (size_t i = 0; i < count; ++i) {
        sizes[i] = 16 + i % 500;
        ptrs[i] = my_malloc(sizes[i]);
        assert(ptrs[i] != NULL);
        memset(ptrs[i], (int)(i % 251), sizes[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        const unsigned char *p = ptrs[i];
        for (size_t j = 0; j < sizes[i]; ++j){
            assert(p[j] == (unsigned char)(i % 251));
        }
    }
    for (size_t i = 0; i < count; ++i){
        my_free(ptrs[i]);
    }
    printf("test_many_small: OK\n");
}

//test8
static void test_mixed(void){
    int count = 100;
    void *ptrs[100];
    size_t sizes[count];

    for (size_t i = 0; i < count; ++i) {
        sizes[i] = (i % 2 == 0) ? 50 : 5000;
        ptrs[i] = my_malloc(sizes[i]);
        assert(ptrs[i] != NULL);
        memset(ptrs[i], (int)(i + 1), sizes[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        const unsigned char *p = ptrs[i];
        for (size_t j = 0; j < sizes[i]; ++j)
            assert(p[j] == (unsigned char)(i + 1));
    }
    for (size_t i = count; i > 0; --i)
        my_free(ptrs[i - 1]);
    printf("test_mixed: OK\n");
}

//test9
static void test_invalid_free(void){
    void *p;
    my_free(NULL);
    p = my_malloc(100);
    assert(p != NULL);
    my_free(p);
    my_free(p);
    printf("test_invalid_free: OK\n");
}

//test10
static void test_huge_request(void){
    assert(my_malloc(SIZE_MAX) == NULL);
    assert(my_malloc(SIZE_MAX / 2) == NULL);
    printf("test_huge_request: OK\n");
}

int main(void)
{
    test_init_destroy_idemp();
    test_lazy_init();
    test_malloc_zero();
    
    test_sizes();
    test_reuse_buddy();
    test_dispatch();

    test_many_small();
    test_mixed();
    test_invalid_free();
    test_huge_request();

    allocator_destroy();
    return 0;
}