#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#define G 0.05
#define OX 77.0
#define OY 40.0
#define NX 2401
#define NY 2441
#define N (NX*NY)
#define NL 4
#define CL 0.14
enum{SEG,VIA,POLY,HOLE,EDGE,KEEP,AREA};
typedef struct{int kind,net,mask,soft,alive,np,orig,smd;double x1,y1,x2,y2,r;float(*p)[2];double bx0,by0,bx1,by1;}Item;
static Item it[60000];static int ni;
static int nn;static double wid[2000],vr[2000];static int plane[2000],fixedn[2000],hist[2000];
static uint8_t *hard[NL],*vhard;static uint16_t *soft[NL],*vsoft;static uint32_t *dist[NL];static uint8_t *from[NL],*goal[NL];
static double sd(double px,double py,double x1,double y1,double x2,double y2){double dx=x2-x1,dy=y2-y1,l=dx*dx+dy*dy,t=l>0?((px-x1)*dx+(py-y1)*dy)/l:0;t=t<0?0:t>1?1:t;return hypot(px-x1-t*dx,py-y1-t*dy);}
static int inpoly(Item*a,double x,double y){int c=0;for(int i=0,j=a->np-1;i<a->np;j=i++){double xi=a->p[i][0],yi=a->p[i][1],xj=a->p[j][0],yj=a->p[j][1];if((yi>y)!=(yj>y)&&x<(xj-xi)*(y-yi)/(yj-yi)+xi)c=!c;}return c;}
static double d2(Item*a,double x,double y){ /* distance au cuivre */
  if(a->kind==POLY||a->kind==KEEP||a->kind==AREA){if(inpoly(a,x,y))return 0;double m=1e9;for(int i=0,j=a->np-1;i<a->np;j=i++){double d=sd(x,y,a->p[i][0],a->p[i][1],a->p[j][0],a->p[j][1]);if(d<m)m=d;}return m;}
  double d=sd(x,y,a->x1,a->y1,a->x2,a->y2)-a->r;return d<0?0:d;}
static double segseg(Item*a,Item*b){ /* entre axes, échantillonné */
  double L=hypot(b->x2-b->x1,b->y2-b->y1);int k=(int)(L/0.03)+1;double m=1e9;for(int i=0;i<=k;i++){double t=(double)i/k,d=d2(a,b->x1+t*(b->x2-b->x1),b->y1+t*(b->y2-b->y1));if(d<m)m=d;}return m-b->r;}
