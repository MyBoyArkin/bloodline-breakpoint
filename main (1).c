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
  float x,y,vy,px; int id,hp,meter,bp,dir,st,t,stun,guard,crouch,hit,combo,ct,wins,wave,moving,dash,fwd,tap,tapdir,land,still,low,gt,flash,win,wasair; float j[11],ox;
} F;
static F f[2];
/* start, last active, total, reach, damage, hit every */
static const int spm[12][6]={{14,44,58,56,3,6},{18,26,40,60,15,0},{12,42,54,62,4,10},{18,26,44,64,17,0},{12,24,36,62,14,0},{22,22,48},
 {22,22,44},{20,20,46},{8,14,26,84,11,0},{26,32,44,60,15,0},{22,22,44},{24,32,52,66,19,0}};
static const int ulm[12][6]={{24,59,84,70,5,7},{24,54,76,480,6,10},{24,56,80,75,5,8},{24,66,92,70,4,7},{24,56,80,75,5,8},{24,60,90,60,36,0},
 {24,60,88,70,4,6},{50,50,90,480,34,0},{24,60,86,70,4,6},{24,54,76,480,6,10},{24,59,88,75,5,7},{60,60,100,480,40,0}};
static const int *md(const F *p){ return p->st==SPEC?spm[p->id]:p->st==ULT?ulm[p->id]:mv[p->st]; }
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
  if(b->st>=LP && b->st<=ULT && b->t<md(b)[0]) d=d*3/2; /* counter hit */
  if(a->bp) d=d*3/2;
  if(b->guard && !unblock){ if(b->gt<8){ d=0; b->flash=12; } else d/=5; b->x+=a->dir*7; }
  else if(b->st!=ULT){
    b->st=knock?DOWN:HURT; b->stun=knock?60:18; b->t=0; b->x+=a->dir*(knock?28:8);
    a->combo++; a->ct=45;
  }
  b->hp-=d; if(b->hp<=0){ b->hp=0; b->st=DOWN; b->stun=100000; }
  if(a->st!=ULT) a->meter+=d*2; b->meter+=d;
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
    int id=a->id; a->px+=a->wave*(id==6?7:id==10?6:4);
    if(fabsf(a->px-b->x)<24 && b->y>GROUND-(id==5?20:50) && b->st!=DOWN){ damage(a,b,id==5||id==10?15:13,0,id==5); a->wave=0; }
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
  else if((held&PSP_CTRL_LTRIGGER)&&(held&PSP_CTRL_CIRCLE)&&(press&(PSP_CTRL_LTRIGGER|PSP_CTRL_CIRCLE))&&a->meter>=100) m=ULT;
  else if(press&PSP_CTRL_CIRCLE) m=SPEC;
  else if(press&PSP_CTRL_TRIANGLE) m=HP;
  else if(press&PSP_CTRL_CROSS) m=KICK;
  else if(press&PSP_CTRL_SQUARE) m=LP;
  
  /* attack from idle, or cancel a landed hit into a later move (combo) */
  if(m && (a->st==IDLE || (a->hit&&m>a->st) || (m==THROW&&a->st<=HP&&a->t<4) || (m==ULT&&a->st==SPEC&&a->t<8))){
    a->st=m; a->t=0; a->hit=0; a->low=(held&PSP_CTRL_DOWN)!=0; a->dash=0; a->still=0; if(m==ULT){ a->meter=0; cut=55; who=a->id; }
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
  const int *mo=md(a); int t=a->t,id=a->id,on=t>=mo[0]&&t<=mo[1];
  int shot=a->st==SPEC&&(id==5||id==6||id==7||id==10);
  float d=(b->x-a->x)*a->dir;
  if(a->st==SPEC){
    if(id==0&&t>6&&t<mo[1]&&d>44) a->x+=a->dir*5;
    if(id==2&&on) a->x+=a->dir*2;
    if((id==3||id==11)&&t>mo[0]-8&&t<=mo[1]&&d>40) a->x+=a->dir*4;
    if(id==4&&on&&d>40) a->x+=a->dir*8;
    if((id==1&&t==14)||(id==9&&t==22)){ a->ox=a->x; a->x=b->x+a->dir*38; a->dir=-a->dir; }
    if(shot&&t==mo[0]){ a->wave=a->dir; a->px=a->x+a->dir*30; if(id==5) shake=14; }
  }
  if(a->st==ULT){
    if((id==0||id==3||id==5||id==6||id==8||id==10)&&t>mo[0]-12&&t<mo[1]&&d>44&&!(id==5&&a->hit)) a->x+=a->dir*7;
    if((id==2||id==4)&&t>=mo[0]-6){ if(t<mo[1]-4){ a->y=GROUND-60; a->vy=0; if(d>40) a->x+=a->dir*5; } else if(t==mo[1]-4) a->vy=10; }
    if(id==1&&t==mo[1]-6){ a->x=b->x-a->dir*20; a->y=GROUND-90; a->vy=6; }
    if(id==9&&t==mo[1]-6){ a->x=b->x+a->dir*38; a->dir=-a->dir; }
  }
  d=(b->x-a->x)*a->dir;
  if(a->st==ULT&&id==5){ /* grab, lift, slam */
    if(t==mo[0]&&d>0&&d<mo[3]&&b->y>=GROUND&&b->st!=DOWN) a->hit=1;
    if(a->hit&&t>mo[0]&&t<mo[1]){ b->st=HURT; b->stun=10; b->x=a->x+a->dir*6; b->y=GROUND-(t-mo[0]<18?(t-mo[0])*5:90); b->vy=0; }
    if(a->hit&&t==mo[1]){ b->y=GROUND; damage(a,b,mo[4],1,1); shake=30; }
  } else if(!shot){
    int multi=mo[5]&&on&&(t-mo[0])%mo[5]==0, last=mo[5]&&t+mo[5]>mo[1];
    int far=a->st==ULT&&(id==1||id==7||id==9||id==11);
    if(multi) a->hit=0;
    if(!a->hit && on && (!mo[5]||multi) && (far||(d>0&&d<mo[3]&&(a->st==ULT||fabsf(a->y-b->y)<60)))
       && !(a->st==THROW&&b->y<GROUND) && !(a->st==LP&&b->crouch&&!air)){
      int knock=mo[5]?last:a->st==THROW||a->st==ULT||(a->st==SPEC&&(id==3||id==11))||(a->st==KICK&&a->low)||b->y<GROUND;
      damage(a,b,last?mo[4]*2:mo[4],a->st==THROW,knock);
      if(a->st==SPEC&&id==8) b->x+=a->dir*30;
    }
  }
  if(a->t>=md(a)[2]) a->st=IDLE;
}

