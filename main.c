#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("BLOODLINE", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define GROUND 236
#define RGBA(r,g,b,a) (((unsigned)(a)<<24)|((b)<<16)|((g)<<8)|(r))
#define RGB(r,g,b) RGBA(r,g,b,255)
#define FMT (GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D)

static unsigned int __attribute__((aligned(16))) list[262144];
typedef struct { unsigned int c; short x,y,z; } V;

static int exit_cb(int a,int b,void *c){ sceKernelExitGame(); return 0; }
static int cb_thread(SceSize s,void *p){
  sceKernelRegisterExitCallback(sceKernelCreateCallback("exit",exit_cb,NULL));
  sceKernelSleepThreadCB(); return 0;
}

/* ---------- drawing ---------- */
static void rect(int x,int y,int w,int h,unsigned c){
  V *v=sceGuGetMemory(2*sizeof(V));
  v[0]=(V){c,x,y,0}; v[1]=(V){c,x+w,y+h,0};
  sceGuDrawArray(GU_SPRITES,FMT,2,0,v);
}
static void grad(int y,int h,unsigned top,unsigned bot){
  V *v=sceGuGetMemory(4*sizeof(V));
  v[0]=(V){top,0,y,0}; v[1]=(V){top,480,y,0};
  v[2]=(V){bot,0,y+h,0}; v[3]=(V){bot,480,y+h,0};
  sceGuDrawArray(GU_TRIANGLE_STRIP,FMT,4,0,v);
}
static void circle(float x,float y,float r,unsigned c){
  V *v=sceGuGetMemory(16*sizeof(V)); int i;
  v[0]=(V){c,x,y,0};
  for(i=0;i<15;i++){ float a=i*6.2831853f/14; v[i+1]=(V){c,x+cosf(a)*r,y+sinf(a)*r,0}; }
  sceGuDrawArray(GU_TRIANGLE_FAN,FMT,16,0,v);
}
static void limb(float x1,float y1,float r1,float x2,float y2,float r2,unsigned c){
  float dx=x2-x1,dy=y2-y1,l=sqrtf(dx*dx+dy*dy)+.001f,nx=-dy/l,ny=dx/l;
  V *v=sceGuGetMemory(4*sizeof(V));
  v[0]=(V){c,x1+nx*r1,y1+ny*r1,0}; v[1]=(V){c,x1-nx*r1,y1-ny*r1,0};
  v[2]=(V){c,x2+nx*r2,y2+ny*r2,0}; v[3]=(V){c,x2-nx*r2,y2-ny*r2,0};
  sceGuDrawArray(GU_TRIANGLE_STRIP,FMT,4,0,v);
  circle(x1,y1,r1,c); circle(x2,y2,r2,c);
}
static const short font[36]={
 025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
 065555,025552,065644,025563,065655,034216,072222,055557,055552,055775,055255,055222,071247,
 075557,026227,071747,071717,055711,074717,074757,071111,075757,075717};
static void text(int x,int y,int s,unsigned c,const char *t){
  for(;*t;t++,x+=4*s){
    int g,i;
    if(*t>='A'&&*t<='Z') g=*t-'A'; else if(*t>='0'&&*t<='9') g=26+*t-'0'; else continue;
    for(i=0;i<15;i++) if(font[g]>>(14-i)&1) rect(x+i%3*s,y+i/3*s,s,s,c);
  }
}

/* ---------- game ---------- */
enum {IDLE,LP,HP,KICK,SPEC,THROW,ULT,HURT,DOWN};
/* startup, last active frame, total, reach, damage */
static const int mv[7][5]={{0},{5,9,16,50,5},{12,17,34,60,12},{9,14,27,68,9},
  {16,30,44,60,14},{4,8,36,42,16},{24,40,70,110,32}};
typedef struct {
  float x,y,vy,px; int id,hp,meter,bp,dir,st,t,stun,guard,crouch,hit,combo,ct,wins,wave;
} F;
static F f[2];
static int frame,spark; static float sx,sy;
static const char *names[2]={"KAIRO","RENJI"};