static double gap(Item*a,Item*b){if(b->kind==POLY){if(a->kind==POLY)return 1;return segseg(b,a);}return segseg(a,b);}
static void bbox(Item*a){if(a->np){a->bx0=a->by0=1e9;a->bx1=a->by1=-1e9;for(int i=0;i<a->np;i++){a->bx0=fmin(a->bx0,a->p[i][0]);a->bx1=fmax(a->bx1,a->p[i][0]);a->by0=fmin(a->by0,a->p[i][1]);a->by1=fmax(a->by1,a->p[i][1]);}}else{a->bx0=fmin(a->x1,a->x2)-a->r;a->bx1=fmax(a->x1,a->x2)+a->r;a->by0=fmin(a->y1,a->y2)-a->r;a->by1=fmax(a->y1,a->y2)+a->r;}}
static int touch(Item*a,Item*b){if(!(a->mask&b->mask))return 0;if(a->bx0>b->bx1||b->bx0>a->bx1||a->by0>b->by1||b->by0>a->by1)return 0;return gap(a,b)<-0.02;}
static int W0,W1,H0,H1;
static int cx(double x){return (int)lround((x-OX)/G);} static int cy(double y){return (int)lround((y-OY)/G);}
#define CLAMP(v,a,b) ((v)<(a)?(a):(v)>(b)?(b):(v))
static void add16(uint16_t*p,int v){int t=*p+v;*p=t>60000?60000:t;}
static void raster(Item*a,int net){
  double w=wid[net]/2,v=vr[net];int own=a->net==net&&a->net>0;double ct,cv;int mk=a->mask;
  if(a->kind==EDGE){ct=0.41+w;cv=0.41+v;}else if(a->kind==HOLE){ct=0.21+w;cv=0.21+v;}else if(a->kind==KEEP||a->kind==AREA){ct=w;cv=v;}else{ct=CL+w;cv=CL+v;}
  if(own){if(a->kind==VIA){ct=0;cv=0.6-a->r+0.0;}else if(a->kind==POLY&&a->smd){ct=0;cv=0.12+v;}else if(a->kind==POLY){ct=0;cv=0.3+v;}else if(a->kind!=HOLE)return;}
  double m=fmax(ct,cv);int x0=CLAMP(cx(a->bx0-m),W0,W1),x1=CLAMP(cx(a->bx1+m)+1,W0,W1),y0=CLAMP(cy(a->by0-m),H0,H1),y1=CLAMP(cy(a->by1+m)+1,H0,H1);
  int pen=(a->soft==2?220:a->soft==3?400:90)*(1+(a->net>0?hist[a->net]:0));if(pen>5000)pen=5000;
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){double d=d2(a,OX+x*G,OY+y*G);int c=y*NX+x;
    if(a->kind==AREA){if(d==0&&a->net!=net)for(int l=0;l<NL;l++)if(mk>>l&1)add16(&soft[l][c],12);continue;}
    if(ct>0&&d<ct)for(int l=0;l<NL;l++)if(mk>>l&1){if(a->soft)add16(&soft[l][c],pen);else hard[l][c]=1;}
    if(d<cv){if(a->soft&&!own)add16(&vsoft[c],pen*6);else vhard[c]=1;}}
}
typedef struct{uint32_t f;int c;}HN;static HN*hp;static int hn,hcap;
static void push(uint32_t f,int c){if(hn+2>hcap){hcap=hcap?hcap*2:1<<20;hp=realloc(hp,hcap*sizeof(HN));}int i=++hn;while(i>1&&hp[i/2].f>f){hp[i]=hp[i/2];i/=2;}hp[i].f=f;hp[i].c=c;}
static HN pop(void){HN r=hp[1],l=hp[hn--];int i=1;while(2*i<=hn){int j=2*i;if(j<hn&&hp[j+1].f<hp[j].f)j++;if(hp[j].f>=l.f)break;hp[i]=hp[j];i=j;}hp[i]=l;return r;}
static int comp[60000],par[60000];static int fd(int i){return par[i]==i?i:(par[i]=fd(par[i]));}
static int mem[20000],nm;
static void comps(int net){nm=0;for(int i=0;i<ni;i++)if(it[i].alive&&it[i].net==net&&(it[i].kind<=POLY)){mem[nm++]=i;par[i]=i;}
  int pl=-1;for(int a=0;a<nm;a++){Item*A=&it[mem[a]];if(plane[net]&&(A->kind==VIA||(A->kind==POLY&&!A->smd))){if(pl<0)pl=mem[a];else par[fd(mem[a])]=fd(pl);}
    for(int b=a+1;b<nm;b++)if(fd(mem[a])!=fd(mem[b])&&touch(A,&it[mem[b]]))par[fd(mem[a])]=fd(mem[b]);}
  for(int a=0;a<nm;a++)comp[mem[a]]=fd(mem[a]);}