static int lvl=12;
static unsigned cpu(F *a,F *b){
  static int wait[2]; static unsigned h[2]; int n=a==&f[1];
  float d=fabsf(b->x-a->x); int r=rand()%10;
  unsigned to=b->x>a->x?PSP_CTRL_RIGHT:PSP_CTRL_LEFT;
  if(wait[n]-->0) return h[n];
  wait[n]=lvl+rand()%10;
  if(d>64) h[n]=r<7?to:r<9?PSP_CTRL_CIRCLE:0;
  else h[n]=r<3?PSP_CTRL_SQUARE:r<5?PSP_CTRL_CROSS:r<6?PSP_CTRL_TRIANGLE:r<8?PSP_CTRL_RTRIGGER:r<9?PSP_CTRL_CIRCLE:PSP_CTRL_CROSS;
  if(a->meter>=100&&d<150&&r<7) h[n]=PSP_CTRL_CIRCLE|PSP_CTRL_LTRIGGER;
  return h[n];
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
    const int *m=md(a); float u=m[0]*.6f;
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
      int t=a->t,h=(t/3)&1;
      switch(a->id){
        case 0: TO(7,h?60:28); TO(9,h?28:60); TO(8,78); TO(10,74); TO(1,18); TO(2,68); break;
        case 1: if(t<14){ TO(0,26); TO(2,50); } else { TO(3,62); TO(4,66); if(t<18) sq=-1; } break;
        case 2: sq=cosf(t*.63f); TO(3,60); TO(4,t>38?94:58); TO(1,-8); break;
        case 3: TO(9,64); TO(10,76); TO(1,18); TO(3,34); break;
        case 4: TO(3,66); TO(4,62); TO(1,-12); TO(8,64); break;
        case 5: if(t<20){ TO(10,118); TO(3,30); TO(4,22); } else { TO(9,38); TO(10,12); TO(2,50); TO(0,28); TO(1,20); } break;
        case 6: TO(7,58); TO(8,76); TO(1,6); break;
        case 7: if(t<14){ T[7]+=cosf(t*.45f)*18; T[8]+=sinf(t*.45f)*18; } else { TO(7,54); TO(8,70); TO(9,48); TO(10,66); TO(1,12); } break;
        case 8: TO(7,68); TO(8,82); TO(3,30); TO(1,12); break;
        case 9: TO(7,44); TO(8,92); TO(1,-10); if(t>22){ TO(3,60); TO(4,56); } break;
        case 10: TO(7,58); TO(8,76); TO(9,-10); TO(10,70); TO(1,12); break;
        default: TO(9,62); TO(10,78); TO(1,16); TO(3,36); break;
      }
    } else {
      int t=a->t,ph=(t/5)%3,id=a->id;
      if(id==11){ if(t<54){ TO(9,22); TO(10,120); } else { TO(9,54); TO(10,78); } }
      else if(id==7){ T[7]+=cosf(t*.3f)*20; T[8]+=sinf(t*.3f)*20; T[9]-=cosf(t*.3f)*20; TO(1,6); }
      else if(id==5){ if(!a->hit){ TO(7,56); TO(8,82); TO(9,52); TO(10,62); } else if(t<52){ TO(7,14); TO(8,116); TO(9,2); TO(10,116); } else { TO(7,36); TO(8,18); TO(9,30); TO(10,18); TO(0,28); TO(2,48); } }
      else if(id==2||id==4){ TO(3,62); TO(4,40+ph*22); TO(1,-10); if(id==2) sq=cosf(t*.7f); }
      else if(ph==0){ TO(7,58); TO(8,80); TO(1,14); }
      else if(ph==1){ TO(9,62); TO(10,68); TO(1,20); }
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
  sq=1; lay=0;
}

