#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include "buddy.h"
#include "bitmap.h"

#define LAST_NODE ((1u << (BUDDY_NUM_LEVELS+1)) -1)
#define LAST_INNER ((1u << BUDDY_NUM_LEVELS) -1) //ultimo parent
#define NUM_BITS   (1u << (BUDDY_NUM_LEVELS + 1))
#define BITMAP_BYTES (NUM_BITS / 8) 
static uint8_t bufs[2 * BITMAP_BYTES]; 
static uint8_t pool[BUDDY_TOTAL_SIZE];


//funzione ausiliaria per buddy_init
static void fresh_buddy(buddy_t *bud){
    int ret = buddy_init(bud, bufs, sizeof(bufs), pool, sizeof(pool), BUDDY_NUM_LEVELS);
    assert(ret == 0);
}

//funzione ausiliaria check libero e intero
static void assert_all_clear(void){
    for(size_t i=0; i<sizeof(bufs);i++){
        assert(bufs[i]==0);
    }
}

static void test_buddy_free(void){
    static buddy_t bud;
    fresh_buddy(&bud);

    //caso 1: alloc, free, alloc
    uint8_t* p1 = buddy_alloc(&bud,100);
    assert(p1!=NULL);
    buddy_free(&bud, p1);
    assert_all_clear();

    uint8_t* p2 = buddy_alloc(&bud,100);
    assert(p2 == p1);

    //caso2: ricomposizione totale
    fresh_buddy(&bud);

    uint8_t* small = buddy_alloc(&bud, 100);
    assert(small!=NULL);
    buddy_free(&bud, small);

    uint8_t* big = buddy_alloc(&bud, BUDDY_TOTAL_SIZE - BUDDY_HEADER_SIZE);
    assert(big!=NULL);
    assert(big== bud.memory_pool + BUDDY_HEADER_SIZE);
    assert(bitmap_is_set(&bud.alloc_bits, 1));

    buddy_free(&bud, big);
    assert_all_clear();

    //caso3: merge parziale
    fresh_buddy(&bud);
    const uint32_t n1 = 1u <<13; //primo nodo lv13
    const uint32_t n2 = n1 +1; //suo fratello

    for(int order=0; order<2; order++){
        uint8_t* a = buddy_alloc(&bud,100);
        uint8_t* b = buddy_alloc(&bud,100);
        assert(a!=NULL && b!=NULL);
        assert(buddy_find_free_node(&bud,13)!=0);
        memset(a, 0x11, 100);
        memset(b, 0x22, 100);

        uint8_t* first = order ? b:a;
        uint8_t* second = order ? a:b;
        uint32_t first_node = order ? n2:n1;
        uint32_t second_node = order ? n1:n2;

        buddy_free(&bud, first);
        assert(!bitmap_is_set(&bud.alloc_bits, first_node));
        assert(bitmap_is_set(&bud.alloc_bits, second_node));
        //padre non fuso
        for(uint32_t a=n1; a>1; ){
            a = buddy_parent(a);
            assert(bitmap_is_set(&bud.split_bits,a));
        }
        //altro blocco intatto;
        uint8_t val = order ? 0x11 : 0x22;
        for(int i=0;i<100; i++) assert(second[i] == val);

        buddy_free(&bud, second);
        assert_all_clear();
    }

    //caso4: doppio free
    fresh_buddy(&bud);
    static uint8_t ref[sizeof(bufs)];

    p1 = buddy_alloc(&bud, 100);
    p2 = buddy_alloc(&bud, 100);
    assert(p1!=NULL && p2!=NULL);

    buddy_free(&bud,p1);
    memcpy(ref, bufs, sizeof(bufs));
    buddy_free(&bud,p1);
    assert(memcmp(bufs, ref, sizeof(bufs)) == 0);

    buddy_free(&bud, p2);
    assert_all_clear();
    
    memcpy(ref, bufs, sizeof(bufs));
    buddy_free(&bud, p2);
    assert(memcmp(bufs, ref, sizeof(bufs)) == 0);

    printf("test_buddy_free OK\n");
}

