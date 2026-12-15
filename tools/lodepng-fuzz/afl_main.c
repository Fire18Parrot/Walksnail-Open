/* AFL++ persistent-mode harness for the goggles' LodePNG 20180611 OSD-font
   decoder. Mirrors lodepng_decode_fuzzer.cc: decode the SD-supplied PNG. */
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include "lodepng.h"
__AFL_FUZZ_INIT();
int main(void) {
#ifdef __AFL_HAVE_MANUAL_CONTROL
    __AFL_INIT();
#endif
    unsigned char *buf = __AFL_FUZZ_TESTCASE_BUF;
    while (__AFL_LOOP(100000)) {
        int len = __AFL_FUZZ_TESTCASE_LEN;
        unsigned w, h; unsigned char *img = 0;
        if (!lodepng_decode32(&img, &w, &h, buf, (size_t)len)) free(img);
        img = 0;
        if (!lodepng_decode24(&img, &w, &h, buf, (size_t)len)) free(img);
        LodePNGState st; lodepng_state_init(&st);
        st.decoder.read_text_chunks = 1; st.decoder.remember_unknown_chunks = 1;
        unsigned char *o = 0; unsigned ow, oh;
        if (!lodepng_decode(&o, &ow, &oh, &st, buf, (size_t)len)) free(o);
        lodepng_state_cleanup(&st);
    }
    return 0;
}