static void ring(float x,float y,float rx,float ry,unsigned c){
  int i,k; for(k=0;k<3;k++){
    V *v=sceGuGetMemory(21*sizeof(V));
    for(i=0;i<21;i++){ float g=i*.314159f; v[i]=(V){c,x+cosf(g)*(rx+k),y+sinf(g)*(ry+k),0}; }
    sceGuDrawArray(GU_LINE_STRIP,FMT,21,0,v);
  }
}
static void dragon(float x,float y,int d,float k){
  int i; unsigned g=RGBA(255,200,50,200);
  for(i=13;i>0;i--) circle(x-d*i*9*k,y+sinf(frame*.2f+i*.7f)*10*k,(12-i*.7f)*k,g);
  circle(x,y,14*k,g); tri(x,y-10*k,x-d*22*k,y-28*k,x-d*9*k,y-6*k,g);
  tri(x+d*6*k,y,x+d*26*k,y+2*k,x+d*4*k,y+12*k,g); rect(x+d*4*k,y-6*k,4,4,RGB(200,20,20));
}
static void ghost(float x,float y,unsigned c){
  limb(x-10,y,4,x,y-42,7,c); limb(x+12,y,4,x,y-42,7,c); limb(x,y-42,10,x,y-72,12,c); limb(x,y-70,5,x+16,y-60,4,c); circle(x,y-90,11,c);
}
static void fx(F *a,F *b){
  int i,t=a->t,id=a->id,d=a->dir; unsigned g=ro[id].trim&0xFFFFFF,white=RGB(255,255,255);
  float x=a->x,y=a->y-70,bx=b->x,by=b->y-60;
  if(a->wave){
    float px=a->px; int w=a->wave;
    if(id==5) for(i=0;i<6;i++) tri(px-w*i*16-9,GROUND+2,px-w*i*16,GROUND-36+i*5,px-w*i*16+9,GROUND+2,RGB(150,110,70));
    else if(id==6){ circle(px,GROUND-64,15,g|0xB0000000); circle(px,GROUND-64,7,white);
      for(i=0;i<5;i++) limb(px,GROUND-64,1,px+cosf(i*1.3f+frame)*26,GROUND-64+sinf(i*1.3f+frame)*26,1,g|0xFF000000); }
    else if(id==7) for(i=0;i<6;i++) circle(px-w*i*11,GROUND-18-(i<3?(2-i)*14:0),22-i*2,g|((unsigned)(210-i*25)<<24));
    else dragon(px,GROUND-64,w,.8f);
  }
  if(a->st!=SPEC&&a->st!=ULT) return;
  const int *m=md(a); int k=t-m[0];
  if(a->st==SPEC){
    int hit=a->hit&&k>=0&&k<12;
    switch(id){
      case 0: if(t<m[1]) for(i=1;i<5;i++) limb(x-d*i*14,y+i*9-20,3,x-d*(i*14+18),y+i*9-20,1,g|0xA0000000);
        if(t>=44&&t<56) ring(x+d*52,y,(t-44)*5,(t-44)*5,RGB(255,90,90)); break;
      case 1: if(t>8&&t<30){ float ox=t<14?x:a->ox; ring(ox,GROUND,30,6,RGB(150,60,220)); for(i=0;i<9;i++) circle(ox+sinf(i*2.3f+t*.3f)*18,GROUND-8-i*10,11-i*.7f,RGBA(70,20,110,180)); } break;
      case 2: for(i=0;i<3;i++) ring(x,GROUND-16-i*24,28+(t*3+i*9)%22,7,RGBA(170,255,230,200)); break;
      case 3: if(t>6&&t<34) for(i=0;i<8;i++) circle(x+d*(46-i*5),y-(t*2+i*7)%18,9-i*.7f,RGBA(255,50+i*22,20,210));
        if(hit) circle(bx,by,12+k*5,RGBA(255,110,20,160)); break;
      case 4: if(k>=-4&&k<16) for(i=0;i<9;i++) circle(x+d*(52-i*13),a->y-58,10-i,RGBA(255,230,90,220));
        if(hit) ring(bx,by,k*6,k*6,RGB(255,240,150)); break;
      case 5: if(k>=0&&k<20) for(i=-4;i<5;i++){ limb(x+d*36,GROUND,2,x+d*36+i*k*3,GROUND+10+(i&1)*9,1,RGB(35,20,12)); rect(x+d*36+i*k*4,GROUND-k*4+k*k/5-(i&1)*8,6,6,RGB(160,120,80)); } break;
      case 8: for(i=0;i<3;i++) if(k>i*3) ring(x+d*(46+(k-i*3)*5),y-10,5+(k-i*3),12+(k-i*3)*2,RGBA(190,255,190,200)); break;
      case 9: if(t<28) for(i=-1;i<2;i+=2) ghost(x+i*(20+t),a->y,RGBA(170,70,220,110)); break;
      case 11: if(t>6&&t<40){ circle(x+d*46,y,10+t%5,RGBA(20,0,30,230)); ring(x+d*46,y,18-t%5,18-t%5,RGB(230,20,60)); }
        if(hit){ circle(bx,by,k*6,RGBA(30,0,40,200)); ring(bx,by,k*8,k*8,RGB(230,20,60)); } break;
    }
    return;
  }
  switch(id){ /* ultimates */
    case 1: if(k>=-10&&t<m[1]-6) for(i=0;i<4;i++) ghost(bx+(i<2?-1:1)*(36+(i&1)*34),GROUND-((t+i*5)%10<5?22:0),RGBA(90,30,150,170)); break;
    case 2: if(t<m[1]+4) for(i=0;i<8;i++) ring(x+sinf(frame*.3f+i)*6,a->y+10-i*18,14+i*8,6,RGBA(180,255,235,210)); break;
    case 3: for(i=0;i<14;i++) circle(x+sinf(i*1.7f+frame*.2f)*30,a->y-(frame*4+i*13)%120,7,RGBA(255,40+i*9,10,170)); break;
    case 4: for(i=0;i<10;i++) limb(x,y,2,x+cosf(i*.628f+frame*.05f)*70,y+sinf(i*.628f+frame*.05f)*70,1,RGBA(255,230,120,150)); break;
    case 6: for(i=0;i<8;i++){ float px=x+sinf(i*9.1f+frame)*36,py=y+cosf(i*5.3f+frame*1.3f)*50; limb(x,y,1,px,py,1,g|0xFF000000); limb(px,py,1,px+9,py-14,1,white); } break;
    case 7: { float u=t<m[0]?(float)t/m[0]:1,wx=x-d*80+(bx-x+d*80)*u*u; int h=t<m[0]?t*3:150-(t-m[0])*6;
      if(h>0) for(i=0;i<9;i++) circle(wx+d*(i*i)*.8f,GROUND-i*h/9,44-i*3,g|0xA0000000); } break;
    case 9: if(t<m[1]-6) for(i=0;i<8;i++) ghost(bx+cosf(i*.785f+t*.08f)*85,GROUND+sinf(i*.785f+t*.08f)*14,RGBA(180,80,230,120)); break;
    case 10: if(t<m[1]) dragon(x+d*20,a->y-135,d,1.5f); else if(t<m[1]+20) dragon(x+d*(k-m[1]+m[0])*14,a->y-80,d,1.7f); break;
    case 11: if(t>8&&t<m[0]){ float u=t<50?0:(t-50)/10.f,px=x+(bx-x)*u,py=a->y-160+(by-a->y+160)*u,r=t<44?t:44;
      circle(px,py,r+6,RGBA(230,20,60,120)); circle(px,py,r,RGBA(15,0,25,245)); } break;
  }
  k=t-m[1];
  if(k>=0&&k<22){ /* ending blast */
    unsigned al=220-k*10;
    if(id==3||id==6||id==11) rect(0,0,480,272,g|((al/2)<<24));
    if(id==5) for(i=0;i<12;i++) limb(x,GROUND,3,x+(i-6)*k*9,GROUND+12+(i&1)*14,1,RGB(30,18,10));
    else if(id==2) ring(bx,GROUND-20,k*20,k*4,RGB(190,255,235));
    else if(id==8) for(i=0;i<4;i++) ring(bx,by,k*9+i*18,k*9+i*18,RGBA(200,255,200,al));
    else circle(bx,by,12+k*8,g|(al<<24));
    ring(bx,by,k*14,k*14,RGBA(255,255,255,al));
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
    text(x,38,2,RGB(255,255,255),ro[a->id].name);
  }
}

