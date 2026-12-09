/* Live-load entry: rtosload points a shell command at this once, after writing the patch. */
#include "rtos.h"
extern const struct cli_def __cli_start[], __cli_end[];
void sdk_runtime_init(void);

/* The FreeRTOS+CLI command list (FreeRTOS_CLI.c statics): head node {def, next}, tail pointer. */
struct cli_node { const struct cli_def *def; struct cli_node *next; };
#define CLI_HEAD ((struct cli_node *)0x8a464aa0u)
#define CLI_TAIL (*(struct cli_node *volatile *)0x8a464aa8u)
#define WIN_LO 0x88700000u
#define WIN_HI 0x88800000u

/* Unlink every command whose handler lies in the live window and whose definition is a heap
 * copy: they belong to an earlier live patch whose code (and name strings) the new image has just
 * overwritten. Static definitions are never touched: during the load the bootstrap slot
 * (phy_irq_debug, 0x8a465748) points into the window too, and freeing it panics the heap
 * (hardware, 2026-12-09). */
#define HEAP_LO 0x8a500000u   /* above the firmware image: malloc()ed */
#define HEAP_HI 0x8fe00000u   /* end of the RTOS data mapping */
static int drop_window_commands(void) {
  void *dead[64]; int n = 0;
  vPortEnterCritical();
  for (struct cli_node *p = CLI_HEAD, *c = p->next; c && n < 32; c = p->next) {
    uintptr_t f = (uintptr_t)c->def->fn, d = (uintptr_t)c->def;
    if (f >= WIN_LO && f < WIN_HI && d >= HEAP_LO && d < HEAP_HI) {
      p->next = c->next;
      if (CLI_TAIL == c) CLI_TAIL = p;
      dead[n++] = (void *)c->def; dead[n++] = c;
    } else p = c;
  }
  vPortExitCritical();
  for (int i = 0; i < n; i++) free(dead[i]);
  return n / 2;
}

__attribute__((section(".sdk_live"), used))
int sdk_live_init(char *out, size_t outlen, const char *cmdline) {
  (void)outlen; (void)cmdline;
  if (out) out[0] = 0;
  sdk_runtime_init();
  int dropped = drop_window_commands(), n = 0;
  for (const struct cli_def *d = __cli_start; d < __cli_end; d++, n++) {
    /* The shell keeps the pointer it is given, and its unregister free()s it: register a heap copy. */
    struct cli_def *c = malloc(sizeof *c);
    if (!c) { log_printf(3, "sdk: out of memory\n"); return 0; }
    *c = *d;
    FreeRTOS_CLIRegisterCommand(c);
    log_printf(3, "sdk: command %s\n", d->name);
  }
  extern const uint32_t sdk_build_id;
  log_printf(3, "sdk: live patch %x loaded, %d commands (%d old ones dropped)\n", sdk_build_id, n, dropped);
  return 0;
}