static void damage(F *a,F *b,int d,int unblock,int knock){
  if(b->st==DOWN) return;
  if(b->st>=LP && b->st<=ULT && b->t<mv[b->st][0]) d=d*3/2; /* counter hit */
  if(a->bp) d=d*3/2;
  if(b->guard && !unblock){ d/=5; b->x+=a->dir*7; }
  else {
    b->st=knock?DOWN:HURT; b->stun=knock?60:18; b->t=0; b->x+=a->dir*(knock?28:8);
    a->combo++; a->ct=45;
  }
  b->hp-=d; if(b->hp<=0){ b->hp=0; b->st=DOWN; b->stun=100000; }
  a->meter+=d*2; b->meter+=d;
  if(a->meter>100) a->meter=100;
  if(b->meter>100) b->meter=100;
  a->hit=1; spark=10; sx=b->x-a->dir*10; sy=b->y-72;
}

static void update(F *a,F *b,unsigned held,unsigned press){
  int m=IDLE,air;
  if(a->bp) a->bp--;
  if(a->ct) a->ct--; else a->combo=0;
  a->y+=a->vy;
  if(a->y<GROUND) a->vy+=.55f; else { a->y=GROUND; a->vy=0; }
  if(a->wave){
    a->px+=a->wave*5;
    if(fabsf(a->px-b->x)<22 && b->y>GROUND-30){ damage(a,b,14,0,0); a->wave=0; }
    if(a->px<0||a->px>480) a->wave=0;
  }
  a->guard=a->crouch=0; a->t++;
  if(a->st>=HURT){ if(--a->stun<=0) a->st=IDLE; return; }
  air=a->y<GROUND;
  if((held&PSP_CTRL_SQUARE)&&(held&PSP_CTRL_TRIANGLE)&&(press&(PSP_CTRL_SQUARE|PSP_CTRL_TRIANGLE))) m=THROW;
  else if(press&PSP_CTRL_CIRCLE) m=a->bp?ULT:SPEC;
  else if(press&PSP_CTRL_TRIANGLE) m=HP;
  else if(press&PSP_CTRL_CROSS) m=KICK;
  else if(press&PSP_CTRL_SQUARE) m=LP;
  if((press&PSP_CTRL_LTRIGGER)&&a->meter>=100){ a->bp=360; a->meter=0; }
  /* attack from idle, or cancel a landed hit into a later move (combo) */
  if(m && (a->st==IDLE || (a->hit&&m>a->st) || (m==THROW&&a->st<=HP&&a->t<4))){
    a->st=m; a->t=0; a->hit=0; if(m==ULT) a->bp=0;
  }
  if(a->st==IDLE){
    a->dir=b->x>a->x?1:-1;
    if((held&PSP_CTRL_RTRIGGER)&&!air) a->guard=1;
    else if((held&PSP_CTRL_DOWN)&&!air) a->crouch=1;
    else {
      if(held&PSP_CTRL_LEFT) a->x-=2.4f;
      if(held&PSP_CTRL_RIGHT) a->x+=2.4f;
      if((held&PSP_CTRL_UP)&&!air) a->vy=-10;
    }
    return;
  }
  if(a->st==SPEC && a->id==0){ /* Kairo: Shockwave Breaker */
    if(a->t==mv[SPEC][0]){ a->wave=a->dir; a->px=a->x+a->dir*30; }
  } else {
    if(a->st==SPEC && a->t>=mv[SPEC][0] && a->t<=mv[SPEC][1]) a->x+=a->dir*5; /* Renji: flame rush */
    if(!a->hit && a->t>=mv[a->st][0] && a->t<=mv[a->st][1]){
      float d=(b->x-a->x)*a->dir;
      if(d>0 && d<mv[a->st][3] && fabsf(a->y-b->y)<60
         && !(a->st==THROW&&b->y<GROUND) && !(a->st==LP&&b->crouch&&!air))
        damage(a,b,mv[a->st][4],a->st==THROW,a->st>=THROW||b->y<GROUND);
    }
  }
  if(a->t>=mv[a->st][2]) a->st=IDLE;
}