typedef struct { int magic,diff,rounds,timer,shake,combo,story[12],ends,surv,score; } Save;
static Save sv;
#define DIR "ms0:/PSP/SAVEDATA/BLOODLINE"
static void save(void){
  sceIoMkdir("ms0:/PSP/SAVEDATA",0777); sceIoMkdir(DIR,0777);
  int d=sceIoOpen(DIR "/save.bin",PSP_O_WRONLY|PSP_O_CREAT|PSP_O_TRUNC,0777);
  if(d>=0){ sceIoWrite(d,&sv,sizeof sv); sceIoClose(d); }
}
static void load(void){
  int d=sceIoOpen(DIR "/save.bin",PSP_O_RDONLY,0777),ok=0,i;
  if(d>=0){ ok=sceIoRead(d,&sv,sizeof sv)==(int)sizeof sv && sv.magic==0x424C4431; sceIoClose(d); }
  if(ok) ok=(unsigned)sv.diff<3&&(unsigned)sv.rounds<3&&(unsigned)sv.timer<4;
  for(i=0;ok&&i<12;i++) ok=(unsigned)sv.story[i]<=5;
  if(!ok){ memset(&sv,0,sizeof sv); sv.magic=0x424C4431; sv.diff=sv.rounds=1; sv.timer=2; sv.shake=sv.combo=1; }
}
static const char *items[7]={"STORY","VERSUS","ARCADE","SURVIVAL","TRAINING","SETTINGS","CREDITS"};
static const char *power[12]={"KINETIC","SHADOW","WIND","CRIMSON FIRE","LIGHT","EARTH","ELECTRIC","WATER","SOUNDWAVE","ILLUSION","DRAGON","DARK ENERGY"};
static const char *motive[12]={"I FIGHT TO PROTECT MY STREET","THE SHADOWS REMEMBER SOMETHING","MY GYM NEEDS THE PRIZE",
 "I WILL PROVE I AM THE STRONGEST","A WORLD TOURNAMENT SOUNDS FUN","I OWE A DEBT OF HONOR","MERIDIAN BUILT THIS SUIT",
 "THE WATER FEELS TROUBLED","MY FRIEND WENT MISSING HERE","SECRETS SELL FOR A LOT","I SEALED THE ABYSS ONCE BEFORE","THE ABYSS BELONGS TO ME"};