static void test_buddy_alloc(void){
    static buddy_t bud;
    
    //caso 1: allocazione base
    fresh_buddy(&bud);

    uint8_t* p = buddy_alloc(&bud, 100);
    assert(p!=NULL);
    uint32_t nodo_atteso = 1u<<13;
    uint8_t* blocco = bud.memory_pool + buddy_node_offset(&bud, nodo_atteso);
    assert(p==blocco + BUDDY_HEADER_SIZE);
    assert(bitmap_is_set(&bud.alloc_bits, nodo_atteso));
    assert(!bitmap_is_set(&bud.split_bits, nodo_atteso));
    //catena antenati spezzata fino a padre nodo_attesto
    uint32_t a = nodo_atteso;
    while(a>1){
        a=buddy_parent(a);
        assert(bitmap_is_set(&bud.split_bits, a));
    }
    uint32_t letto;
    memcpy(&letto, p-BUDDY_HEADER_SIZE, sizeof(letto));
    assert(letto==nodo_atteso);
    memset(p,0xAA,100);

    //caso2: due alloc consecutive
    fresh_buddy(&bud);
    uint8_t* p1 = buddy_alloc(&bud, 100);
    uint8_t* p2 = buddy_alloc(&bud, 100);
    assert(p1!=NULL);
    assert(p2!=NULL);
    assert(p1!=p2);

    uint32_t dim_blocco = BUDDY_TOTAL_SIZE >> 13;
    //p2 fratello destro di p1: nodo (1u<<13)+1
    assert(p2==bud.memory_pool + buddy_node_offset(&bud, (1u<<13)+1)+ BUDDY_HEADER_SIZE);
    assert(p2-p1 == dim_blocco);
    memset(p1, 0x11, 100);
    memset(p2, 0x22, 100);
    for(int i=0; i<100;i++){
        assert(p1[i] == 0x11);
        assert(p2[i] == 0x22);
    }

    //caso3: richieste non valide, stato invariato
    fresh_buddy(&bud);
    static uint8_t ref[sizeof(bufs)];
    memcpy(ref, bufs, sizeof(bufs));

    assert(buddy_alloc(&bud, 0)==NULL);
    assert(buddy_alloc(&bud, SIZE_MAX)==NULL);
    assert(buddy_alloc(&bud, BUDDY_TOTAL_SIZE)==NULL); //l'header non ci sta
    assert(memcmp(bufs, ref, sizeof(bufs))==0); //nessun bit cambiato

    //caso4
    fresh_buddy(&bud);
    p = buddy_alloc(&bud, BUDDY_MIN_BLOCK_SIZE - BUDDY_HEADER_SIZE); //24, sta in una foglia
    assert(p!=NULL);
    assert(bitmap_is_set(&bud.alloc_bits, 1u<<BUDDY_NUM_LEVELS)); //prima foglia

    fresh_buddy(&bud);
    p = buddy_alloc(&bud, BUDDY_MIN_BLOCK_SIZE - BUDDY_HEADER_SIZE + 1); //25: sfora il livello
    assert(p != NULL);
    assert(bitmap_is_set(&bud.alloc_bits, 1u << (BUDDY_NUM_LEVELS - 1)));

    fresh_buddy(&bud);
    p = buddy_alloc(&bud, BUDDY_TOTAL_SIZE - BUDDY_HEADER_SIZE); // massimo possibile (radice)
    assert(p != NULL);
    assert(bitmap_is_set(&bud.alloc_bits, 1));
    assert(p == bud.memory_pool + BUDDY_HEADER_SIZE);

    // 5a: la radice presa, poi niente
    fresh_buddy(&bud);
    assert(buddy_alloc(&bud, BUDDY_TOTAL_SIZE - BUDDY_HEADER_SIZE) != NULL);
    assert(buddy_alloc(&bud, 1) == NULL);

    // 5b: tutte le foglie
    fresh_buddy(&bud);
    const uint32_t n_leaves = BUDDY_TOTAL_SIZE / BUDDY_MIN_BLOCK_SIZE;
    static uint8_t *ptrs[BUDDY_TOTAL_SIZE / BUDDY_MIN_BLOCK_SIZE];
    static uint8_t visto[BUDDY_TOTAL_SIZE / BUDDY_MIN_BLOCK_SIZE];
    for (uint32_t i = 0; i < n_leaves; i++) {
        ptrs[i] = buddy_alloc(&bud, 1);
        assert(ptrs[i] != NULL);
        size_t idx = (size_t)(ptrs[i] - BUDDY_HEADER_SIZE - bud.memory_pool) / BUDDY_MIN_BLOCK_SIZE;
        assert(idx < n_leaves);
        assert(!visto[idx]);   // mai due volte la stessa foglia
        visto[idx] = 1;
}
assert(buddy_alloc(&bud, 1) == NULL);   // ora è davvero pieno
        

    printf("test_buddy_alloc OK\n");
}

