#ifndef ARVORE_PRODUTOS_H
#define ARVORE_PRODUTOS_H

#include "ecommerce.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct IndiceArvoreProdutos IndiceArvoreProdutos;

/* Cria a B+ com os produtos ativos dos arquivos principal e de extensao.
   Retorna NULL em caso de erro. */
IndiceArvoreProdutos *criar_arvore_produtos(const BaseProdutos *base,
                                            size_t *tempo_us,
                                            size_t *quantidade);
void destruir_arvore_produtos(IndiceArvoreProdutos *indice);

/* Busca por ID. Retorna 1 se encontrou, 0 se nao encontrou. */
int buscar_arvore_produtos(const IndiceArvoreProdutos *indice, int id,
                           Referencia *referencia, size_t *comparacoes);
size_t ordem_arvore_produtos(const IndiceArvoreProdutos *indice);
size_t altura_arvore_produtos(const IndiceArvoreProdutos *indice);

#ifdef __cplusplus
}
#endif

#endif
