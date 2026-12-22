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
  {16,30,44,60,14},{4,8,36,42,16},{24,44,72,110,8}};
typedef struct {
  float x,y,vy,px; int id,hp,meter,bp,dir,st,t,stun,guard,crouch,hit,combo,ct,wins,wave,moving,dash,fwd,tap,tapdir,land,still,low,gt,flash,win,wasair; float j[11];
} F;
static F f[2];
typedef struct { const char *name,*ult; unsigned coat,pants,hair,trim,skin,eye; int style,sp,w,spd; } C;
static const C ro[12]={
{"KAIRO","ZERO LIMIT",RGB(44,44,54),RGB(52,54,70),RGB(25,20,25),RGB(225,35,45),RGB(226,170,130),RGB(120,70,40),0,0,100,26},
{"AYAME","MIDNIGHT EXECUTION",RGB(55,38,80),RGB(34,28,46),RGB(190,190,215),RGB(160,80,230),RGB(238,190,160),RGB(150,60,220),1,3,85,32},
{"DANTE","STORM BREAKER",RGB(40,90,200),RGB(40,44,56),RGB(30,20,16),RGB(90,225,200),RGB(130,85,60),RGB(70,40,20),5,2,120,24},
{"RENJI","CRIMSON CATACLYSM",RGB(140,22,40),RGB(36,28,34),RGB(85,18,24),RGB(255,90,40),RGB(226,170,130),RGB(240,30,30),1,1,100,27},
{"MIRA","CELESTIAL IMPACT",RGB(240,240,245),RGB(32,32,40),RGB(235,55,40),RGB(70,215,100),RGB(240,190,160),RGB(40,170,70),2,2,85,32},
{"BRUTUS","EARTHQUAKE TITAN",RGB(115,78,45),RGB(72,62,50),RGB(55,38,26),RGB(200,160,90),RGB(205,145,110),RGB(80,50,30),3,4,145,18},
{"ZERO","OVERLOAD PROTOCOL",RGB(26,30,42),RGB(24,26,36),RGB(40,120,255),RGB(40,230,255),RGB(232,185,160),RGB(0,220,255),0,3,100,28},
{"SORA","OCEANS WRATH",RGB(235,240,250),RGB(30,50,110),RGB(30,42,110),RGB(70,150,235),RGB(240,192,165),RGB(110,180,230),1,0,85,27},
{"ELIAS","FINAL BELL",RGB(30,95,58),RGB(42,42,52),RGB(105,68,36),RGB(35,35,35),RGB(224,168,128),RGB(50,150,70),6,1,115,24},
{"VESPER","THOUSAND FACES",RGB(48,40,46),RGB(44,36,30),RGB(155,65,195),RGB(245,195,50),RGB(236,184,150),RGB(230,180,30),4,3,82,30},
{"ORION","HEAVENS DRAGON",RGB(240,235,220),RGB(220,215,200),RGB(205,205,212),RGB(60,125,235),RGB(214,160,120),RGB(60,60,90),7,0,120,23},
{"MALREK","END OF EVERYTHING",RGB(44,22,36),RGB(24,16,24),RGB(18,12,18),RGB(215,20,55),RGB(210,170,160),RGB(255,20,40),1,4,135,22},
};
static int frame,spark,freeze,shake,cut,who,stage; static float sx,sy,wd=1;
static void damage(F *a,F *b,int d,int unblock,int knock){
  if(b->st==DOWN) return;
  if(b->st>=LP && b->st<=ULT && b->t<mv[b->st][0]) d=d*3/2; /* counter hit */
  if(a->bp) d=d*3/2;
  if(b->guard && !unblock){ if(b->gt<8){ d=0; b->flash=12; } else d/=5; b->x+=a->dir*7; }
  else {
    b->st=knock?DOWN:HURT; b->stun=knock?60:18; b->t=0; b->x+=a->dir*(knock?28:8);
    a->combo++; a->ct=45;
  }
  b->hp-=d; if(b->hp<=0){ b->hp=0; b->st=DOWN; b->stun=100000; }
  a->meter+=d*2; b->meter+=d;
  if(a->meter>100) a->meter=100;
  if(b->meter>100) b->meter=100;
  a->hit=1; spark=10; sx=b->x-a->dir*10; sy=b->y-72; freeze=d/2+2; shake=d>8?10:4;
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
  if(a->flash) a->flash--;
  if(a->land) a->land--;
  if(a->wasair&&a->y>=GROUND) a->land=8;
  a->wasair=a->y<GROUND; a->moving=0;
  if(!(held&PSP_CTRL_RTRIGGER)) a->gt=0;
  if(a->st!=IDLE) a->still=0;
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
    a->st=m; a->t=0; a->hit=0; a->low=(held&PSP_CTRL_DOWN)!=0; a->dash=0; a->still=0; if(m==ULT){ a->bp=0; cut=55; who=a->id; }
  }
  if(a->st==IDLE){
    int d=(held&PSP_CTRL_RIGHT)?1:(held&PSP_CTRL_LEFT)?-1:0;
    a->dir=b->x>a->x?1:-1;
    if(press&PSP_CTRL_SELECT) a->still=241;
    else if(held&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT|PSP_CTRL_UP|PSP_CTRL_DOWN|PSP_CTRL_RTRIGGER)) a->still=0;
    else a->still++;
    if(press&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT)){
      if(a->tap&&a->tapdir==d&&!air){ a->dash=12; a->fwd=d==a->dir; }
      a->tap=12; a->tapdir=d;
    }
    if(a->tap) a->tap--;
    if(a->dash){ a->dash--; if(!a->dash&&a->fwd&&d==a->tapdir) a->dash=1; }
    if((held&PSP_CTRL_RTRIGGER)&&!air){ a->guard=1; a->gt++; a->dash=0; }
    if((held&PSP_CTRL_DOWN)&&!air) a->crouch=1;
    if(!a->guard&&!a->crouch){
      float v=ro[a->id].spd*.1f*(a->dash?a->tapdir*2.4f:d);
      a->x+=v; a->moving=v!=0;
      if((held&PSP_CTRL_UP)&&!air) a->vy=-10;
    }
    return;
  }
  int sp=a->st==SPEC?ro[a->id].sp:-1, on=a->t>=mv[a->st][0]&&a->t<=mv[a->st][1];
  if(sp==0){ if(a->t==mv[SPEC][0]){ a->wave=a->dir; a->px=a->x+a->dir*30; } }
  else {
    if(sp==1&&on) a->x+=a->dir*6;
    if(sp==2){ if(a->t==mv[SPEC][0]) a->vy=-9; if(on) a->x+=a->dir*2.5f; }
    if(sp==3&&a->t==12){ a->x=b->x+a->dir*38; a->dir=-a->dir; }
    if(sp==4&&on) a->x+=a->dir*4;
    float d=(b->x-a->x)*a->dir;
    if(a->st==ULT&&on&&(a->t-24)%5==0) a->hit=0;
    if(!a->hit && on && d>0 && d<mv[a->st][3] && fabsf(a->y-b->y)<60
       && !(a->st==THROW&&b->y<GROUND) && !(a->st==LP&&b->crouch&&!air))
      damage(a,b,mv[a->st][4],a->st==THROW||sp==4,a->st==THROW||(a->st==ULT&&a->t>=40)||(a->st==KICK&&a->low)||sp==2||sp==4||b->y<GROUND);
  }
  if(a->t>=mv[a->st][2]) a->st=IDLE;
}