static void test_buddy_split_down(void){
    static buddy_t bud;
    //caso 1: dalla radice al livello 3
    fresh_buddy(&bud);
    assert(buddy_split_down(&bud, 1, 3) == 8);
    assert(bitmap_is_set(&bud.split_bits,1));
    assert(bitmap_is_set(&bud.split_bits,2));
    assert(bitmap_is_set(&bud.split_bits,4));

    assert(!bitmap_is_set(&bud.split_bits,8));
    assert(!bitmap_is_set(&bud.split_bits,3));
    assert(!bitmap_is_set(&bud.split_bits,5));
    assert(!bitmap_is_set(&bud.split_bits,9));

    for(uint32_t i=0; i<NUM_BITS; i++){
        assert(!bitmap_is_set(&bud.alloc_bits, i));
    }

    //caso 2: i fratelli indietro sono liberi e interi
    assert(buddy_find_free_node(&bud, 0)==0);
    assert(buddy_find_free_node(&bud, 1)==3);
    assert(buddy_find_free_node(&bud, 2)==5);
    assert(buddy_find_free_node(&bud, 3)==8);

    //caso 3: gia al livello target, non cambiano bit
    fresh_buddy(&bud);
    assert(buddy_split_down(&bud, 1,0)==1);
    for(uint32_t i=0;i<NUM_BITS;i++){
        assert(!bitmap_is_set(&bud.split_bits, i));
        assert(!bitmap_is_set(&bud.alloc_bits, i));
    }

    //caso 4: partenza da un nodo non radice
    fresh_buddy(&bud);
    bitmap_is_set(&bud.split_bits, 1);
    assert(buddy_split_down(&bud, 3,3)==12);
    assert(bitmap_is_set(&bud.split_bits,3));
    assert(bitmap_is_set(&bud.split_bits,6));
    assert(!bitmap_is_set(&bud.split_bits,12));
    assert(!bitmap_is_set(&bud.split_bits,2));

    //caso 5: fino alle foglie
    fresh_buddy(&bud);
    assert(buddy_split_down(&bud, 1, BUDDY_NUM_LEVELS)==(1u <<BUDDY_NUM_LEVELS));
    uint32_t n_split = 0;
    for(uint32_t i=0; i<NUM_BITS;i++){
        if(bitmap_is_set(&bud.split_bits,i)) n_split++;
    }
    assert(n_split == BUDDY_NUM_LEVELS);

    printf("test_buddy_split_down OK\n");
}

