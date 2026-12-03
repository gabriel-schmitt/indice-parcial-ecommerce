#define _POSIX_C_SOURCE 200809L
#include "timer.h"

#include <stdio.h>
#include <time.h>

int64_t agora_ns(void) {
  struct timespec ts;

#ifdef CLOCK_MONOTONIC
  clock_gettime(CLOCK_MONOTONIC, &ts);
#else
  timespec_get(&ts, TIME_UTC);
#endif
  return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

void cronometro_iniciar(Cronometro *c) { c->inicio_ns = agora_ns(); }

int64_t cronometro_ns(const Cronometro *c) { return agora_ns() - c->inicio_ns; }

void formatar_duracao(int64_t ns, char *buf, size_t tam) {
  if (ns < 1000) snprintf(buf, tam, "%lld ns", (long long)ns);
  else if (ns < 1000000) snprintf(buf, tam, "%.1f us", (double)ns / 1e3);
  else if (ns < 1000000000) snprintf(buf, tam, "%.2f ms", (double)ns / 1e6);
  else snprintf(buf, tam, "%.2f s", (double)ns / 1e9);
}

void imprimir_tempo(const char *rotulo, int64_t ns) {
  char texto[32];

  formatar_duracao(ns, texto, sizeof texto);
  printf("  [tempo] %s: %s\n", rotulo, texto);
}
