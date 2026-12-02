#include "kernel_internal.h"
static ec_status halo_shape(size_t source_stride,size_t output_stride,size_t width,size_t rows) {
    if(width==0u||rows==0u||source_stride<width+2u||output_stride<width) return EC_BAD_ARGUMENT;
    if(width>EC_MAX_TILE_WIDTH||rows>EC_MAX_TILE_ROWS||
        source_stride>EC_MAX_TILE_WIDTH+2u||output_stride>EC_MAX_TILE_WIDTH) return EC_LIMIT;
    return EC_OK;
}
ec_status ec_ca_step_halo(const uint8_t *source,size_t source_stride,
    uint8_t *output,size_t output_stride,size_t width,size_t rows,ec_metrics *metrics) {
    size_t y,x,source_count,output_count; ec_status status;
    if(source==NULL||output==NULL) return EC_BAD_ARGUMENT;
    status=halo_shape(source_stride,output_stride,width,rows);
    if(status!=EC_OK) return status;
    source_count=(rows+1u)*source_stride+width+2u; output_count=(rows-1u)*output_stride+width;
    if(ec_overlaps(source,source_count,output,output_count)) return EC_ALIAS;
    for(y=0;y<rows;++y) for(x=0;x<width;++x) {
        size_t p=(y+1u)*source_stride+x+1u;
        unsigned neighbors=(unsigned)((source[p-source_stride-1u]!=0u)+
            (source[p-source_stride]!=0u)+(source[p-source_stride+1u]!=0u)+
            (source[p-1u]!=0u)+(source[p+1u]!=0u)+
            (source[p+source_stride-1u]!=0u)+(source[p+source_stride]!=0u)+
            (source[p+source_stride+1u]!=0u));
        output[y*output_stride+x]=(uint8_t)(neighbors==3u||(neighbors==2u&&source[p]!=0u));
    }
    ec_metrics_add(metrics,0u,(uint64_t)width*rows*13u,source_count,width*rows,
        (uint64_t)width*rows*9u,width*rows); return EC_OK;
}
ec_status ec_diffusion_u16_halo(const uint16_t *source,size_t source_stride,
    uint16_t *output,size_t output_stride,size_t width,size_t rows,ec_metrics *metrics) {
    size_t y,x,source_count,output_count; ec_status status;
    if(source==NULL||output==NULL) return EC_BAD_ARGUMENT;
    status=halo_shape(source_stride,output_stride,width,rows);
    if(status!=EC_OK) return status;
    source_count=(rows+1u)*source_stride+width+2u; output_count=(rows-1u)*output_stride+width;
    if(ec_overlaps(source,source_count*sizeof(*source),output,output_count*sizeof(*output))) return EC_ALIAS;
    for(y=0;y<rows;++y) for(x=0;x<width;++x) {
        size_t p=(y+1u)*source_stride+x+1u;
        int32_t center=source[p];
        int32_t laplacian=(int32_t)source[p-source_stride]+source[p+source_stride]+
            source[p-1u]+source[p+1u]-4*center;
        output[y*output_stride+x]=(uint16_t)(center+laplacian/8);
    }
    ec_metrics_add(metrics,0u,(uint64_t)width*rows*8u,source_count*sizeof(*source),
        width*rows*sizeof(*output),(uint64_t)width*rows*5u*sizeof(*source),width*rows*sizeof(*output));
    return EC_OK;
}
ec_status ec_palette_rgb565(const uint8_t *indices,const uint16_t *palette,
    uint16_t *output,size_t pixels,ec_metrics *metrics) {
    size_t i;
    if(indices==NULL||palette==NULL||output==NULL||pixels==0u) return EC_BAD_ARGUMENT;
    if(pixels>EC_MAX_PIXELS) return EC_LIMIT;
    if(ec_overlaps(indices,pixels,output,pixels*sizeof(*output))||
        ec_overlaps(palette,256u*sizeof(*palette),output,pixels*sizeof(*output))) return EC_ALIAS;
    for(i=0;i<pixels;++i) output[i]=palette[indices[i]];
    ec_metrics_add(metrics,0u,pixels,pixels,pixels*sizeof(*output),pixels*sizeof(*palette),0u);
    return EC_OK;
}
ec_status ec_composite_rgb565(const uint16_t *foreground,const uint16_t *background,
    const uint8_t *alpha,uint16_t *output,size_t pixels,ec_metrics *metrics) {
    size_t i,bytes;
    if(foreground==NULL||background==NULL||alpha==NULL||output==NULL||pixels==0u) return EC_BAD_ARGUMENT;
    if(pixels>EC_MAX_PIXELS) return EC_LIMIT;
    bytes=pixels*sizeof(*output);
    if((foreground!=output&&ec_overlaps(foreground,bytes,output,bytes))||
        (background!=output&&ec_overlaps(background,bytes,output,bytes))||
        ec_overlaps(alpha,pixels,output,bytes)) return EC_ALIAS;
    for(i=0;i<pixels;++i) {
        unsigned a=alpha[i],b=255u-a,fg=foreground[i],bg=background[i];
        unsigned red=(((fg>>11)&31u)*a+((bg>>11)&31u)*b+127u)/255u;
        unsigned green=(((fg>>5)&63u)*a+((bg>>5)&63u)*b+127u)/255u;
        unsigned blue=((fg&31u)*a+(bg&31u)*b+127u)/255u;
        output[i]=(uint16_t)((red<<11)|(green<<5)|blue);
    }
    ec_metrics_add(metrics,pixels*3u,pixels*20u,pixels*5u,bytes,0u,0u); return EC_OK;
}
static unsigned triangle(uint32_t phase) {
    unsigned p=phase&255u; return p<128u?p*2u:510u-p*2u;
}
ec_status ec_procedural_tile_u8(uint8_t *output,size_t width,size_t rows,
    uint32_t origin_x,uint32_t origin_y,uint32_t phase,ec_metrics *metrics) {
    size_t y,x;
    if(output==NULL||width==0u||rows==0u) return EC_BAD_ARGUMENT;
    if(width>EC_MAX_TILE_WIDTH||rows>EC_MAX_TILE_ROWS||width*rows>EC_MAX_PIXELS) return EC_LIMIT;
    for(y=0;y<rows;++y) for(x=0;x<width;++x) {
        uint32_t xx=origin_x+(uint32_t)x,yy=origin_y+(uint32_t)y;
        unsigned v=triangle(xx*3u+phase)+triangle(yy*5u-phase)+triangle(xx+yy+phase*2u);
        output[y*width+x]=(uint8_t)(v/3u);
    }
    ec_metrics_add(metrics,0u,(uint64_t)width*rows*20u,0u,width*rows,0u,0u); return EC_OK;
}