static void test_buddy_find_free_node(void){
    static buddy_t bud;

    //caso 1: albero vuoto, radice unico blocco
    fresh_buddy(&bud);
    assert(buddy_find_free_node(&bud, 0) == 1);
    assert(buddy_find_free_node(&bud, 1) == 0);
    assert(buddy_find_free_node(&bud, 3) == 0);
    assert(buddy_find_free_node(&bud, BUDDY_NUM_LEVELS) == 0);

    //caso 2: radice allocata
    fresh_buddy(&bud);
    bitmap_set(&bud.alloc_bits, 1);
    assert(buddy_find_free_node(&bud, 0) == 0);
    assert(buddy_find_free_node(&bud, 1) == 0);
    assert(buddy_find_free_node(&bud, BUDDY_NUM_LEVELS) == 0);

    //caso3: radice spezzata, i due figli sono liberi
    fresh_buddy(&bud);
    bitmap_set(&bud.split_bits, 1);
    assert(buddy_find_free_node(&bud, 0) == 0);
    assert(buddy_find_free_node(&bud, 1) == 2);

    //caso4: radice spezzata, nodo 2 allocato -> resta il 3
    fresh_buddy(&bud);
    bitmap_set(&bud.split_bits,1);
    bitmap_set(&bud.alloc_bits,2);
    assert(buddy_find_free_node(&bud, 1) == 3);

    //caso5: radice spezzata, nodi 2 e 3 allocati -> nessuno libero
    fresh_buddy(&bud);
    bitmap_set(&bud.split_bits, 1);
    bitmap_set(&bud.alloc_bits, 2);
    bitmap_set(&bud.alloc_bits, 3);
    assert(buddy_find_free_node(&bud, 1) == 0);

    //caso6 1 e 2 spezzati, 4 allocato. liv2: 4 occupato, trova 5. liv1: 2 spezzato, trova 3
    fresh_buddy(&bud);
    bitmap_set(&bud.split_bits, 1);
    bitmap_set(&bud.split_bits, 2);
    bitmap_set(&bud.alloc_bits, 4);
    assert(buddy_find_free_node(&bud, 2) == 5);
    assert(buddy_find_free_node(&bud, 1) == 3);

    //caso7 tutto un liv occupato. spezzo radice e alloco figli 
    fresh_buddy(&bud);
    bitmap_set(&bud.split_bits, 1);
    bitmap_set(&bud.alloc_bits, 2);
    bitmap_set(&bud.alloc_bits, 3);
    assert(buddy_find_free_node(&bud, 2) == 0);
    assert(buddy_find_free_node(&bud, BUDDY_NUM_LEVELS) == 0);

    printf("test_buddy_find_free_node OK\n");
}

static void test_buddy_level_for_size(void){
    static buddy_t bud;
    fresh_buddy(&bud);
    assert(buddy_level_for_size(&bud, 24)==15);
    assert(buddy_level_for_size(&bud, 25)==14);
    assert(buddy_level_for_size(&bud, 100)==13);
    assert(buddy_level_for_size(&bud, BUDDY_TOTAL_SIZE-BUDDY_HEADER_SIZE)==0);
    assert(buddy_level_for_size(&bud, BUDDY_TOTAL_SIZE-BUDDY_HEADER_SIZE+1)==-1);
    assert(buddy_level_for_size(&bud, 0)==-1);
    assert(buddy_level_for_size(&bud, SIZE_MAX)==-1);
    assert(buddy_level_for_size(&bud, BUDDY_MIN_BLOCK_SIZE - BUDDY_HEADER_SIZE) == BUDDY_NUM_LEVELS);

    printf("test_buddy_level_for_size OK\n");    
}

static void test_buddy_calc_size(void){
    assert(buddy_calc_size(BUDDY_NUM_LEVELS)== (2 * BITMAP_BYTES)); 
    assert(buddy_calc_size(1)==2);

    printf("test_buddy_calc_size OK\n");
}

static void test_buddy_init_ok(void){
    static buddy_t bud;
    memset(bufs, 0xFF, sizeof(bufs));
    int ret = buddy_init(&bud, bufs, sizeof(bufs), pool, sizeof(pool),BUDDY_NUM_LEVELS);
    assert(ret == 0);
    assert(bud.memory_pool == pool);
    assert(bud.memory_size == BUDDY_TOTAL_SIZE);
    assert(bud.min_block_size == BUDDY_MIN_BLOCK_SIZE);
    assert(bud.num_levels == BUDDY_NUM_LEVELS);
    assert(bud.alloc_bits.buffer == bud.split_bits.buffer + BITMAP_BYTES);
    for(uint32_t i=0; i<NUM_BITS;i++){
        assert(bitmap_is_set(&bud.split_bits, i)==0);
        assert(bitmap_is_set(&bud.alloc_bits,i)==0);
    }

    printf("test_buddy_init_ok OK\n");
}

