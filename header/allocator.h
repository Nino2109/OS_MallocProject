#ifndef ALLOCATOR_H
#define ALLOCATOR_H

#include <stddef.h>

//ritorna puntatore alla memoria allocata altrimenti null.
void *my_malloc(size_t size);


//non ritorna niente, rilascia la memoria
void my_free(void *ptr);


//inizializia l'allocatore e la sua memory pool 
void allocator_init(void);

//rilascia l'allocatore, non ritorna niente
void allocator_destroy(void);

#endif /* ALLOCATOR_H */
