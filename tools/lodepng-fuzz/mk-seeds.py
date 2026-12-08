import zlib, struct, os
import sys
OUT=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),"corpus")
os.makedirs(OUT, exist_ok=True)
def chunk(t,d): return struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d)&0xffffffff)
SIG=b"\x89PNG\r\n\x1a\n"
def ihdr(w,h,bd,ct,interlace=0): return chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,bd,ct,0,0,interlace))
def write(name,*chunks):
    open(os.path.join(OUT,name),"wb").write(SIG+b"".join(chunks))
# raw scanline helpers (filter byte 0 per row)
def gray_rows(w,h,bd):
    # pack bd-bit samples; simplest: all zero bytes sized for row
    import math
    rowbytes=(w*bd+7)//8
    return b"".join(b"\x00"+b"\xA5"*rowbytes for _ in range(h))
# 1) interlaced (Adam7) truecolor 8-bit -> ffmpeg never emits this
w,h=16,16
raw=b"".join(b"\x00"+b"\x7f"*(w*3) for _ in range(h))
write("t_interlace_rgb8.png", ihdr(w,h,8,2,interlace=1), chunk(b"IDAT",zlib.compress(raw)), chunk(b"IEND",b""))
# 2) bit depths 1/2/4 palette + tRNS (transparent palette)
for bd in (1,2,4,8):
    rowbytes=(w*bd+7)//8
    raw=b"".join(b"\x00"+b"\x01"*rowbytes for _ in range(h))
    plte=b"".join(struct.pack("BBB",i*16%256,i*8%256,i*4%256) for i in range(1<<bd))
    trns=b"\x80"*(1<<bd)
    write(f"t_pal{bd}_trns.png", ihdr(w,h,bd,3), chunk(b"PLTE",plte), chunk(b"tRNS",trns), chunk(b"IDAT",zlib.compress(raw)), chunk(b"IEND",b""))
# 3) 16-bit RGBA with bKGD + sBIT + pHYs
raw=b"".join(b"\x00"+b"\x12\x34"*(w*4) for _ in range(h))
extras=chunk(b"bKGD",struct.pack(">HHH",1,2,3))+chunk(b"sBIT",b"\x10\x10\x10\x10")+chunk(b"pHYs",struct.pack(">IIB",2835,2835,1))
write("t_rgba16_meta.png", ihdr(w,h,16,6), extras, chunk(b"IDAT",zlib.compress(raw)), chunk(b"IEND",b""))
# 4) text chunks tEXt / zTXt / iTXt (LodePNG text-reading path)
raw=b"".join(b"\x00"+b"\x33"*(w) for _ in range(h))
tEXt=chunk(b"tEXt",b"Comment\x00hello world")
zTXt=chunk(b"zTXt",b"Src\x00\x00"+zlib.compress(b"compressed text payload"))
iTXt=chunk(b"iTXt",b"Key\x00\x00\x00en\x00Key\x00unicode text")
write("t_gray8_text.png", ihdr(w,h,8,0), tEXt, zTXt, iTXt, chunk(b"IDAT",zlib.compress(raw)), chunk(b"IEND",b""))
# 5) gray+alpha (color type 4), 8-bit
raw=b"".join(b"\x00"+b"\x40\xc0"*w for _ in range(h))
write("t_grayalpha8.png", ihdr(w,h,8,4), chunk(b"IDAT",zlib.compress(raw)), chunk(b"IEND",b""))
# 6) all PNG filter types across rows (truecolor 8-bit)
rows=b""
for f in range(h):
    rows+=bytes([f%5])+b"\x55"*(w*3)
write("t_filters_rgb8.png", ihdr(w,h,8,2), chunk(b"IDAT",zlib.compress(rows)), chunk(b"IEND",b""))
print("generated:", sorted(os.listdir(OUT))[:20], "count:", len([f for f in os.listdir(OUT) if f.startswith('t_')]))