static void test_buddy_init_fail(void){
    static buddy_t bud, ref;
    memset(&bud, 0xAB, sizeof(bud));
    memset(&ref, 0xAB, sizeof(ref));

    assert(buddy_init(&bud, NULL, sizeof(bufs), pool, sizeof(pool), BUDDY_NUM_LEVELS) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(&bud, bufs, sizeof(bufs), NULL, sizeof(pool), BUDDY_NUM_LEVELS) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(&bud, bufs, buddy_calc_size(BUDDY_NUM_LEVELS) -1, pool, sizeof(pool), BUDDY_NUM_LEVELS) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(&bud, bufs, sizeof(bufs), pool, BUDDY_TOTAL_SIZE+1, BUDDY_NUM_LEVELS) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(&bud, bufs, sizeof(bufs), pool, sizeof(pool), 0) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(&bud, bufs, sizeof(bufs), pool, sizeof(pool), 31) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    assert(buddy_init(NULL, bufs, sizeof(bufs), pool, sizeof(pool), BUDDY_NUM_LEVELS) == -1);
    assert(memcmp(&bud, &ref, sizeof bud) == 0);

    printf("test_buddy_init_fail OK\n");
}



static void test_buddy_level(void){
    //primi casi noti
    assert(buddy_level(1)==0);
    assert(buddy_level(2)==1);
    assert(buddy_level(LAST_NODE)==BUDDY_NUM_LEVELS);
    for(uint32_t i=2;i<=LAST_NODE;i++){
        assert(buddy_level(buddy_parent(i))+1 == buddy_level(i));
    }
    printf("test_buddy_level OK\n");
}
static void test_buddy_sibling(void){
    //primi casi noti
    assert(buddy_sibling(2)==3);
    assert(buddy_sibling(3)==2);
    assert(buddy_sibling(4)==5);
    assert(buddy_sibling(5)==4);

    for(uint32_t i=2;i<=LAST_NODE;i++){
        assert(buddy_sibling(buddy_sibling(i))==i);
        assert(buddy_sibling(i)!=i);
        assert(buddy_level(buddy_sibling(i))==buddy_level(i));
    }
    
    printf("test_buddy_sibling OK\n");
}
static void test_buddy_parent(void){
    //primi casi noti
    assert(buddy_parent(2)==1);
    assert(buddy_parent(3)==1);
    assert(buddy_parent(5)==2);
    assert(buddy_parent(6)==3);
    assert(buddy_parent(7)==3);
    assert(buddy_parent(LAST_NODE)== LAST_NODE/2);

    for(uint32_t i=2;i <= LAST_NODE;i++){
        assert(buddy_parent(i)==buddy_parent(buddy_sibling(i)));
    }
    printf("test_buddy_parent OK\n");
}
static void test_buddy_node_offset(void){
    buddy_t bud;
    memset(&bud, 0, sizeof bud);
    bud.memory_size = BUDDY_TOTAL_SIZE;
    bud.num_levels = BUDDY_NUM_LEVELS;

    assert(buddy_node_offset(&bud, 1)==0);
    for(uint32_t i=1;i<=LAST_INNER;i++){
        size_t node_size = bud.memory_size >> buddy_level(i);
        size_t offset = buddy_node_offset(&bud, i); 
        assert(buddy_node_offset(&bud, 2*i)== offset);
        assert(buddy_node_offset(&bud, (2*i)+1)== offset + (node_size/2));
    }
    printf("test_buddy_node_offset OK\n");
}

int main(void){
    test_buddy_level();
    test_buddy_sibling();
    test_buddy_parent();
    test_buddy_node_offset();
    test_buddy_calc_size();
    test_buddy_init_ok();
    test_buddy_init_fail();
    test_buddy_level_for_size();
    test_buddy_find_free_node();
    test_buddy_split_down();
    test_buddy_free();
    printf("Test buddy_alloc (5b) molto lento, attendere qualche secondo: . . . \n");
    test_buddy_alloc();

    printf("Tutti i test del buddy OK\n");
    return 0;
}