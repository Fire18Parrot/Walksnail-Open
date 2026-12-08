// Fuzz the LodePNG 20180611 decoder (as embedded in the goggles' libmultimedia.so,
// used to decode custom OSD-font PNGs loaded from /record/userfont by GlassesUI,
// which runs as root). Mirrors the device decode path: decode an attacker PNG to
// 32-bit RGBA, then also try the stateful decoder (metadata/text chunks).
#include <stdint.h>
#include <stdlib.h>
#include "lodepng.h"
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    unsigned w, h;
    unsigned char *img = 0;
    // default decode (what lodepng_decode32_file / comp_osd_open path uses)
    if (!lodepng_decode32(&img, &w, &h, data, size)) free(img);
    img = 0;
    if (!lodepng_decode24(&img, &w, &h, data, size)) free(img);
    // stateful: exercise text/metadata + inspect
    {
        LodePNGState st; lodepng_state_init(&st);
        st.decoder.read_text_chunks = 1;
        st.decoder.remember_unknown_chunks = 1;
        unsigned char *o = 0; unsigned ow, oh;
        if (!lodepng_decode(&o, &ow, &oh, &st, data, size)) free(o);
        lodepng_state_cleanup(&st);
    }
    return 0;
}
