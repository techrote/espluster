/* SPDX-License-Identifier: MIT
 * Host-only wrappers around pinned upstream codecs. No target opcode or
 * firmware admission. Timed calls include codec allocation/copy, not I/O.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <setjmp.h>
#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include "qoi.h"
#include "heatshrink_encoder.h"
#include "heatshrink_decoder.h"
#include "jpeglib.h"

typedef struct { struct jpeg_error_mgr pub; jmp_buf jump; } jpeg_error;
static void jpeg_fail(j_common_ptr c) { longjmp(((jpeg_error *)c->err)->jump,1); }
/* Keep mutable libjpeg/error ownership on the heap so values inspected after
 * longjmp are not indeterminate modified automatic variables. */
typedef struct { struct jpeg_compress_struct c; jpeg_error e; unsigned char *data; unsigned long bytes; } jpeg_encoder;
typedef struct { struct jpeg_decompress_struct c; jpeg_error e; } jpeg_decoder;

static ptrdiff_t hs_encode(const uint8_t *src,size_t bytes,uint8_t *dst,size_t capacity) {
    heatshrink_encoder e; heatshrink_encoder_reset(&e);
    size_t in=0,out=0,steps=0; const size_t budget=bytes*32u+capacity*2u+1024u;
    for (;;) {
        if(in<bytes) {
            size_t n=0,chunk=bytes-in<32u?bytes-in:32u;
            if(heatshrink_encoder_sink(&e,(uint8_t *)src+in,chunk,&n)<0)return -1;
            in+=n;
        }
        HSE_poll_res result;
        do {
            if(++steps>budget || out==capacity)return -1;
            size_t n=0,room=capacity-out<64u?capacity-out:64u;
            result=heatshrink_encoder_poll(&e,dst+out,room,&n);
            if(result<0)return -1;
            out+=n;
        } while(result==HSER_POLL_MORE);
        if(in==bytes && heatshrink_encoder_finish(&e)==HSER_FINISH_DONE)return (ptrdiff_t)out;
    }
}
static ptrdiff_t hs_decode(const uint8_t *src,size_t bytes,uint8_t *dst,size_t capacity) {
    heatshrink_decoder d;heatshrink_decoder_reset(&d);
    size_t in=0,out=0,steps=0;const size_t budget=bytes*32u+capacity*2u+1024u;
    for (;;) {
        if(in<bytes) {
            size_t n=0,chunk=bytes-in<32u?bytes-in:32u;
            if(heatshrink_decoder_sink(&d,(uint8_t *)src+in,chunk,&n)<0)return -1;
            in+=n;
        }
        HSD_poll_res result;
        do {
            if(++steps>budget || out==capacity)return -1;
            size_t n=0,room=capacity-out<64u?capacity-out:64u;
            result=heatshrink_decoder_poll(&d,dst+out,room,&n);
            if(result<0)return -1;
            out+=n;
        } while(result==HSDR_POLL_MORE);
        if(in==bytes && heatshrink_decoder_finish(&d)==HSDR_FINISH_DONE)return (ptrdiff_t)out;
    }
}

