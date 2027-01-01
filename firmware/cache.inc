/* Worker only. The display remains untouched until every read succeeds.
 * Cache storage aliases the regular 48-row scratch outside shelf mode. */
#define STRIP 8
#define MAIN_BYTES 39936
#define SIDE_BYTES 14592
#define MAIN_IMG ((u8*)M4_BAND_BUF_VA + STRIP*720*4)
#define SIDE_IMG(i) (MAIN_IMG + MAIN_BYTES + (i)*SIDE_BYTES)
_Static_assert(STRIP*720*4+MAIN_BYTES+5*SIDE_BYTES<=48*720*4,"shelf cache");
 /* 1-based; zero marks invalid */
typedef struct {
    const u32 *pal;
    const u8 *p,*end;
    u32 color,left;
} stream_t;
static void stream_init(stream_t *s,const u8 *p,u32 size){
    s->pal=(const u32*)p;s->p=p+256;s->end=p+size;s->left=0;
}
static int expand(stream_t *s,u32 *dst,u32 count){
    if(!s->pal)return 1;
    while(count){
        if(!s->left){
            if(s->p>=s->end)return 0;
            u32 v=*s->p++;
            s->color=s->pal[v&63];s->left=1+(v>>6);
            if(s->left==4){
                if(s->p>=s->end || !*s->p)return 0;
                s->left=*s->p++;
            }
        }
        u32 n=count<s->left?count:s->left;
        count-=n;s->left-=n;
        while(n--)*dst++=s->color;
    }
    return 1;
}
static int cache_get(u32 slot,u8 id){
    if(tags[slot]==id+1)return 1;
    fs_file_t f;
    if(!tile_open(&f,slot?'T':'R',id))return 0;
    u32 n=slot?SIDE_BYTES:MAIN_BYTES,crc;
    u8 *dst=slot?SIDE_IMG(slot-1):MAIN_IMG;
    tags[slot]=0;
    int ok=read_all(&f,&crc,4)&&read_all(&f,dst,n);
    if(fw_fs_close(&f)<0 || !ok || p_crc32(dst,n)!=crc)return 0;
    tags[slot]=id+1;
    return 1;
}
static int prepare(stream_t *s,const zpitt_ui_state_t *st){
    u8 list[65],ids[5]={0};
    int n=shelf_visible(list,st->cfg,st->pack_count,st->shelf_cat),i=0;
    while(i<n && list[i]!=st->cursor)i++;
    if(i==n||!cache_get(0,st->cursor))return 0;
    stream_init(s+2,MAIN_IMG,MAIN_BYTES);
    for(int j=0;j<5;j++){
        if(n==1 || (n<4 && (j==0||j==4)))continue;
        ids[j]=1+list[(i+j-2+n)%n];
    }
    for(int j=0;j<5;j++){
        if(!ids[j])continue;
        int slot=1;
        while(slot<=5 && tags[slot]!=ids[j])slot++;
        if(slot>5){
            for(slot=1;slot<=5;slot++){
                int k=0;
                while(k<5 && tags[slot] && ids[k]!=tags[slot])k++;
                if(!tags[slot]||k==5)break;
            }
            if(slot>5 || !cache_get(slot,ids[j]-1))return 0;
        }
        if(j!=2){
            u8 *p=SIDE_IMG(slot-1);
            if(j==0||j==4)stream_init(s+j,p+8192,SIDE_BYTES-8192);
            else stream_init(s+j,p,8192);
        }
    }
    return 1;
}
static int render_strip(stream_t *s,u32 *band){
    if(!expand(s+2,band,720*STRIP))return 0;
    static const u16 x[]={34,144,0,454,570};
    if(s_band_y0>=136 && s_band_y0<328)
        for(int j=0;j<5;j++)if(j!=2)
            for(int r=0;r<STRIP;r++)
                if(!expand(s+j,band+720*r+x[j],112))return 0;
    return 1;
}