static int route(int net,int root,int slack){ /* relie la composante root à une autre */
  double bx0=1e9,bx1=-1e9,by0=1e9,by1=-1e9,gx0=1e9,gx1=-1e9,gy0=1e9,gy1=-1e9;int others=0;
  for(int a=0;a<nm;a++){Item*A=&it[mem[a]];if(comp[mem[a]]==root){bx0=fmin(bx0,A->bx0);bx1=fmax(bx1,A->bx1);by0=fmin(by0,A->by0);by1=fmax(by1,A->by1);}else if(!plane[net]){others=1;gx0=fmin(gx0,A->bx0);gx1=fmax(gx1,A->bx1);gy0=fmin(gy0,A->by0);gy1=fmax(gy1,A->by1);}}
  if(plane[net]){gx0=bx0;gx1=bx1;gy0=by0;gy1=by1;}else if(!others)return 1;
  double mg=plane[net]?4+slack*6:12+slack*40;
  W0=CLAMP(cx(fmin(bx0,gx0)-mg),0,NX-1);W1=CLAMP(cx(fmax(bx1,gx1)+mg),0,NX-1);H0=CLAMP(cy(fmin(by0,gy0)-mg),0,NY-1);H1=CLAMP(cy(fmax(by1,gy1)+mg),0,NY-1);
  for(int y=H0;y<=H1;y++){int o=y*NX+W0,n=W1-W0+1;for(int l=0;l<NL;l++){memset(hard[l]+o,0,n);memset(soft[l]+o,0,n*2);memset(dist[l]+o,255,n*4);memset(goal[l]+o,0,n);}memset(vhard+o,0,n);memset(vsoft+o,0,n*2);}
  for(int i=0;i<ni;i++){Item*a=&it[i];if(!a->alive)continue;raster(a,net);}
  int gX0=cx(gx0),gX1=cx(gx1),gY0=cy(gy0),gY1=cy(gy1);hn=0;
  for(int k=0;k<nm;k++){Item*A=&it[mem[k]];int src=comp[mem[k]]==root;
    int x0=CLAMP(cx(A->bx0)-1,W0,W1),x1=CLAMP(cx(A->bx1)+1,W0,W1),y0=CLAMP(cy(A->by0)-1,H0,H1),y1=CLAMP(cy(A->by1)+1,H0,H1);
    for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){double X=OX+x*G,Y=OY+y*G;int in=A->kind==POLY?inpoly(A,X,Y):sd(X,Y,A->x1,A->y1,A->x2,A->y2)<(A->kind==VIA?A->r*0.7:0.036);if(!in)continue;int c=y*NX+x;
      for(int l=0;l<NL;l++)if(A->mask>>l&1){if(hard[l][c])continue;if(src){dist[l][c]=0;from[l][c]=255;int dx=x<gX0?gX0-x:x>gX1?x-gX1:0,dy=y<gY0?gY0-y:y>gY1?y-gY1:0;push(10*(dx>dy?dx:dy)+4*(dx<dy?dx:dy),l*N+c);}else goal[l][c]=1;}}}
  static const int DX[8]={1,1,0,-1,-1,-1,0,1},DY[8]={0,1,1,1,0,-1,-1,-1};int end=-1,endvia=0;
  while(hn){HN h=pop();int l=h.c/N,c=h.c%N,x=c%NX,y=c/NX;uint32_t d=dist[l][c];
    {int dx=x<gX0?gX0-x:x>gX1?x-gX1:0,dy=y<gY0?gY0-y:y>gY1?y-gY1:0;if(h.f>d+10*(dx>dy?dx:dy)+4*(dx<dy?dx:dy))continue;}
    if(goal[l][c]&&dist[l][c]>0){end=h.c;break;}
    if(plane[net]&&!vhard[c]&&vsoft[c]==0){end=h.c;endvia=1;break;}
    int fr=from[l][c];
    for(int k=0;k<8;k++){int X=x+DX[k],Y=y+DY[k];if(X<W0||X>W1||Y<H0||Y>H1)continue;int e=Y*NX+X;if(hard[l][e])continue;uint32_t nd=d+((k&1)?14:10)+soft[l][e]+((fr<8&&fr!=k)?4:0);
      if(nd<dist[l][e]){dist[l][e]=nd;from[l][e]=k;int dx=X<gX0?gX0-X:X>gX1?X-gX1:0,dy=Y<gY0?gY0-Y:Y>gY1?Y-gY1:0;push(nd+10*(dx>dy?dx:dy)+4*(dx<dy?dx:dy),l*N+e);}}
    if(!vhard[c])for(int m=0;m<NL;m++)if(m!=l&&!hard[m][c]){uint32_t nd=d+500+vsoft[c];if(nd<dist[m][c]){dist[m][c]=nd;from[m][c]=16+l;int dx=x<gX0?gX0-x:x>gX1?x-gX1:0,dy=y<gY0?gY0-y:y>gY1?y-gY1:0;push(nd+10*(dx>dy?dx:dy)+4*(dx<dy?dx:dy),m*N+c);}}
  }
  if(end<0)return 0;
  int first=ni,l=end/N,c=end%N;
  #define NEW(K,M,X1,Y1,X2,Y2,R) {Item*q=&it[ni++];memset(q,0,sizeof*q);q->kind=K;q->net=net;q->mask=M;q->soft=1;q->alive=1;q->orig=-1;q->x1=X1;q->y1=Y1;q->x2=X2;q->y2=Y2;q->r=R;bbox(q);}
  #define PX(c) (OX+((c)%NX)*G)
  #define PY(c) (OY+((c)/NX)*G)
  if(endvia)NEW(VIA,15,PX(c),PY(c),PX(c),PY(c),vr[net]);
  int s=c,dir=-1;
  for(;;){int f=from[l][c];if(f!=dir&&s!=c&&dir>=0){NEW(SEG,1<<l,PX(s),PY(s),PX(c),PY(c),wid[net]/2);s=c;}
    if(f==255)break; if(f>=16){NEW(VIA,15,PX(c),PY(c),PX(c),PY(c),vr[net]);l=f-16;dir=-1;s=c;continue;}
    dir=f;c-=DY[f]*NX+DX[f];}
  int last=ni,rip=0;
  for(int i=0;i<first;i++){Item*a=&it[i];if(!a->alive||!a->soft||a->net==net||a->kind>VIA)continue;for(int j=first;j<last;j++){Item*q=&it[j];if(!(a->mask&q->mask))continue;if(a->bx0-CL>q->bx1||q->bx0-CL>a->bx1||a->by0-CL>q->by1||q->by0-CL>a->by1)continue;if(gap(a,q)<0.1299){a->alive=0;rip++;hist[a->net]++;extern void dirty(int);dirty(a->net);break;}}}
  return 2+rip;
}
static int dq[2000],isd[2000],ndq;void dirty(int n){if(!isd[n]){isd[n]=1;dq[ndq++]=n;}}
static void prune(int net){for(int ch=1;ch;){ch=0;for(int i=0;i<ni;i++){Item*a=&it[i];if(!a->alive||a->net!=net||!a->soft||a->kind>VIA)continue;
    int e1=0,e2=0,ly=0;for(int j=0;j<ni;j++){Item*b=&it[j];if(j==i||!b->alive||b->net!=net||b->kind>POLY||!(a->mask&b->mask))continue;if(a->bx0>b->bx1||b->bx0>a->bx1||a->by0>b->by1||b->by0>a->by1)continue;
      if(d2(b,a->x1,a->y1)<0.01)e1=1,ly|=b->mask;if(d2(b,a->x2,a->y2)<0.01)e2=1;if(e1&&e2&&a->kind==SEG)break;}
    if(a->kind==SEG?!(e1&&e2):(ly&(ly-1))==0){a->alive=0;ch=1;}}}}
