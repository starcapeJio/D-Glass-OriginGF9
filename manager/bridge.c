
static u32 display[480*720], pool[100000];
void *p_lease(u32 size){return size<=sizeof pool?pool:0;}
void p_unlease(void *p){}
void *p_memcpy(void *d,const void *s,u32 n){for(u32 i=0;i<n;i++) ((u8*)d)[i]=((const u8*)s)[i];return d;}
void *p_memset(void *d,int k,u32 n){for(u32 i=0;i<n;i++) ((u8*)d)[i]=k;return d;}
void *memcpy(void *d,const void *s,unsigned long long n){return p_memcpy(d,s,n);}
void *memset(void *d,int k,unsigned long long n){return p_memset(d,k,n);}
u32 p_ticks(void){return 0;}
u32 ui_bg_alpha(void){return 255;}
const char *tr(const char *s){return s;}
const glyph *i18n_glyph(const font *f,unsigned cp,const u8 **blob){return 0;}
/* PC-only adapter. Label bytes are 320 x 150, row major, 16 ink indices. */
__declspec(dllexport) void render_roll(const u8* label,u32 color,u32 *output){
 g_init(display);can_init();g_band(display,0,480);g_noclip();can_frame();
 can_stage(262,150);
 slot *c=&slot0;cur=c;c->film=1;c->gloss=242;c->leader_ramp=R_LEADER;c->leader_lv=LV12(120);
 for(int v=0;v<256;v++)
   ramp_tab[R_BLUE][v]=v<=132?lerp_rgb(0x040406,color,v,132):lerp_rgb(color,0xfff9ef,v-132,123);
 c->npal=16;
 for(int i=0;i<16;i++)c->pal[i]=(R_BLUE<<12)|LV12(132+8*i);
 c->pal[0]=(R_BLUE<<12)|LV12(132);
 c->pal[1]=(R_BLUE<<12)|LV12(50);
 c->pal[2]=(R_AMBER<<12)|LV12(210);
 c->pal[3]=(R_GRAY<<12)|LV12(26);
 c->pal[4]=(R_GRAY<<12)|LV12(227);
 c->pal[15]=(R_GRAY<<12)|LV12(255);
 c->pal[14]=(R_GRAY<<12)|LV12(245);
 c->pal[13]=(R_GRAY<<12)|LV12(226);
 c->pal[5]=(R_BLUE<<12)|LV12(175);
 for(int y=0;y<TH;y++)for(int x=0;x<TW;x++)tset(c,x,y,label[y*TW+x]&15);
 can_pose pose={360*256,262,256,0,256,256,0,28};
 can_shadow(360,262,70,8,150);can_draw(1,&pose);
 for(int y=0;y<227;y++)for(int x=0;x<227;x++)output[y*227+x]=display[(53+y)*720+250+x];
}
