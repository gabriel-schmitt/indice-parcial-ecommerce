#ifndef TIMER_H
#define TIMER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int64_t inicio_ns;
} Cronometro;

/* relogio monotonico, em nanossegundos */
int64_t agora_ns(void);

void cronometro_iniciar(Cronometro *c);
/* tempo decorrido desde cronometro_iniciar, em nanossegundos */
int64_t cronometro_ns(const Cronometro *c);

/* escreve a duracao na unidade mais legivel: "812 ns", "7.7 us", "4.67 ms", "1.46 s" */
void formatar_duracao(int64_t ns, char *buf, size_t tam);

/* imprime "  [tempo] rotulo: duracao" */
void imprimir_tempo(const char *rotulo, int64_t ns);

#ifdef __cplusplus
}
#endif

/* executa o comando e imprime quanto ele levou. Nao inclua leitura de teclado
   no comando: o tempo digitado entraria na conta */
#define MEDIR(rotulo, comando)                         \
  do {                                                 \
    Cronometro cronometro_medir_;                      \
    cronometro_iniciar(&cronometro_medir_);            \
    comando;                                           \
    imprimir_tempo((rotulo), cronometro_ns(&cronometro_medir_)); \
  } while (0)

#endif
