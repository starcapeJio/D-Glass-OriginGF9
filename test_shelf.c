// SPDX-License-Identifier: MIT
#include "dg_shelf.h"
#include <stdio.h>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>

static int check(const uint8_t *data, size_t size, unsigned rows, unsigned width) {
    uint32_t line[720];
    dg_reader r;
    if (!dg_init(&r, data, size)) return 0;
    while (rows--) if (!dg_pixels(&r, line, width)) return 0;
    return !r.pending;
}
int main(int argc, char **argv) {
    uint8_t payload[258] = {0};
    uint32_t out[2];
    dg_reader r;
    payload[4] = 42;
    payload[256] = 193;
    payload[257] = 3;
    assert(!dg_init(&r, payload, 255));
    assert(!check(payload, 257, 1, 1));
    assert(dg_init(&r, payload, 258));
    assert(dg_pixels(&r, out, 2) && out[1]==42);
    assert(dg_pixels(&r, out, 1) && out[0]==42);
    assert(!dg_pixels(&r, out, 1));
    payload[257]=0;
    assert(!check(payload, 258, 1, 1));
    assert(dg_position(0,0,0)==-1 && dg_position(3,0,-2)==-1);
    assert(dg_position(65,0,-1)==64 && dg_position(65,64,1)==0);
    for(unsigned n=1;n<=65;n++) for(unsigned i=0;i<n;i++) {
        assert(dg_position(n,i,0)==(int)i);
        for(int k=-2;k<=2;k++) {
            int j=dg_position(n,i,k);
            assert(j>=-1 && j<(int)n);
        }
    }
    for(int i=1;i<argc;i++) {
        static uint8_t file[39953];
        FILE *fp=fopen(argv[i],"rb");
        if(!fp) return 2;
        size_t n=fread(file,1,sizeof(file),fp);
        int failed=ferror(fp);
        fclose(fp);
        if(failed || n<16 || dg_le32(file)!=0x37464347) return 3;
        if(n==39952 && file[9]=='R' && check(file+16,39936,432,720)) continue;
        if(n==14608 && file[9]=='T' && check(file+16,8192,192,112)
           && check(file+8208,6400,192,112)) continue;
        fprintf(stderr,"Unexpected tile: %s\n",argv[i]);
        return 4;
    }
    printf("PASS: shelf positions, stream boundaries, %d optional files\n",argc-1);
    return 0;
}