static unsigned cpu(F *a,F *b){
  static int wait; static unsigned h;
  float d=fabsf(b->x-a->x); int r=rand()%10;
  unsigned to=b->x>a->x?PSP_CTRL_RIGHT:PSP_CTRL_LEFT;
  if(wait-->0) return h;
  wait=(stage<8?14-stage:6)+rand()%10;
  if(d>64) h=r<7?to:r<9?PSP_CTRL_CIRCLE:0;
  else h=r<3?PSP_CTRL_SQUARE:r<5?PSP_CTRL_CROSS:r<6?PSP_CTRL_TRIANGLE:r<8?PSP_CTRL_RTRIGGER:r<9?PSP_CTRL_CIRCLE:PSP_CTRL_LTRIGGER;
  return h;
}

/* ---------- fighters ---------- */
typedef struct { float x,y; } P;
static float sq=1,lay=0;
static P pt(F *a,float lx,float up){
  P p; p.x=a->x+a->dir*lx*sq; p.y=a->y-up;
  p.x+=(a->x-a->dir*(up-40)*.9f-p.x)*lay; p.y+=(a->y-10-lx*.3f-p.y)*lay;
  return p;
}
static void bone(P a,float r1,P b,float r2,unsigned c){
  r1*=wd; r2*=wd;
  limb(a.x,a.y,r1+1.5f,b.x,b.y,r2+1.5f,RGB(12,10,16));
  limb(a.x,a.y,r1,b.x,b.y,r2,((c>>1)&0x7F7F7F)|0xFF000000);
  limb(a.x+1.5f,a.y-1,r1*.7f,b.x+1.5f,b.y-1,r2*.7f,c);
}
static void tri(float a,float b,float c,float d,float e,float g,unsigned col){
  V *v=sceGuGetMemory(3*sizeof(V));
  v[0]=(V){col,a,b,0}; v[1]=(V){col,c,d,0}; v[2]=(V){col,e,g,0};
  sceGuDrawArray(GU_TRIANGLES,FMT,3,0,v);
}
static void face(float x,float y,float k,int id,int d){ /* anime head */
  const C *q=&ro[id]; int i,st=q->style; unsigned h=q->hair,ink=RGB(12,10,16);
  if(st==1||st==7) limb(x-d*6*k,y-4*k,9*k,x-d*13*k,y+25*k,3*k,h);
  if(st==2) limb(x-d*8*k,y-8*k,6*k,x-d*25*k,y+12*k,2*k,h);
  if(st==4) circle(x-d*2*k,y+k,14*k,h);
  circle(x,y,11*k+1.5f,ink); circle(x,y,10.5f*k,q->skin);
  tri(x-8*k,y+6*k,x+10*k,y+5*k,x+d*3*k,y+14*k,q->skin);
  for(i=0;i<2;i++){
    float ex=x+d*(i?8:0)*k;
    rect(ex-2.5f*k,y-2*k,5*k,5*k,RGB(255,255,255));
    rect(ex-k+d*k,y-2*k,3*k,5*k,q->eye);
    rect(ex+d*k,y-k,k+1,k+1,RGB(255,255,255));
    limb(ex-3*k,y-(i?5:3.5f)*k,.7f*k,ex+3*k,y-(i?3.5f:5)*k,.7f*k,ink);
  }
  rect(x+d*4*k-2*k,y+8*k,4*k,k,ink);
  if(st==3||st==7) tri(x-9*k,y+6*k,x+11*k,y+6*k,x+d*2*k,y+21*k,h);
  if(st!=3){
    float up=st==0?24:st==5?19:16;
    limb(x-8*k,y-7*k,5*k,x+7*k,y-8*k,5*k,h);
    for(i=0;i<5;i++) tri(x+(i*5-13)*k,y-7*k,x+(i*5-3)*k,y-8*k,x+(i*5-10-d*4)*k,y-(up-(i&1)*4)*k,h);
    tri(x-d*k,y-11*k,x+d*11*k,y-9*k,x+d*10*k,y-1*k,h);
  }
}
/* stance: front hand, rear hand, foot width, bounce, speed, heavy style, victory, flowing */
typedef struct { int fx,fy,rx,ry,w; float amp,spd; int hv,win,flow; } A;
static const A an[12]={
 {24,78,10,72,18,3,.18f,0,0,0},{10,88,16,60,14,.8f,.05f,1,2,0},{22,82,8,80,18,2.5f,.15f,1,1,0},
 {28,72,4,66,22,1.5f,.1f,2,2,0},{22,70,8,76,16,4,.22f,1,4,0},{30,64,-8,60,28,1,.04f,0,1,0},
 {26,66,-4,56,16,.8f,.08f,2,0,0},{30,82,14,58,20,1,.05f,1,1,1},{20,86,12,84,16,3.5f,.24f,0,3,0},
 {16,64,-10,70,10,1.5f,.09f,1,4,0},{34,78,-6,56,26,1,.045f,3,1,1},{8,56,-8,56,14,.5f,.03f,3,2,0}};