static unsigned cpu(F *a,F *b){
  static int wait; static unsigned h;
  float d=fabsf(b->x-a->x); int r=rand()%10;
  unsigned to=b->x>a->x?PSP_CTRL_RIGHT:PSP_CTRL_LEFT;
  if(wait-->0) return h;
  wait=8+rand()%12;
  if(d>64) h=r<7?to:r<9?PSP_CTRL_CIRCLE:0;
  else h=r<3?PSP_CTRL_SQUARE:r<5?PSP_CTRL_CROSS:r<6?PSP_CTRL_TRIANGLE:r<8?PSP_CTRL_RTRIGGER:r<9?PSP_CTRL_CIRCLE:PSP_CTRL_LTRIGGER;
  return h;
}

/* ---------- fighters ---------- */
typedef struct { float x,y; } P;
static P pt(F *a,float lx,float up){
  P p;
  if(a->st==DOWN){ p.x=a->x-a->dir*(up-40)*.9f; p.y=a->y-10-lx*.3f; }
  else { p.x=a->x+a->dir*lx; p.y=a->y-up; }
  return p;
}
static void bone(P a,float r1,P b,float r2,unsigned c){
  limb(a.x,a.y,r1+1.5f,b.x,b.y,r2+1.5f,RGB(12,10,16));
  limb(a.x,a.y,r1,b.x,b.y,r2,c);
}
static float mix(float a,float b,float k){ return a+(b-a)*k; }

static void fighter(F *a){
  unsigned coat=a->id?RGB(140,22,40):RGB(44,44,54), pants=a->id?RGB(36,28,34):RGB(52,54,70);
  unsigned hair=a->id?RGB(75,18,24):RGB(22,18,22), trim=a->id?RGB(255,80,40):RGB(215,35,45);
  unsigned skin=RGB(226,170,130);
  float p=0,c=a->crouch?18:0,br=sinf(frame*.07f)*1.5f,step=0,air=a->y<GROUND?16:0;
  float hx=a->st==HURT?-9:0;
  int i,s=a->st,side;
  if(s>=LP&&s<=ULT){
    const int *m=mv[s];
    p=a->t<m[0]?(float)a->t/m[0]:a->t<=m[1]?1:1-(float)(a->t-m[1])/(m[2]-m[1]);
  }
  if(s==IDLE&&!a->guard) step=sinf(a->x*.12f)*9;
  P hip=pt(a,0,46-c), chest=pt(a,3+hx*.5f,73-c+br), head=pt(a,6+hx,94-c+br);
  limb(a->x-22,GROUND+2,4,a->x+22,GROUND+2,4,RGBA(0,0,0,90));
  if(a->bp||s==ULT) circle(a->x,a->y-55,54+br*4,a->id?RGBA(255,60,20,60):RGBA(60,160,255,60));
  for(side=0;side<2;side++){ /* 0 = far side, 1 = near side */
    float fx=side?17:-17, fy=4+air, hxp=side?23:9, hy=(side?77:72)-c+br;
    fx+=side?step:-step;
    if(side&&(s==KICK||s==ULT)){ fx=mix(fx,60,p); fy=mix(fy,62,p); }
    if(a->guard){ hxp=side?21:15; hy=89; }
    if((side&&s==LP)||s==THROW){ hxp=mix(hxp,48,p); hy=mix(hy,80,p); }
    if(!side&&(s==HP||s==SPEC||s==ULT)){ hxp=mix(hxp,58,p); hy=mix(hy,76,p); }
    P foot=pt(a,fx,fy), knee=pt(a,fx*.5f+8,(46-c+fy)*.5f);
    P hand=pt(a,hxp,hy), sh=pt(a,(side?6:0)+hx*.5f,78-c+br), el=pt(a,(hxp+3)*.5f,(78-c+hy)*.5f-8);
    bone(hip,8,knee,6,pants); bone(knee,6,foot,4,pants);
    bone(foot,4,pt(a,fx+9,fy-1),3,trim);
    if(side){
      bone(hip,9,chest,13,coat);
      limb(hip.x,hip.y,2,chest.x,chest.y,2,trim);
      bone(chest,5,head,5,skin); circle(head.x,head.y,11.5f,RGB(12,10,16)); circle(head.x,head.y,10,skin);
      if(a->id) bone(pt(a,hx,101-c),7,pt(a,hx-10,72-c),3,hair);
      for(i=0;i<5;i++) bone(pt(a,6+hx,99-c+br),5,pt(a,i*5-5+hx,108-c+br-(i&1)*3),1,hair);
      P eye=pt(a,11+hx,95-c+br);
      rect(eye.x-2,eye.y-1,4,2,a->id?RGB(240,30,30):RGB(90,50,30));
    }
    bone(sh,6,el,5,coat); bone(el,4.5f,hand,3.5f,skin); bone(hand,5,hand,5,trim);
    if(p>.9f&&(s==SPEC||s==ULT)&&!side) circle(hand.x,hand.y,s==ULT?30:15,a->id?RGBA(255,140,20,170):RGBA(80,200,255,170));
  }
  if(a->wave){
    for(i=0;i<3;i++) circle(a->px-a->wave*i*14,GROUND-20,20-i*5,RGBA(80,200,255,190-i*50));
  }
}

