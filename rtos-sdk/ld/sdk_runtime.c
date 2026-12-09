/* Copies .data and zeroes .bss once per boot; every trampoline calls this first. */
#include <stdint.h>
extern uint32_t __data_start[], __data_end[], __data_load[], __bss_start[], __bss_end[];
__attribute__((section(".sdk_init"), used)) void sdk_runtime_init(void) {
  volatile uint32_t *flag = (volatile uint32_t *)0x8e7ffff8u;   /* top of RAM region */
  extern const uint32_t sdk_build_id;
  if (flag[0] == 0x53444b31u && flag[1] == sdk_build_id) return;
  for (uint32_t *s = __data_load, *d = __data_start; d < __data_end;) *d++ = *s++;
  for (uint32_t *d = __bss_start; d < __bss_end;) *d++ = 0;
  flag[1] = sdk_build_id; flag[0] = 0x53444b31u;
}
#ifndef SDK_BUILD_ID
#define SDK_BUILD_ID 1
#endif
const uint32_t sdk_build_id = SDK_BUILD_ID;
