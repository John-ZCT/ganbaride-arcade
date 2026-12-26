#include "hw.h"
#include "arcade.h"
#include "net.h"
#include <time.h>
int selftest(int part, int parts);
#ifdef GPU                                               // the same with the graphics chip, drawn to memory
#include <EGL/egl.h>
static u32 seen[2 * 768 * 1024]; FILE *data_open(const char *n) { return fopen(n, "rb"); }
static void chip(void) { EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY); eglInitialize(d,0,0); EGLConfig g; EGLint n; eglChooseConfig(d,(EGLint[]){EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,0x40,EGL_NONE},&g,1,&n); EGLSurface s=eglCreatePbufferSurface(d,g,(EGLint[]){EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE}); EGLContext c=eglCreateContext(d,g,0,(EGLint[]){EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE}); if(!eglMakeCurrent(d,s,s,c)||!gl_start()) fprintf(stderr,"no graphics chip: %x\n",eglGetError()); }
#endif
u8 *code_at(const Chunk *k, u32 a){ static u8 *b[4]; static const char *n[4]={"arm9.bin","arm7.bin"}; static u8 ov[8][0x30000]; static u32 ovn[8]; if(a&3) return 0;
 if(!b[0]) for(int i=0;i<10;i++){ char p[200]; if(i<2) sprintf(p,"../rom-analysis/extracted/code/%s",n[i]); else sprintf(p,"../rom-analysis/extracted/code/overlay9_%02d.bin",i-2); FILE*f=fopen(p,"rb"); if(!f){perror(p);exit(1);} if(i<2){b[i]=malloc(0xa0000);fread(b[i],1,0xa0000,f);} else ovn[i-2]=fread(ov[i-2],1,0x30000,f); fclose(f);}
 if(a<k->lo||a>=k->lo+0x400) return 0;
 if(k->ov>=0){ u32 o=a-overlays[k->ov].base; return a>=overlays[k->ov].base&&o+4<=ovn[k->ov]?ov[k->ov]+o:0; }
 if(k->cpu==9) return a>=0x2000000&&a<0x20973e0?b[0]+a-0x2000000:a>=0x1ff8000&&a<0x1ff82a0?b[0]+0x973e0+a-0x1ff8000:0;
 u32 s1=R32(b[1],0x2635c); return a>=0x2380000&&a<0x23802e4?b[1]+a-0x2380000:a>=0x37f8000&&a<0x37f8000+s1?b[1]+0x2e4+a-0x37f8000:a>=0x27e0000&&a<0x27e0000+R32(b[1],0x26368)?b[1]+0x2e4+s1+a-0x27e0000:0; }
static void tell(const char*s){ fprintf(stderr,"lobby: %s\n",s); }
// archives ROM DATA OUT: every changed archive as the game gets it: number, size, bytes
static int archives(char**v){ FILE*f=fopen(v[2],"rb"); fseek(f,0,SEEK_END); romsize=ftell(f); rewind(f); rom=malloc(romsize); fread(rom,1,romsize,f); fclose(f); if(!zh_load(v[3])) return 1;
 f=fopen(v[4],"wb"); u32 fat=R32(rom,0x48),n=R32(rom,0x4c)/8,k=0; for(u32 i=0;i<n;i++){ u32 a=R32(rom,fat+i*8),h[2]={i,R32(rom,fat+i*8+4)-a}; if(a<zh_from) continue; zh_need(a); fwrite(h,4,2,f); fwrite(rom+a,1,h[1],f); k++; } fclose(f); printf("%u archives\n",k); return 0; }