#define TO(k,v) T[k]+=((v)-T[k])*e
static void fighter(F *a){
  const C *q=&ro[a->id]; const A *n=&an[a->id];
  unsigned coat=q->coat,pants=q->pants,trim=q->trim,skin=q->skin,glow=trim&0xFFFFFF;
  int i,k,side,s=a->st,air=a->y<GROUND,atk=s>=LP&&s<=ULT;
  float T[11],*J=a->j,e=0,b=sinf(frame*n->spd),w;
  wd=q->w/100.f; sq=1; lay=0;
  T[0]=44+b*n->amp*.6f; T[1]=3; T[2]=73+b*n->amp;
  T[3]=n->w; T[4]=4; T[5]=-n->w; T[6]=4;
  T[7]=n->fx; T[8]=n->fy+b*n->amp; T[9]=n->rx; T[10]=n->ry-b*n->amp;
  if(n->flow){ T[7]+=cosf(frame*.06f)*7; T[8]+=sinf(frame*.06f)*7; T[9]-=cosf(frame*.06f)*7; }
  if(a->still%300>240){
    if(n->win==4){ T[3]=46; T[4]=60; } else if(n->win==1) T[4]=24; else { T[9]=16; T[10]=106; }
  }
  if(a->moving){
    float r=a->dash?20:10; w=sinf(frame*(a->dash?.5f:.24f));
    T[3]+=w*r; T[5]-=w*r; if(w>0) T[4]+=w*r*.7f; else T[6]-=w*r*.7f;
    if(a->dash){ T[1]=a->fwd?15:-11; T[7]=a->fwd?4:20; T[9]=-12; }
  }
  if(air){ T[4]+=a->vy<0?22:10; T[6]+=a->vy<0?14:6; }
  if(a->crouch||a->land||(atk&&a->low)){ T[0]-=18; T[2]-=22; T[8]-=18; T[10]-=18; T[3]+=6; }
  if(a->guard){ T[1]=-3; T[7]=21; T[8]=a->crouch?66:92; T[9]=15; T[10]=a->crouch?56:82; }
  if(s==HURT){ T[1]=-11; T[2]-=4; T[7]=4; T[8]=58; T[9]=-18; T[10]=66; }
  if(atk){
    const int *m=mv[s]; float u=m[0]*.6f;
    if(a->t<u) e=-.35f*a->t/u;
    else if(a->t<m[0]) e=-.35f+1.35f*(a->t-u)/(m[0]-u);
    else e=a->t<=m[1]?1:1-(float)(a->t-m[1])/(m[2]-m[1]);
    if(s==LP){ TO(7,52); TO(8,80); TO(1,8); }
    else if(s==KICK){ TO(3,a->low?68:58); TO(4,a->low?6:58); TO(1,a->low?8:-8); }
    else if(s==HP){
      if(n->hv==0){ TO(9,56); TO(10,80); TO(1,15); }
      else if(n->hv==1){ TO(3,60); TO(4,86); TO(1,-12); if(a->t<m[0]) sq=cosf(6.283f*a->t/m[0]); }
      else if(n->hv==2){ TO(9,42); TO(10,112); TO(2,84); }
      else { TO(7,54); TO(8,74); TO(9,48); TO(10,64); TO(1,15); }
    }
    else if(s==THROW){ TO(7,46); TO(8,82); TO(9,42); TO(10,60); }
    else if(s==SPEC){
      if(q->sp==0){ TO(7,54); TO(8,72); TO(9,46); TO(10,64); TO(1,12); TO(3,34); }
      else if(q->sp==1){ TO(7,58); TO(8,74); TO(1,22); TO(5,-36); }
      else if(q->sp==2){ TO(7,26); TO(8,118); TO(3,26); TO(4,34); }
      else if(q->sp==3){ TO(3,62); TO(4,66); TO(1,-10); }
      else { TO(7,56); TO(8,86); TO(9,54); TO(10,52); TO(1,18); }
    } else {
      int ph=(a->t/5)%3;
      if(ph==0){ TO(7,58); TO(8,80); TO(1,14); }
      else if(ph==1){ TO(9,58); TO(10,64); TO(1,16); }
      else { TO(3,60); TO(4,82); TO(1,-10); }
    }
  }
  if(a->win){
    if(n->win==0){ T[9]=14; T[10]=110; }
    else if(n->win==1){ T[7]=-4; T[8]=68; T[9]=14; T[10]=66; T[3]=10; T[5]=-10; }
    else if(n->win==2){ T[7]=6; T[8]=46; T[9]=-6; T[10]=46; sq=-1; }
    else if(n->win==3){ T[7]=20; T[8]=114; T[9]=-14; T[10]=112; }
    else { T[3]=46; T[4]=54; T[7]=18; T[8]=106; }
  }
  w=J[0]<1?1:atk?.6f:.25f;
  for(i=0;i<11;i++) J[i]+=(T[i]-J[i])*w;
  if(s==DOWN) lay=a->t<8?a->t/8.f:a->stun<16?a->stun/16.f:1;
  P hip=pt(a,0,J[0]), chest=pt(a,J[1],J[2]), head=pt(a,J[1]+(s==HURT?-5:3),J[2]+21);
  limb(a->x-22,GROUND+2,4,a->x+22,GROUND+2,4,RGBA(0,0,0,90));
  if(a->bp||s==ULT) circle(a->x,a->y-55,54+b*4,glow|0x50000000);
  for(i=0;i<5;i++) circle(a->x+sinf(frame*.05f+i*1.7f)*26,a->y-(frame+i*23)%100,2.5f,glow|0x80000000);
  if(a->land) for(i=-1;i<2;i+=2) circle(a->x+i*(8-a->land)*6,GROUND,2+a->land*.6f,RGBA(200,180,160,130));
  if(a->dash) for(i=1;i<4;i++) limb(a->x-a->tapdir*i*14,a->y-20,9,a->x-a->tapdir*i*14,a->y-80,9,glow|((unsigned)(90-i*25)<<24));
  for(side=0;side<2;side++){
    float fx=J[side?3:5],fy=J[side?4:6],hx=J[side?7:9],hy=J[side?8:10],shy=J[2]+5;
    P foot=pt(a,fx,fy), knee=pt(a,fx*.5f+8,(J[0]+fy)*.5f), hand=pt(a,hx,hy);
    P sh=pt(a,(side?5:0)+J[1]*.7f,shy), el=pt(a,(hx+J[1])*.5f-4,(shy+hy)*.5f-8);
    bone(hip,8,knee,6,pants); bone(knee,6,foot,4,pants); bone(foot,4,pt(a,fx+9,fy-1),3,trim);
    if(side){
      bone(hip,9,chest,13,coat); limb(hip.x,hip.y,2,chest.x,chest.y,2,trim);
      bone(chest,5,head,5,skin); face(head.x,head.y,1.15f,a->id,sq<0?-a->dir:a->dir);
    }
    bone(sh,6,el,5,coat); bone(el,4.5f,hand,3.5f,skin); bone(hand,5,hand,5,trim);
    if(atk&&e>.8f) for(k=1;k<4;k++){
      unsigned t=glow|((unsigned)(170-k*45)<<24);
      if(hx>40) circle(hand.x-a->dir*k*11,hand.y,8-k*1.5f,t);
      if(fx>40) circle(foot.x-a->dir*k*11,foot.y,9-k*1.5f,t);
    }
    if(atk&&e>.8f&&(s==SPEC||s==ULT)&&hx>40) circle(hand.x,hand.y,s==ULT?24:15,glow|0xAA000000);
  }
  if(a->flash) circle(chest.x,chest.y,20+(12-a->flash)*4,RGBA(255,255,255,a->flash*14));
  if(a->wave) for(i=0;i<3;i++) circle(a->px-a->wave*i*14,GROUND-20,20-i*5,glow|((unsigned)(230-i*60)<<24));
  sq=1; lay=0;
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
    text(x,38,2,RGB(255,255,255),ro[a->id].name);
  }
}