ptrdiff_t lab_encode(int mode,int quality,const uint8_t *src,size_t bytes,
                     unsigned width,unsigned height,uint8_t *dst,size_t capacity) {
    if(!src||!dst||!width||!height||width>4096||height>4096)return -1;
    if(mode==2)return hs_encode(src,bytes,dst,capacity);
    if(bytes!=(size_t)width*height*3u)return -1;
    if(mode==1) {
        const qoi_desc desc={width,height,3,QOI_SRGB};int written=0;
        void *encoded=qoi_encode(src,&desc,&written);
        if(!encoded || written<0 || (size_t)written>capacity){free(encoded);return -1;}
        memcpy(dst,encoded,(size_t)written);free(encoded);return written;
    }
    if(mode!=3||quality<1||quality>100)return -1;
    jpeg_encoder *j=calloc(1,sizeof(*j));if(!j)return -1;
    j->c.err=jpeg_std_error(&j->e.pub);j->e.pub.error_exit=jpeg_fail;
    if(setjmp(j->e.jump)){jpeg_destroy_compress(&j->c);free(j->data);free(j);return -1;}
    jpeg_create_compress(&j->c);jpeg_mem_dest(&j->c,&j->data,&j->bytes);
    j->c.image_width=width;j->c.image_height=height;j->c.input_components=3;j->c.in_color_space=JCS_RGB;
    jpeg_set_defaults(&j->c);jpeg_set_quality(&j->c,quality,TRUE);
    j->c.dct_method=JDCT_ISLOW;j->c.optimize_coding=FALSE;
    /* Explicit ordinary JPEG 4:2:0. This is an independent frame, not a
     * temporal video codec or AVI/container implementation. */
    j->c.comp_info[0].h_samp_factor=2;j->c.comp_info[0].v_samp_factor=2;
    j->c.comp_info[1].h_samp_factor=j->c.comp_info[2].h_samp_factor=1;
    j->c.comp_info[1].v_samp_factor=j->c.comp_info[2].v_samp_factor=1;
    jpeg_start_compress(&j->c,TRUE);
    while(j->c.next_scanline<j->c.image_height) {
        JSAMPROW row=(JSAMPROW)(src+(size_t)j->c.next_scanline*width*3u);
        if(jpeg_write_scanlines(&j->c,&row,1)!=1){jpeg_destroy_compress(&j->c);free(j->data);free(j);return -1;}
    }
    jpeg_finish_compress(&j->c);jpeg_destroy_compress(&j->c);
    const ptrdiff_t written=j->bytes>capacity ? -1 : (ptrdiff_t)j->bytes;
    if(written>=0)memcpy(dst,j->data,(size_t)written);
    free(j->data);free(j);return written;
}

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
ptrdiff_t lab_decode(int mode,const uint8_t *src,size_t bytes,unsigned width,
                     unsigned height,uint8_t *dst,size_t capacity) {
    if(!src||!dst||!width||!height||width>4096||height>4096)return -1;
    if(mode==2)return hs_decode(src,bytes,dst,capacity);
    const size_t expected=(size_t)width*height*3u;
    if(capacity<expected)return -1;
    if(mode==1) {
        static const uint8_t end[8]={0,0,0,0,0,0,0,1};
        if(bytes<22||bytes>INT_MAX||memcmp(src,"qoif",4)||be32(src+4)!=width||
           be32(src+8)!=height||src[12]!=3||memcmp(src+bytes-8,end,8))return -1;
        qoi_desc desc;void *decoded=qoi_decode(src,(int)bytes,&desc,3);
        if(!decoded)return -1;
        memcpy(dst,decoded,expected);free(decoded);return (ptrdiff_t)expected;
    }
    if(mode!=3||bytes<4||src[0]!=0xff||src[1]!=0xd8||src[bytes-2]!=0xff||src[bytes-1]!=0xd9)return -1;
    jpeg_decoder *j=calloc(1,sizeof(*j));if(!j)return -1;
    j->c.err=jpeg_std_error(&j->e.pub);j->e.pub.error_exit=jpeg_fail;
    if(setjmp(j->e.jump)){jpeg_destroy_decompress(&j->c);free(j);return -1;}
    jpeg_create_decompress(&j->c);jpeg_mem_src(&j->c,src,(unsigned long)bytes);
    if(jpeg_read_header(&j->c,TRUE)!=JPEG_HEADER_OK||j->c.image_width!=width||j->c.image_height!=height) {
        jpeg_destroy_decompress(&j->c);free(j);return -1;
    }
    j->c.out_color_space=JCS_RGB;j->c.dct_method=JDCT_ISLOW;j->c.do_fancy_upsampling=TRUE;
    if(!jpeg_start_decompress(&j->c)){jpeg_destroy_decompress(&j->c);free(j);return -1;}
    while(j->c.output_scanline<j->c.output_height) {
        JSAMPROW row=dst+(size_t)j->c.output_scanline*width*3u;
        if(jpeg_read_scanlines(&j->c,&row,1)!=1){jpeg_destroy_decompress(&j->c);free(j);return -1;}
    }
    if(!jpeg_finish_decompress(&j->c)){jpeg_destroy_decompress(&j->c);free(j);return -1;}
    jpeg_destroy_decompress(&j->c);free(j);return (ptrdiff_t)expected;
}
size_t lab_hs_encoder_work_bytes(void){return sizeof(heatshrink_encoder);}
size_t lab_hs_decoder_work_bytes(void){return sizeof(heatshrink_decoder);}
unsigned lab_hs_window_bits(void){return HEATSHRINK_STATIC_WINDOW_BITS;}