static void arena(void){
  int i,j;
  grad(0,210,RGB(20,10,45),RGB(190,70,80));
  circle(370,60,26,RGB(255,210,170));
  for(i=0;i<12;i++){
    int x=i*42,h=55+(i*37)%70;
    rect(x,210-h,36,h,RGB(28,20,44));
    for(j=0;j<h-12;j+=12){ rect(x+7,216-h+j,5,4,RGB(250,190,90)); rect(x+23,216-h+j,5,4,RGB(90,70,110)); }
  }
  grad(210,62,RGB(96,74,80),RGB(30,24,34));
}

static void hud(void){
  int i;
  for(i=0;i<2;i++){
    F *a=&f[i]; int x=i?266:14, w=a->hp*2;
    rect(x-2,12,204,14,RGB(230,230,240)); rect(x,14,200,10,RGB(70,10,20));
    rect(i?x:x+200-w,14,w,10,RGB(250,190,40));
    rect(x,29,100,5,RGB(30,30,50));
    rect(x,29,a->bp?a->bp*100/360:a->meter,5,a->bp||a->meter>=100?RGB(255,60,200):RGB(60,180,255));
    text(x,38,2,RGB(255,255,255),names[a->id]);
  }
}

int main(void){
  SceCtrlData pad; unsigned prev=0,cprev=0; int state=0,pick=0,timer=0,pause=0,i; char b[32];
  int th=sceKernelCreateThread("cb",cb_thread,0x11,0xFA0,0,0);
  if(th>=0) sceKernelStartThread(th,0,0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  sceGuInit(); sceGuStart(GU_DIRECT,list);
  sceGuDrawBuffer(GU_PSM_8888,(void*)0,512);
  sceGuDispBuffer(480,272,(void*)0x88000,512);
  sceGuOffset(2048-240,2048-136); sceGuViewport(2048,2048,480,272);
  sceGuScissor(0,0,480,272); sceGuEnable(GU_SCISSOR_TEST);
  sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
  sceGuShadeModel(GU_SMOOTH);
  sceGuFinish(); sceGuSync(0,0); sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);
  memset(f,0,sizeof f);

  for(;;){
    sceCtrlReadBufferPositive(&pad,1);
    unsigned held=pad.Buttons,press;
    if(pad.Lx<60) held|=PSP_CTRL_LEFT;
    if(pad.Lx>196) held|=PSP_CTRL_RIGHT;
    if(pad.Ly<60) held|=PSP_CTRL_UP;
    if(pad.Ly>196) held|=PSP_CTRL_DOWN;
    press=held&~prev; prev=held; frame++;

    /* 0 title, 1 fight, 2 round over, 3 match over */
    if(state==0){
      if(press&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT)) pick^=1;
      if(press&PSP_CTRL_START){ f[0].wins=f[1].wins=0; f[0].id=pick; f[1].id=!pick; state=2; timer=1; }
    } else if(state==1){
      if(press&PSP_CTRL_START) pause^=1;
      if(!pause){
        unsigned ch=cpu(&f[1],&f[0]),cp=ch&~cprev; cprev=ch;
        update(&f[0],&f[1],held,press); update(&f[1],&f[0],ch,cp);
        for(i=0;i<2;i++){ if(f[i].x<24) f[i].x=24; if(f[i].x>456) f[i].x=456; }
        float d=f[1].x-f[0].x;
        if(fabsf(d)<28 && fabsf(f[1].y-f[0].y)<50){ float k=d<0?-1:1; f[0].x-=k; f[1].x+=k; }
        if(--timer<=0 || !f[0].hp || !f[1].hp){
          if(f[0].hp>f[1].hp) f[0].wins++; else if(f[1].hp>f[0].hp) f[1].wins++;
          state=2; timer=150;
        }
      }
    } else if(state==2){
      if(--timer<=0){
        if(f[0].wins==2||f[1].wins==2) state=3;
        else {
          for(i=0;i<2;i++){
            int id=f[i].id,w=f[i].wins; memset(&f[i],0,sizeof(F));
            f[i].id=id; f[i].wins=w; f[i].hp=100; f[i].x=i?340:140; f[i].y=GROUND; f[i].dir=i?-1:1;
          }
          state=1; timer=99*60; pause=0;
        }
      }
    } else if(press&PSP_CTRL_START) state=0;

    sceGuStart(GU_DIRECT,list);
    arena();
    if(state==0){
      text(96,50,8,RGB(255,255,255),"BLOODLINE");
      text(140,100,5,RGB(255,60,70),"BREAKPOINT");
      text(180,160,3,RGB(255,220,120),names[pick]);
      text(144,200,2,RGB(255,255,255),"LEFT RIGHT TO PICK");
      text(196,220,2,RGB(255,255,255),"PRESS START");
    } else {
      if(f[0].st==ULT||f[1].st==ULT) rect(0,0,480,272,RGBA(0,0,0,130));
      fighter(&f[1]); fighter(&f[0]);
      if(spark){ spark--; for(i=0;i<8;i++){ float a=i*.785f; limb(sx,sy,2,sx+cosf(a)*(30-spark*2),sy+sinf(a)*(30-spark*2),.5f,RGB(255,240,150)); } }
      hud();
      sprintf(b,"%d",state==1?(timer+59)/60:0); text(228,12,3,RGB(255,255,255),b);
      for(i=0;i<2;i++){
        int x=i?266:14;
        sprintf(b,"WINS %d",f[i].wins); text(x+60,38,2,RGB(255,220,120),b);
        if(f[i].combo>1){ sprintf(b,"%d HITS",f[i].combo); text(i?380:20,70,3,RGB(255,200,60),b); }
      }
      if(pause) text(204,120,4,RGB(255,255,255),"PAUSE");
      if(state==3){
        sprintf(b,"%s WINS",names[f[f[1].wins>f[0].wins].id]);
        text(160,100,5,RGB(255,255,255),b); text(196,140,2,RGB(255,255,255),"PRESS START");
      }
    }
    sceGuFinish(); sceGuSync(0,0); sceDisplayWaitVblankStart(); sceGuSwapBuffers();
  }
}