int main(int ac,char**av){
  FILE*f=fopen(av[1],"r");int nit;for(int l=0;l<NL;l++){hard[l]=malloc(N);soft[l]=malloc(N*2);dist[l]=malloc(N*4);from[l]=malloc(N);goal[l]=malloc(N);}vhard=malloc(N);vsoft=malloc(N*2);
  if(fscanf(f,"%d",&nn)!=1)return 1;for(int i=1;i<=nn;i++)if(fscanf(f,"%lf %lf %d %d",&wid[i],&vr[i],&plane[i],&fixedn[i])!=4)return 1;
  if(fscanf(f,"%d",&nit)!=1)return 1;for(int i=0;i<nit;i++){Item*a=&it[ni++];int k;if(fscanf(f,"%d %d %d %d %d %d",&a->kind,&a->net,&a->mask,&a->soft,&a->smd,&k)!=6)return 1;a->orig=i;a->alive=1;a->np=k;if(k){a->p=malloc(k*8);for(int j=0;j<k;j++)if(fscanf(f,"%f %f",&a->p[j][0],&a->p[j][1])!=2)return 1;}else if(fscanf(f,"%lf %lf %lf %lf %lf",&a->x1,&a->y1,&a->x2,&a->y2,&a->r)!=5)return 1;bbox(a);}
  int nw;if(fscanf(f,"%d",&nw)!=1)return 1;int*want=malloc(nw*4+4);for(int i=0;i<nw;i++)if(fscanf(f,"%d",&want[i])!=1)return 1;
  for(int i=1;i<=nn;i++)if(!plane[i]&&!fixedn[i])dirty(i);
  int ne;if(fscanf(f,"%d",&ne)!=1)ne=0;
  for(int i=0;i<ne;i++){int a,b;double w,v;if(fscanf(f,"%d %d %lf %lf",&a,&b,&w,&v)!=4)return 1;int n=it[a].net;double w0=wid[n],v0=vr[n];wid[n]=w;vr[n]=v;nm=2;mem[0]=a;mem[1]=b;comp[a]=a;comp[b]=b;int q=0;for(int s=0;s<3&&!q;s++)q=route(n,a,s);double L=0;for(int k=nit;k<ni;k++)if(it[k].net==n&&it[k].kind==SEG)L+=hypot(it[k].x1-it[k].x2,it[k].y1-it[k].y2);printf("large net %d : %d (%.1f mm)\n",n,q,L);wid[n]=w0;vr[n]=v0;}
  int limit=atoi(av[3]),iter=0,fails=0;
  for(int i=0;i<nw;i++){comps(it[want[i]].net);int r=comp[want[i]],lk=0;for(int a=0;a<nm;a++)if(comp[mem[a]]==r&&plane[it[mem[a]].net]&&(it[mem[a]].kind==VIA||(it[mem[a]].kind==POLY&&!it[mem[a]].smd)))lk=1;if(lk)continue;int q=0;for(int s=0;s<3&&!q;s++)q=route(it[want[i]].net,r,s);if(!q){printf("ECHEC plan net %d @%.1f,%.1f\n",it[want[i]].net,it[want[i]].bx0,it[want[i]].by0);fails++;}}
  while(ndq&&iter<limit){int net=dq[0];memmove(dq,dq+1,--ndq*sizeof(int));isd[net]=0;if(plane[net]||fixedn[net])continue;prune(net);
    for(;;){comps(net);if(!nm)break;int best=-1,bn=1<<30,cnt=0;for(int a=0;a<nm;a++)if(comp[mem[a]]==mem[a]){int k=0,pad=0;for(int b=0;b<nm;b++)if(comp[mem[b]]==mem[a]){k++;if(it[mem[b]].kind==POLY)pad=1;}if(!pad)continue;cnt++;if(k<bn){bn=k;best=mem[a];}}
      if(cnt<2)break;iter++;int q=0;for(int s=0;s<3&&!q;s++)q=route(net,best,s);
      if(!q){printf("ECHEC net %d @%.1f,%.1f\n",net,it[best].bx0,it[best].by0);fails++;break;}
      if(iter>=limit)break;}
  }
  printf("iter %d, echecs %d, file %d\n",iter,fails,ndq);
  f=fopen(av[2],"w");for(int i=0;i<ni;i++){Item*a=&it[i];if(a->orig>=0&&!a->alive)fprintf(f,"D %d\n",a->orig);if(a->orig<0&&a->alive)fprintf(f,"A %d %d %d %.4f %.4f %.4f %.4f %.4f\n",a->kind,a->net,a->mask,a->x1,a->y1,a->x2,a->y2,a->r);}fclose(f);return 0;}