int main(int c,char**v){ if(c==5&&!strcmp(v[1],"archives")) return archives(v); if(c>1&&!strcmp(v[1],"selftest")) return selftest(c>3?atoi(v[2]):0,c>3?atoi(v[3]):0); FILE*f=fopen(v[1],"rb"); fseek(f,0,SEEK_END); romsize=ftell(f); rewind(f); rom=malloc(romsize); fread(rom,1,romsize,f); fclose(f);
 verbose=!getenv("QUIET"); { extern int walking; walking=getenv("WALK")!=0; } if(getenv("ARCADE")) arcade=atoi(getenv("ARCADE")); if(getenv("NET")) { static char to[64]; int side,port; sscanf(getenv("NET"),"%d,%d,%63s",&side,&port,to); if(!net_direct(side,port,to)) fprintf(stderr,"no network\n"); } if(getenv("LOBBY")) { static int no; char pin[8]; int side=atoi(getenv("LOBBY")); sprintf(pin,"%.6s",side==2?getenv("LOBBY")+2:"000000"); if(!lobby(side,pin,tell,&no)) return 1; } if(getenv("NETDELAY")) net_delay=atoi(getenv("NETDELAY")); if(getenv("SPEED")) speedup=atoi(getenv("SPEED")); gx_smooth=!getenv("NOSMOOTH"); if(getenv("ZH")) fprintf(stderr,"Chinese data: %s\n",zh_load(getenv("ZH"))?"loaded":"NOT loaded"); if(getenv("CARDS")) fprintf(stderr,"cards: %d\n",cards_load(getenv("CARDS"))); cpu_init();
#ifdef GPU
 chip();
#endif
 hw_init(getenv("SAVE")?getenv("SAVE"):"obj/boot-test.sav"); u32 n=atoi(v[2]); FILE*w=getenv("WAV")?fopen(getenv("WAV"),"wb"):0;
 if(getenv("LOAD")){ FILE*o=fopen(getenv("LOAD"),"rb"); hw_state(o,1); fclose(o); }
 if(c==4&&v[3][0]=='@'){ static char*w_[30003],t[1<<20]; FILE*o=fopen(v[3]+1,"rb"); fread(t,1,sizeof t-1,o); fclose(o); c=3; for(char*q=strtok(t," \r\n");q&&c<30003;q=strtok(0," \r\n")) w_[c++]=q; v=w_; }
 // remaining arguments, or @FILE with them inside: frame:shot  frame:keys=HEX  frame:touch=X,Y  frame:up  frame:poke=ADDR,VALUE  frame:save=FILE (whole machine, continue with LOAD=FILE)
 while(frame<n){ if(!vcount) for(int i=3;i<c;i++){ u32 f=strtoul(v[i],0,10); char*a=strchr(v[i],':'); if(!a||f!=frame) continue; a++;
   if(!strncmp(a,"keys=",5)) keys=strtoul(a+5,0,16); else if(!strncmp(a,"touch=",6)){ sscanf(a+6,"%d,%d",&touch_x,&touch_y); touching=1; } else if(!strcmp(a,"up")) touching=0; else if(!strncmp(a,"poke=",5)){ u32 pa=0,pv=0; sscanf(a+5,"%x,%x",&pa,&pv); wr32(&cpu9,pa,pv); } else if(!strncmp(a,"save=",5)){ FILE*o=fopen(a+5,"wb"); hw_state(o,0); fclose(o); }
   else if(!strcmp(a,"shot")){ char p[99]; sprintf(p,"obj/shot_%05u.raw",f); FILE*o=fopen(p,"wb"); 
#ifdef GPU
 gl_read(seen); fwrite(seen,1,sizeof seen,o);
#else
 fwrite(fb,1,sizeof fb,o);
#endif
 fclose(o); } }
  if(getenv("TIME")&&!vcount){ static double last; static u32 n_,slow; static double sum,top; struct timespec q; clock_gettime(CLOCK_MONOTONIC,&q); double now=q.tv_sec*1e3+q.tv_nsec/1e6,d=now-last; if(last){ sum+=d; n_++; slow+=d>16.7; if(d>top) top=d; } last=now; if(frame%200==0&&n_){ fprintf(stderr,"frame %u: %.1f ms on average, slowest %.1f, %u of %u too slow\n",frame,sum/n_,top,slow,n_); sum=top=n_=slow=0; } }
  if(getenv("PACE")&&!vcount){ static struct timespec q; static s64 at; clock_gettime(CLOCK_MONOTONIC,&q); const s64 t=q.tv_sec*1000000000ll+q.tv_nsec; if(!at) at=t; if(t<at) nanosleep(&(struct timespec){0,at-t},0); at+=16715114; }      // as fast as the real one
  hw_line();
#ifdef GPU
  for(Frame*g;(g=gl_take(0));gl_done(g)){ gl_draw(g);
   if(getenv("DUMP")&&frame==atoi(getenv("DUMP"))) for(int i=0;i<g->nlist;i++) for(int j=0;j<g->list[i].nb;j++){ Batch*b=&g->list[i].b[j]; Corner*o=&g->list[i].c[b->first]; fprintf(stderr,"list %d layer %d blend %d: n %d tex %d wrap %d md %d fmt %d Z %d id %d trans %d, first corner %.0f %.0f %.6f w %g st %g %g colour %g %g %g alpha %g box %d %d %d %d\n",i,g->list[i].layer,g->list[i].blend,b->n,b->tex,b->wrap,b->md,b->fmt,b->Z,b->id,b->trans,o->x,o->y,o->z,1/o->w,o->s,o->t,o->c[0],o->c[1],o->c[2],o->pa,o->box[0],o->box[1],o->box[2],o->box[3]); } }
#endif
  s16 b[64]; int k; while((k=snd_take(b,16))) if(w) fwrite(b,4,k,w); }
 hw_save();
 fprintf(stderr,"frame %u: ARM9 pc=%08x halt=%d ie=%08x | ARM7 pc=%08x halt=%d ie=%08x | DISPCNT %08x %08x POWCNT %04x\n",frame,cpu9.pc,cpu9.halt,cpu9.ie,cpu7.pc,cpu7.halt,cpu7.ie,R32(io9,0),R32(io9,0x1000),R16(io9,0x304)); }