static const char *ending[12]={"KAIRO GOES HOME A PROTECTOR","AYAME UNCOVERS HER PAST","DANTE REOPENS HIS GYM",
 "RENJI LEARNS PRIDE HAS A PRICE","MIRA BECOMES THE SKY CHAMPION","BRUTUS PAYS HIS DEBT","ZERO DELETES THE MERIDIAN FILES",
 "SORA RESTORES THE BALANCE","ELIAS BRINGS HIS FRIEND HOME","VESPER VANISHES WITH THE TRUTH","ORION PASSES ON THE DRAGON","MALREK CLAIMS THE FRACTURE"};
static const char *title[5]={"THE INVITATION","THE RIVAL","THE MERIDIAN","THE FRACTURE","THE ABYSS"};
static const char *mine[5]={"","SO IT IS YOU AGAIN","WHAT IS MERIDIAN HIDING","THE FRACTURE IS GROWING","IT ENDS HERE"};
static const char *theirs[5]={"ONLY THE STRONG GET ANSWERS","SHOW ME HOW FAR YOU CAME","YOU ASK TOO MANY QUESTIONS","ONE OF US STOPS HERE","NOTHING CAN STOP THE ABYSS"};
static const char *credits[]={"BLOODLINE BREAKPOINT","","ORIGINAL CONCEPT","MYBOYARKIN","","PROGRAMMING AND ANIMATION","CLAUDE AI","",
 "CHARACTERS AND STORY","MYBOYARKIN AND CLAUDE","","BUILT WITH PSPSDK","","THANK YOU FOR PLAYING"};
static int state,mode,pick,other,step,chap,timer,demo,row,dmg,score,cstart;