static void reset(void){
  int i; for(i=0;i<2;i++){
    int id=f[i].id,w=f[i].wins; memset(&f[i],0,sizeof(F));
    f[i].id=id; f[i].wins=w; f[i].hp=100; f[i].meter=40; f[i].x=i?340:140; f[i].y=GROUND; f[i].dir=i?-1:1;
  }
  spark=cut=freeze=0;
}
static void begin(int pick){ f[0].id=pick; f[1].id=(pick+1+stage)%12; f[0].wins=f[1].wins=0; reset(); }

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

    static unsigned buf;
    unsigned white=RGB(255,255,255),gold=RGB(255,220,90);
    if(state==0){
      if(press&PSP_CTRL_LEFT) pick=(pick+11)%12;
      if(press&PSP_CTRL_RIGHT) pick=(pick+1)%12;
      if(press&(PSP_CTRL_UP|PSP_CTRL_DOWN)) pick=(pick+((press&PSP_CTRL_UP)?8:4))%12;
      if(press&(PSP_CTRL_START|PSP_CTRL_CROSS)){ stage=0; begin(pick); state=1; timer=99*60; buf=0; }
    } else if(state==1){
      if(press&PSP_CTRL_START) pause^=1;
      if(!pause){
        buf|=press;
        if(cut) cut--;
        else if(freeze) freeze--;
        else {
          unsigned h=cpu(&f[1],&f[0]),cp=h&~cprev; cprev=h;
          update(&f[0],&f[1],held,buf); update(&f[1],&f[0],h,cp); buf=0;
          for(i=0;i<2;i++){ if(f[i].x<24) f[i].x=24; if(f[i].x>456) f[i].x=456; }
          float d=f[1].x-f[0].x;
          if(fabsf(d)<28 && fabsf(f[1].y-f[0].y)<50){ float k=d<0?-1:1; f[0].x-=k; f[1].x+=k; }
          if(--timer<=0 || !f[0].hp || !f[1].hp){
            if(f[0].hp>f[1].hp) f[0].wins++; else if(f[1].hp>f[0].hp) f[1].wins++;
            for(i=0;i<2;i++){ f[i].y=GROUND; f[i].wave=0; }
            if(f[0].hp!=f[1].hp){
              F *v=&f[f[1].hp>f[0].hp]; v->win=1; v->st=IDLE;
              v->guard=v->crouch=v->dash=v->moving=v->still=v->land=0;
            }
            state=2; timer=150;
          }
        }
      }
    } else if(state==2){
      f[0].t++; f[1].t++;
      if(--timer<=0){
        if(f[0].wins==2||f[1].wins==2) state=3;
        else { reset(); state=1; timer=99*60; }
      }
    } else if(press&PSP_CTRL_START){
      if(f[0].wins==2 && ++stage==11) state=0;
      else { begin(pick); state=1; timer=99*60; }
    }
    if((press&PSP_CTRL_SELECT)&&(pause||state!=1)){ state=0; pause=0; }

    sceGuStart(GU_DIRECT,list);
    int off=0; if(shake) off=(shake--&1)?5:-5;
    sceGuOffset(2048-240+off,2048-136);
    arena();
    if(state==0){
      F v; memset(&v,0,sizeof v); v.id=pick; v.x=360; v.y=GROUND; v.dir=-1;
      rect(0,0,480,272,RGBA(0,0,0,150));
      text(168,8,4,white,"BLOODLINE");
      for(i=0;i<12;i++){
        int x=12+i%4*56,y=44+i/4*66;
        rect(x-3,y-3,54,64,i==pick?gold:RGB(60,50,80));
        rect(x,y,48,58,ro[i].coat); face(x+22,y+32,1.4f,i,1);
      }
      fighter(&v);
      text(320,60,4,gold,ro[pick].name);
      text(260,242,2,white,ro[pick].ult); text(300,258,2,gold,"PRESS START");
    } else {
      if(f[0].st==ULT||f[1].st==ULT) rect(0,0,480,272,RGBA(0,0,0,130));
      fighter(&f[1]); fighter(&f[0]);
      if(spark){ spark--; for(i=0;i<10;i++){ float a=i*.628f; limb(sx,sy,4,sx+cosf(a)*(48-spark*3),sy+sinf(a)*(48-spark*3),.5f,(i&1)?white:gold); } }
      hud();
      sprintf(b,"%d",state==1?(timer+59)/60:0); text(228,12,3,white,b);
      sprintf(b,"FIGHT %d",stage+1); text(212,256,2,white,b);
      for(i=0;i<2;i++){
        sprintf(b,"WINS %d",f[i].wins); text((i?266:14)+120,38,2,gold,b);
        if(f[i].combo>1){ sprintf(b,"%d HITS",f[i].combo); text(i?360:20,70,4,gold,b); }
      }
      if(cut){
        rect(0,70,480,140,RGBA(0,0,0,220));
        for(i=0;i<14;i++) rect((frame*37+i*91)%480,74+i*10,90,2,ro[who].trim);
        face(100,145,4.5f,who,1); text(200,130,3,white,ro[who].ult); text(200,160,4,gold,ro[who].name);
      }
      if(state==2) text(204,100,8,gold,"KO");
      if(pause) text(204,120,4,white,"PAUSE");
      if(state==3){
        int won=f[0].wins==2;
        sprintf(b,"%s WINS",ro[f[won?0:1].id].name); text(150,100,5,white,b);
        text(150,140,2,gold,won&&stage==10?"YOU ARE THE CHAMPION":won?"START FOR NEXT FIGHT":"START TO RETRY");
      }
    }
    sceGuFinish(); sceGuSync(0,0); sceDisplayWaitVblankStart(); sceGuSwapBuffers();
  }
}