static void reset(void){
  int i; for(i=0;i<2;i++){
    int id=f[i].id,w=f[i].wins; memset(&f[i],0,sizeof(F));
    f[i].id=id; f[i].wins=w; f[i].hp=100; f[i].meter=40; f[i].x=i?340:140; f[i].y=GROUND; f[i].dir=i?-1:1;
  }
  spark=cut=freeze=shake=dmg=0;
}
static int boss(int p){ return p==11?10:11; }
static int ladder(int p,int n){ int k; for(k=1;k<12;k++){ int c=(p+k)%12; if(c!=boss(p)&&n--==0) return c; } return boss(p); }
static int storyfoe(void){
  static const int rv[12]={3,9,5,0,6,2,4,9,0,7,11,10};
  return chap==0?(pick+2)%12:chap==1?rv[pick]:chap==2?(pick+5)%12:chap==3?(pick+7)%12:boss(pick);
}
static int need(void){ return mode==3?1:sv.rounds+1; }
static void clock_(void){ static const int t[4]={30,60,90,0}; timer=(mode==4||!t[sv.timer])?-1:t[sv.timer]*60; }
static void fight(void){
  static const int base[3]={18,11,5};
  f[0].id=pick; f[1].id=mode==0?storyfoe():(mode==2||mode==3)?ladder(pick,stage%11):other;
  f[0].wins=f[1].wins=0; reset(); clock_();
  lvl=base[sv.diff]-(mode==0?chap:(mode==2||mode==3)?stage/2:0); if(lvl<2) lvl=2;
  state=3;
}
static void mid(int y,int k,unsigned c,const char *t){ text(240-(int)strlen(t)*2*k,y,k,c,t); }

static const char *spn[12]={"REDLINE RUSH","PHANTOM STEP","CYCLONE BREAK","FLAME FIST","FLASH KICK","GROUND CRUSHER","PLASMA SHOT","TIDAL PALM","SONIC JAB","MIRAGE STRIKE","DRAGON PALM","VOID BREAKER"};

int main(void){
  SceCtrlData pad; unsigned prev=0,cprev[2]={0,0},buf=0; int pause=0,wait=0,i; char b[48];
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

  load();
  for(;;){
    sceCtrlReadBufferPositive(&pad,1);
    unsigned held=pad.Buttons,press;
    if(pad.Lx<60) held|=PSP_CTRL_LEFT;
    if(pad.Lx>196) held|=PSP_CTRL_RIGHT;
    if(pad.Ly<60) held|=PSP_CTRL_UP;
    if(pad.Ly>196) held|=PSP_CTRL_DOWN;
    press=held&~prev; prev=held; frame++;

    unsigned white=RGB(255,255,255),gold=RGB(255,220,90),grey=RGB(160,150,180);
    int ok=(press&(PSP_CTRL_CROSS|PSP_CTRL_START))!=0,back=(press&PSP_CTRL_CIRCLE)!=0;
    int up=(press&PSP_CTRL_UP)!=0,down=(press&PSP_CTRL_DOWN)!=0,lr=(press&PSP_CTRL_RIGHT)?1:(press&PSP_CTRL_LEFT)?-1:0;
    if(state==0){
      row=(row+down+6*up)%7;
      if(ok){
        mode=row; step=demo=stage=score=0;
        if(row<5) state=1; else if(row==5){ state=6; row=0; } else { state=7; cstart=frame; }
      }
    } else if(state==1){
      int *p=step?&other:&pick;
      *p=(*p+lr+12+4*down+8*up)%12;
      if(back){ if(step) step=0; else { state=0; row=mode; } }
      else if(ok||(step&&(press&PSP_CTRL_TRIANGLE))){
        if((mode==1||mode==4)&&!step){ step=1; other=(pick+1)%12; }
        else {
          demo=!ok&&mode==1; buf=0;
          if(mode==0){ chap=sv.story[pick]%5; state=2; } else fight();
        }
      }
    } else if(state==2){
      if(back||(chap==5&&ok)){ state=0; row=0; }
      else if(ok){ fight(); buf=0; }
    } else if(state==3){
      if(press&PSP_CTRL_START) pause^=1;
      if(pause&&(press&PSP_CTRL_SELECT)){ pause=0; state=0; row=mode; }
      else if(!pause){
        buf|=press;
        if(cut) cut--;
        else if(freeze) freeze--;
        else {
          unsigned h0=held,p0=buf,h1=0,p1=0;
          if(demo){ h0=cpu(&f[0],&f[1]); p0=h0&~cprev[0]; cprev[0]=h0; }
          if(mode!=4){ h1=cpu(&f[1],&f[0]); p1=h1&~cprev[1]; cprev[1]=h1; }
          else { f[0].hp=f[1].hp=100; f[0].meter=100; }
          update(&f[0],&f[1],h0,p0); update(&f[1],&f[0],h1,p1); buf=0;
          if(mode==4&&f[1].hp<100) dmg=100-f[1].hp;
          for(i=0;i<2;i++){ if(f[i].x<24) f[i].x=24; if(f[i].x>456) f[i].x=456; }
          float d=f[1].x-f[0].x;
          if(fabsf(d)<28 && fabsf(f[1].y-f[0].y)<50){ float k=d<0?-1:1; f[0].x-=k; f[1].x+=k; }
          if(timer>0) timer--;
          if(mode!=4&&(!timer||!f[0].hp||!f[1].hp)){
            for(i=0;i<2;i++){ f[i].y=GROUND; f[i].wave=0; }
            if(f[0].hp!=f[1].hp){
              F *v=&f[f[1].hp>f[0].hp]; v->wins++; v->win=1; v->st=IDLE;
              v->guard=v->crouch=v->dash=v->moving=v->still=v->land=0;
            }
            state=4; wait=150;
          }
        }
      }
    } else if(state==4){
      f[0].t++; f[1].t++;
      if(--wait<=0){
        int won=f[0].wins>=need();
        if(won||f[1].wins>=need()){
          state=5; wait=30;
          if(won&&mode==0){ sv.story[pick]=chap+1; if(chap==4) sv.ends|=1<<pick; }
          if(won&&mode==2){ score+=500+f[0].hp*10; if(score>sv.score) sv.score=score; if(stage==10) sv.ends|=1<<pick; }
          if(won&&mode==3&&stage+1>sv.surv) sv.surv=stage+1;
          save();
        } else { reset(); clock_(); state=3; }
      }
    } else if(state==5){
      int won=f[0].wins>=need();
      if(wait>0) wait--;
      else if(back){ state=0; row=mode; }
      else if(ok){
        buf=0;
        if(mode==0){ if(won) chap++; state=2; }
        else if(mode==2){ if(won&&++stage==11){ state=0; row=2; } else fight(); }
        else if(mode==3){ if(won){ int hp=f[0].hp+30; stage++; fight(); f[0].hp=hp>100?100:hp; } else { state=0; row=3; } }
        else fight();
      }
    } else if(state==6){
      row=(row+down+4*up)%5;
      if(lr){
        if(row==0) sv.diff=(sv.diff+lr+3)%3;
        else if(row==1) sv.rounds=(sv.rounds+lr+3)%3;
        else if(row==2) sv.timer=(sv.timer+lr+4)%4;
        else if(row==3) sv.shake^=1; else sv.combo^=1;
      }
      if(back){ save(); state=0; row=5; }
    } else if(back||ok){ state=0; row=6; }

    sceGuStart(GU_DIRECT,list);
    int off=0; if(shake){ int v=shake--&1; if(sv.shake) off=v?5:-5; }
    sceGuOffset(2048-240+off,2048-136);
    arena();
    if(state<3||state>5){
      rect(0,0,480,272,RGBA(0,0,0,160));
      for(i=0;i<30;i++) rect((i*97+frame/2)%480,272-(frame+i*41)%272,2,2,RGBA(255,90,120,150));
    }
    if(state==0){
      static F v; v.id=(frame/300)%12; v.x=370; v.y=GROUND; v.dir=-1; v.still=frame%300;
      fighter(&v);
      text(24,16,6,white,"BLOODLINE"); text(24,54,4,RGB(255,60,70),"BREAKPOINT");
      for(i=0;i<7;i++){
        if(i==row) rect(16,89+i*24,190,21,RGBA(255,60,90,120));
        text(28,92+i*24,3,i==row?gold:white,items[i]);
      }
      text(310,256,2,grey,ro[v.id].name);
    } else if(state==1){
      static F v; int sel=step?other:pick; v.id=sel; v.x=360; v.y=GROUND; v.dir=-1;
      text(12,12,3,white,step?"PICK OPPONENT":"PICK YOUR FIGHTER");
      for(i=0;i<12;i++){
        int x=12+i%4*56,y=44+i/4*66;
        rect(x-3,y-3,54,64,i==sel?gold:RGB(60,50,80));
        rect(x,y,48,58,ro[i].coat); face(x+22,y+32,1.4f,i,1);
      }
      fighter(&v);
      text(270,40,4,gold,ro[sel].name); text(270,66,2,white,power[sel]); text(260,232,2,gold,spn[sel]); text(260,244,2,white,ro[sel].ult);
      text(12,250,2,grey,step&&mode==1?"X FIGHT  TRIANGLE CPU VS CPU":"X OK  O BACK");
    } else if(state==2){
      if(chap==5){
        face(240,90,4,pick,1); mid(150,2,white,ending[pick]); mid(190,4,gold,"THE END");
      } else {
        sprintf(b,"CHAPTER %d",chap+1); mid(14,3,grey,b); mid(36,4,gold,title[chap]);
        face(60,110,3,pick,1); text(110,100,2,gold,ro[pick].name); text(110,118,2,white,chap?mine[chap]:motive[pick]);
        face(420,190,3,storyfoe(),-1); text(150,176,2,gold,ro[storyfoe()].name); text(150,194,2,white,theirs[chap]);
      }
      mid(250,2,grey,chap==5?"PRESS X":"X FIGHT  O MENU");
    } else if(state==6){
      static const char *lab[5]={"DIFFICULTY","ROUNDS","TIMER","CAMERA SHAKE","COMBO COUNTER"};
      static const char *df[3]={"EASY","NORMAL","HARD"},*rd[3]={"BEST OF 1","BEST OF 3","BEST OF 5"},*tm[4]={"30","60","90","OFF"};
      const char *val[5]={df[sv.diff],rd[sv.rounds],tm[sv.timer],sv.shake?"ON":"OFF",sv.combo?"ON":"OFF"};
      mid(20,4,white,"SETTINGS");
      for(i=0;i<5;i++){ text(60,70+i*30,3,i==row?gold:white,lab[i]); text(310,70+i*30,3,i==row?gold:grey,val[i]); }
      sprintf(b,"BEST SCORE %d  SURVIVAL %d",sv.score,sv.surv); mid(232,2,grey,b);
      mid(252,2,grey,"LEFT RIGHT CHANGE  O SAVE");
    } else if(state==7){
      int top=270-(frame-cstart)/2;
      for(i=0;i<14;i++){ int y=top+i*26; if(y>-12&&y<272) mid(y,2,i?white:gold,credits[i]); }
      if(top+14*26<0){ state=0; row=6; }
    } else {
      if(f[0].st==ULT||f[1].st==ULT) rect(0,0,480,272,RGBA(0,0,10,(f[0].st==ULT&&(f[0].id==1||f[0].id==11))||(f[1].st==ULT&&(f[1].id==1||f[1].id==11))?215:130));
      fighter(&f[1]); fighter(&f[0]); fx(&f[0],&f[1]); fx(&f[1],&f[0]);
      if(spark){ spark--; for(i=0;i<10;i++){ float a=i*.628f; limb(sx,sy,4,sx+cosf(a)*(48-spark*3),sy+sinf(a)*(48-spark*3),.5f,(i&1)?white:gold); } }
      hud();
      for(i=0;i<2;i++) if(f[i].meter>=100) text(i?398:14,52,2,RGB(255,90,220),"L AND O");
      if(timer<0) b[0]=0; else sprintf(b,"%d",(timer+59)/60);
      mid(12,3,white,b);
      mid(256,2,grey,items[mode]);
      for(i=0;i<2;i++){
        int k; for(k=0;k<need()&&mode!=4;k++) rect((i?446:144)+(i?-k:k)*14,39,10,10,k<f[i].wins?gold:RGB(70,60,80));
        if(sv.combo&&f[i].combo>1){ sprintf(b,"%d HITS",f[i].combo); text(i?360:20,70,4,gold,b); }
      }
      if(mode==4){ sprintf(b,"DAMAGE %d",dmg); mid(40,2,white,b); }
      if(cut){
        rect(0,70,480,140,RGBA(0,0,0,220));
        face(100,145,4.5f-cut*.04f,who,1); text(200,130,3,white,ro[who].ult); text(200,160,4,gold,ro[who].name);
      }
      if(state==4) mid(100,8,gold,f[0].hp&&f[1].hp?"TIME":"KO");
      if(pause){ mid(110,4,white,"PAUSE"); mid(145,2,grey,"SELECT FOR MENU"); }
      if(state==5){
        sprintf(b,"%s WINS",ro[f[f[1].wins>f[0].wins].id].name); mid(90,5,white,b);
        if(mode==2){ sprintf(b,"SCORE %d  RANK %s",score,score>=13000?"S":score>=10000?"A":score>=8000?"B":"C"); mid(130,2,gold,b); }
        if(mode==3){ sprintf(b,"STREAK %d",stage+(f[0].wins>=need())); mid(130,2,gold,b); }
        mid(160,2,white,"X CONTINUE  O MENU");
      }
    }
    sceGuFinish(); sceGuSync(0,0); sceDisplayWaitVblankStart(); sceGuSwapBuffers();
  }
}
