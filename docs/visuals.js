/* PlayLoop FM: the viewer page's visuals. The FM-1 says what plays (F0 7D 'F' 'V' 02, app/pl_seq.c seq_viz); each scene
 * gives K, S, H and P a part of its own, and the punch-ins bend the picture as they bend the sound. Two inks, the
 * FM-1's own, and hard pixels. WebGL 1. GPL-3.0-only.
 *
 * A scene is an entry of VIZ_GLSL: NAME: `float name(vec2 p){ .. }` (helpers beside it are its own), and it is in the list.
 * p from the middle, the short side -.5 to .5, y up; it returns the ink,
 * 0 to 1 (between: dithered). What it can read:
 *   K S H P      0..1  each track's last note, falling
 *   n(t)         how many notes track t (0..3) has played; pit(t) its last pitch, -1..1; lev(t) its level
 *   hit(t, k)    the k-th last note of track t (k 0..3): x seconds ago, y level, z pitch -1..1, w its number
 *   B            the beat, running with the tempo (HALF slows it, REVERSE turns it)
 *   ST           the sixteenth, 0..15; PAT the pattern
 *   uTx          the pattern as it was played: 16 steps across, K S H P down, .r how fresh the note is */
"use strict";
const VIZ_FX = { REP: 0, ROLL: 1, HALF: 2, SKIP: 3, REV: 4, TAPE: 5, ECHO: 6, SPEW: 7, FILTER: 8, SWEEP: 9, CRUSH: 10, FUZZ: 11,
  RING: 12, FM: 13, PITCH: 14, MORPH: 15, MUTE: 16, GATE: 17, CLIMB: 18 };
const VIZ_HEAD = `
precision highp float;
uniform vec2 uR; uniform float uPx, B, ST, PAT, T; uniform vec4 uE, uN; uniform vec4 uH[16]; uniform float F[19];
uniform vec4 uL[16]; uniform vec3 uInk, uPaper; uniform float uMix, uD, uQ; uniform vec4 uC; uniform sampler2D uTx;
#define K uE.x
#define S uE.y
#define H uE.z
#define P uE.w
#define TAU 6.2831853
float sat(float x){ return clamp(x,0.,1.); }
float h1(float n){ return fract(sin(mod(n,289.)*12.9898+4.1)*4375.5453); }
float h2(vec2 p){ return h1(p.x+h1(p.y)*57.); }
mat2 rot(float a){ float c=cos(a),s=sin(a); return mat2(c,-s,s,c); }
float edge(float d){ return step(d,0.); }
float box(vec2 p, vec2 b){ vec2 q=abs(p)-b; return max(q.x,q.y); }
float tri(vec2 p, float r){ p.y+=r*.25; return max(abs(p.x)*.866+p.y*.5,-p.y)-r*.5; }
vec4 hit(int t,int k){ int j=t*4+k; for(int i=0;i<16;i++) if(i==j) return uH[i]; return vec4(99.); }
float n(int t){ return t==0?uN.x:t==1?uN.y:t==2?uN.z:uN.w; }
float pit(int t){ return hit(t,0).z; }
float lev(int t){ return hit(t,0).y; }
float noise(vec2 p){ vec2 i=floor(p),f=fract(p); f=f*f*(3.-2.*f);
  return mix(mix(h2(i),h2(i+vec2(1,0)),f.x),mix(h2(i+vec2(0,1)),h2(i+vec2(1,1)),f.x),f.y); }`;
const VIZ_GLSL = {
MASS: `
/* MASS: one heavy body. K its size, S cuts it into slabs, H the needles around it, P a satellite */
float mass(vec2 p){
  float row=floor(p.y*11.+.5);
  p.x+=(h1(row+n(1)*7.)-.5)*S*.9;
  float r=.2+.13*K, d=length(p)-r;
  vec3 nn=vec3(p,sqrt(max(0.,r*r-dot(p,p))))/r;
  float lit=sat(dot(nn,normalize(vec3(cos(B*TAU/16.),.55,.6))));
  float v=d<0.?.12+lit*1.05:0.;
  float a=atan(p.x,p.y)/TAU*32.; float cell=floor(a+.5), l=length(p);
  float on=h1(cell+n(2)*3.);
  float len=.03+.2*H*step(.45,on)+.02*step(mod(abs(mod(cell,32.)-floor(ST)*2.),32.),.5);
  if(abs(a-cell)<.13*(l/.4) && l>.375 && l<.375+len) v=1.;
  float pa=pit(3)*2.2+n(3)*2.4+B*.12; vec2 c=vec2(sin(pa),cos(pa))*(.3+.1*sin(n(3)));
  vec2 q=rot(B*.6+n(3))*(p-c); float s=.035+.06*P;
  if(box(q,vec2(s+.014))<0.) v=0.;
  if(box(q,vec2(s))<0. && box(q,vec2(s-.014-.05*(1.-P)*s*8.))>0.) v=1.;
  return v; }`,
TOWERS: `
/* TOWERS: the pattern as a town. A block a step, two streets a track; a note shoots its tower up, the playhead lights the ground */
float tH(vec2 c){ vec2 a=c+4.; if(a.x<0.||a.x>7.5||a.y<0.||a.y>7.5) return 0.;
  float t=floor(a.y/2.),s=a.x+8.*mod(a.y,2.); return .10+.12*h2(c+t*7.)+3.1*texture2D(uTx,vec2((s+.5)/16.,(t+.5)/4.)).r; }
float towers(vec2 p){
  float an=.7854+.22*sin(B*.05); vec3 f=normalize(vec3(sin(an)*.80,-.66,cos(an)*.80)), rx=normalize(cross(vec3(0.,1.,0.),f)), up=cross(f,rx);
  vec3 o=(rx*p.x+up*p.y)*9.8-f*14.+vec3(0.,.85-.4*K,0.), rd=f+1e-5;
  float t0=(3.4-o.y)/rd.y; vec3 q=o+rd*max(t0,0.); vec2 c=floor(q.xz), sg=sign(rd.xz), dd=abs(1./rd.xz), sd=(sg*(c-q.xz)+sg*.5+.5)*dd;
  float t=0.,v=-1.; float side=0.;
  for(int i=0;i<34;i++){
    float hh=tH(c), y=q.y+rd.y*t, tn=min(sd.x,sd.y); vec3 w=q+rd*t; vec2 fr=abs(fract(w.xz-rd.xz*0.)-.5);
    bool town=c.x>-4.5&&c.x<3.5&&c.y>-4.5&&c.y<3.5;
    if(y<hh&&town&&i>0){ v=side<.5?.52:.16; v+=.10*step(.75,fract(y*5.)); break; }
    float tt=(hh-q.y)/rd.y;
    if(tt>=t&&tt<=tn){ vec3 g=q+rd*tt; vec2 b=abs(g.xz-c-.5); if(town){ float s=c.x+4.+8.*mod(c.y+4.,2.); bool on=abs(s-ST)<.5; v=max(b.x,b.y)>.42?.0:(on?1.:.42+.55*smoothstep(.25,.6,hh)); }
      else { v=.10*step(.5,fract((c.x+c.y)*.5))*exp(-max(0.,length(c)-4.)*.25); } break; }
    if(sd.x<sd.y){ t=sd.x; sd.x+=dd.x; c.x+=sg.x; side=0.; } else { t=sd.y; sd.y+=dd.y; c.y+=sg.y; side=1.; } }
  return max(v,0.); }`,
CHROME: `
/* CHROME: one drop of metal. K fills it, S pulls it in two, H shakes its skin, P throws off beads that fall back */
float smin(float a,float b,float k){ float h=sat(.5+.5*(b-a)/k); return mix(b,a,h)-k*h*(1.-h); }
vec3 chA;
float dChr(vec3 q){ float s=.62*S; float d=smin(length(q-chA*s),length(q+chA*s),.35)-.50-.20*K;
  for(int k=0;k<4;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:k==2?uH[14]:uH[15]; if(m.x>2.6) continue; float a=m.w*2.4,u=m.x/2.6; vec3 c=vec3(sin(a),m.z*.8+.2,cos(a)); c=normalize(c)*(.45+1.9*u*(1.-u)*1.6);
    d=smin(d,length(q-c)-(.10+.10*m.y)*(1.-u*.5),.22); }
  return d+.028*(H+.12)*sin(q.x*13.+B*4.)*sin(q.y*15.-B*3.)*sin(q.z*13.); }
float chrome(vec2 p){
  float a=uN.y*1.9+B*.05; chA=vec3(cos(a)*.9,sin(a)*.6,.25); vec3 ro=vec3(0.,0.,-3.3),rd=normalize(vec3(p,1.35)); float t=1.2,d; vec3 q;
  for(int i=0;i<48;i++){ q=ro+rd*t; d=dChr(q)*.85; if(d<.004||t>5.) break; t+=d; }
  if(t>5.){ float y=p.y+.40; if(y<0.){ float z=.12/(-y+.02); return .42*exp(-length(vec2(p.x*z*1.4,z-1.3))*(1.3-.4*K)); } return 0.; }
  vec2 h=vec2(.006,0.); vec3 g=normalize(vec3(dChr(q+h.xyy)-dChr(q-h.xyy),dChr(q+h.yxy)-dChr(q-h.yxy),dChr(q+h.yyx)-dChr(q-h.yyx)));
  vec3 e=reflect(rd,g); float sky=e.y>0.?smoothstep(.02,.75,e.y):.75*exp(-abs(e.y)*3.2); sky+=smoothstep(.90,.97,dot(e,normalize(vec3(-.5,.7,-.5))));
  sky=mix(sky,1.-sky,step(abs(fract(atan(e.x,e.z)/TAU*3.+B*.03)-.5),.09)*.8); return .02+sky+.35*pow(1.-sat(-dot(g,rd)),3.); }`,
DUNES: `
/* DUNES: a night flight. K runs a swell out to the horizon, S tears the ground, H is the dust, P the moon */
float gZ;
float dn(vec2 q){ float w=q.y-gZ; float h=noise(q*.55)*.95+noise(q*1.7+7.)*.22; h*=.35+.65*smoothstep(.0,1.6,abs(q.x-.3*sin(q.y*.35)));
  for(int k=0;k<2;k++){ vec4 m=k==0?uH[0]:uH[1]; float x=w-m.x*5.5; h+=.55*m.y*exp(-x*x*2.2)*exp(-m.x*.7); }
  float cr=q.x-.9*(h1(uN.y)-.5)-.35*(noise(vec2(q.y*2.,uN.y))-.5); h-=.95*S*exp(-cr*cr*60.); return h; }
float dunes(vec2 p){
  gZ=B*.7; vec3 ro=vec3(.3*sin(gZ*.35),1.35,gZ),rd=normalize(vec3(p.x,p.y-.10,.95)); float t=.3,d=1.; bool hit_=false;
  for(int i=0;i<64;i++){ vec3 q=ro+rd*t; d=q.y-dn(q.xz); if(d<.004*t){ hit_=true; break; } t+=max(.02,d*.52); if(t>13.) break; }
  vec2 mc=vec2(.22*sin(uN.w*2.4),.27+.10*uH[12].z); float R=.075+.05*P; vec3 l=normalize(vec3(mc.x*2.,.42,.55));
  if(!hit_){ vec2 q=(p-mc)/R; float z=1.-dot(q,q); if(z>0.) return .08+1.1*sat(dot(vec3(q,-sqrt(z)),normalize(vec3(-.6,.5,-.55))));
    vec2 g=floor(p*60.); float star=step(.988-.10*H,h2(g+floor(uN.z*.5)))*step(length(fract(p*60.)-.5),.32); return max(star,.20*exp(-max(0.,p.y-.02)*7.)); }
  vec3 q=ro+rd*t; vec2 h=vec2(.012*t,0.); vec3 g=normalize(vec3(dn(q.xz-h)-dn(q.xz+h),2.*h.x,dn(q.xz-h.yx)-dn(q.xz+h.yx)));
  float s=sat(dot(g,l)); float v=.02+1.15*pow(s,1.3); v*=exp(-t*.075); v+=.16*(1.-exp(-t*.10));
  vec2 du=floor(vec2(p.x*70.-B*6.,p.y*70.)); return max(v,step(.994-.05*H,h2(du+uN.z))*step(.05,H)); }`,
KNOT: `
/* KNOT: two cords twisted into a ring. K swells them, S wrings them, H scores them, P falls through the hole */
float kWr;
float dKnot(vec3 q){
  float a=atan(q.z,q.x); vec2 c=vec2(length(q.xz)-.82,q.y); c=rot(a*1.5+kWr)*c; c.x=abs(c.x)-.19;
  return length(c)-.155*(1.+.55*K)-.022*H*sin(a*54.+atan(c.y,c.x)*3.); }
float dDrop(vec3 q){ float d=9.; for(int k=0;k<3;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:uH[14]; if(m.x<3.) d=min(d,length(q-vec3(0.,1.9-m.x*2.1,0.))-.11-.13*m.y); } return d; }
float knot(vec2 p){
  kWr=(uN.y-exp(-uH[4].x*6.))*1.5707963+B*.1; mat2 A=rot(.62+.25*sin(B*.13)),C=rot(B*.09);
  vec3 ro=vec3(0.,0.,-3.4),rd=normalize(vec3(p*1.02,1.35)); float t=1.8,d=1.,e=0.;
  vec3 q; for(int i=0;i<54;i++){ q=ro+rd*t; q.yz=A*q.yz; q.xz=C*q.xz; e=dDrop(q); d=min(dKnot(q)*.75,e); if(d<.004||t>5.4) break; t+=d; }
  if(t>5.4) return .22*exp(-dot(p,p)*16.)*K;
  vec2 h=vec2(.006,0.); vec3 g=e<=d+.0001?vec3(dDrop(q+h.xyy)-dDrop(q-h.xyy),dDrop(q+h.yxy)-dDrop(q-h.yxy),dDrop(q+h.yyx)-dDrop(q-h.yyx))
    :vec3(dKnot(q+h.xyy)-dKnot(q-h.xyy),dKnot(q+h.yxy)-dKnot(q-h.yxy),dKnot(q+h.yyx)-dKnot(q-h.yyx));
  g=normalize(g); vec3 l=normalize(vec3(-.5,.75,-.6)); l.yz=A*l.yz; l.xz=C*l.xz;
  float s=sat(dot(g,l)); return e<=d+.0001?.35+s:.03+s*s*1.05+.12*pow(1.-abs(dot(g,normalize(q))),2.); }`,
ABYSS: `
/* ABYSS: a shaft of frames without a floor. K a pressure that runs down it, S a quarter turn from frame to frame, H breaks
   them into segments, P shards that fall past */
float aZ;
float dFr(vec3 q){ float sp=1.15,id=floor(q.z/sp+.5),dz=id*sp-aZ; float w=uH[4].x-max(dz,0.)*.07,e=w<0.?1.:exp(-w*7.);
  q.z-=id*sp; q.xy=rot(id*.13+e*1.5707963)*q.xy; float pr=0.; for(int k=0;k<2;k++){ vec4 m=k==0?uH[0]:uH[1]; float x=dz-m.x*9.; pr+=m.y*exp(-x*x*.35)*exp(-m.x*.8); }
  float m=max(abs(q.x),abs(q.y)); float d=max(abs(m-1.06+.30*pr)-.085-.10*pr,abs(q.z)-.10-.16*pr);
  float a=abs(q.x)>abs(q.y)?q.y:q.x; float cut=(abs(fract(a*1.9+.25+.5*mod(id,2.))-.5)-(.5-.36*H*step(.3,h1(id+uN.z))))/1.9; return max(d,cut); }
float dSh(vec3 q){ float d=9.; for(int k=0;k<4;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:k==2?uH[14]:uH[15]; if(m.x>3.) continue; float a=m.w*2.4+m.z*2.;
    vec3 c=q-vec3(vec2(sin(a),cos(a))*.52,aZ+1.0+m.x*4.6); c.xy=rot(m.x*2.6+a)*c.xy; c.yz=rot(m.x*3.4)*c.yz; c=abs(c); d=min(d,(c.x*1.5+c.y*.62+c.z*1.5-.26-.16*m.y)*.44); } return d; }
float abyss(vec2 p){
  aZ=B*.85; vec3 ro=vec3(.16*sin(B*.21),.16*cos(B*.17),aZ),rd=normalize(vec3(p,.70)); rd.xy=rot(B*.03)*rd.xy; float t=.25,d,e=9.; vec3 q; bool on=false;
  for(int i=0;i<64;i++){ q=ro+rd*t; e=dSh(q); d=min(dFr(q)*.72,e); if(d<.0025*t){ on=true; break; } t+=d; if(t>16.) break; }
  if(!on) return .0; vec2 h=vec2(.005,0.); vec3 g=e<=d+.0001?vec3(dSh(q+h.xyy)-dSh(q-h.xyy),dSh(q+h.yxy)-dSh(q-h.yxy),dSh(q+h.yyx)-dSh(q-h.yyx))
    :vec3(dFr(q+h.xyy)-dFr(q-h.xyy),dFr(q+h.yxy)-dFr(q-h.yxy),dFr(q+h.yyx)-dFr(q-h.yyx)); g=normalize(g);
  float l=sat(dot(g,normalize(vec3(-.45,.65,-.62)))); if(e<=d+.0001) return .12+1.15*l; return (.05+1.1*l+.25*sat(-g.z))*exp(-t*.155); }`,
CELLS: `
/* CELLS: a living shell, like plankton under a lamp. K breathes it, S pulls the halves apart, H drives out the spines, P is the
   light inside, seen through its holes */
float cG; vec3 cA;
float dCe(vec3 q){ float c=dot(q,cA),g=.46*S; vec3 o=q-cA*sign(c)*g; float l=length(o),R=.86+.17*K; vec3 n=o*11.5/max(R,.1); float gy=dot(sin(n),cos(n.zxy));
  float sh=max(abs(l-R)-.05,(abs(gy)-.62)/13.); sh=max(sh,(g-abs(c))*step(.01,S)); vec2 a=vec2(atan(o.x,o.z)/TAU*14.,acos(clamp(o.y/max(l,.001),-1.,1.))/3.14159*8.); vec2 id=floor(a),f=fract(a)-.5;
  float si=sqrt(max(0.,1.-o.y*o.y/max(l*l,.0001))); float ln=R+.02+(.05+.80*H)*step(.35,h2(id+3.))*h2(id+7.); vec2 w=f*vec2(TAU/14.*si,3.14159/8.)*l; float sp=max(length(w)-.017*(1.-.75*sat((l-R)/(ln-R))),max(l-ln,R-l)); return min(sh,sp*.8); }
float dNu(vec3 q){ float d=length(q)-.15-.20*P; for(int k=0;k<4;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:k==2?uH[14]:uH[15]; if(m.x>5.) continue; float a=m.w*2.4+B*.4; d=min(d,length(q-vec3(sin(a),m.z*.7,cos(a))*.42)-.09*exp(-m.x*.5)); } return d; }
float cells(vec2 p){
  float an=uN.y*2.4; cA=normalize(vec3(cos(an),.6*sin(an*1.3),sin(an))); mat2 A=rot(-.35+.3*sin(B*.07)),C=rot(B*.11); vec3 ro=vec3(0.,0.,-3.3),rd=normalize(vec3(p,1.22)); float t=1.1,d,e=9.; vec3 q; bool on=false;
  for(int i=0;i<72;i++){ q=ro+rd*t; q.yz=A*q.yz; q.xz=C*q.xz; e=dNu(q); d=min(dCe(q)*.58,e); if(d<.0035){ on=true; break; } t+=d; if(t>5.4) break; }
  if(!on){ vec2 u=p*22.+vec2(B*.2,sin(B*.1)); vec2 i=floor(u); float s=h2(i); return step(.955,s)*step(length(fract(u)-.5-.25*sin(vec2(s*40.,s*70.)+B*.3)),.10+.10*fract(s*31.))*.6; }
  vec2 h=vec2(.005,0.); if(e<=d+.0001){ vec3 g=normalize(vec3(dNu(q+h.xyy)-dNu(q-h.xyy),dNu(q+h.yxy)-dNu(q-h.yxy),dNu(q+h.yyx)-dNu(q-h.yyx))); return .30+.55*sat(-dot(g,vec3(rd.x,0.,0.))+g.y*.6+.4)+.7*P; } vec3 l=normalize(vec3(-.55,.75,-.45)); l.yz=A*l.yz; l.xz=C*l.xz;
  vec3 g=normalize(vec3(dCe(q+h.xyy)-dCe(q-h.xyy),dCe(q+h.yxy)-dCe(q-h.yxy),dCe(q+h.yyx)-dCe(q-h.yyx))); float s=sat(dot(g,l)); float r=length(q);
  float v=.02+1.0*s*s; v+=(.10+1.1*P)*sat(-dot(g,q/r))/(1.+r*r*1.2); v*=mix(1.,.55,smoothstep(3.1,4.3,t)); return v; }`,
CUBES: `
/* CUBES: twenty-seven of them. K blows them apart, S turns one floor, H takes some away, P lights one up */
vec3 cId; float cSp;
float dCubes(vec3 q){
  float y=clamp(floor(q.y/cSp+.5),-1.,1.); float turn=abs(y-(mod(uN.y,3.)-1.))<.5?exp(-uH[4].x*7.):0.;
  q.xz=rot(turn*1.5707963)*q.xz; vec3 c=clamp(floor(q/cSp+.5),-1.,1.); cId=c;
  float gone=step(.62,h1(dot(c,vec3(1.,3.,9.))+uN.z*5.))*H; vec3 b=abs(q-c*cSp)-.185*(1.-.75*gone);
  return length(max(b,0.))+min(max(b.x,max(b.y,b.z)),0.)-.012; }
float cubes(vec2 p){
  cSp=.41+.36*K; mat2 A=rot(-.58),C=rot(B*.14+.5);
  vec3 ro=vec3(0.,0.,-3.6),rd=normalize(vec3(p,1.35)); float t=1.4,d; vec3 q;
  for(int i=0;i<60;i++){ q=ro+rd*t; q.yz=A*q.yz; q.xz=C*q.xz; d=dCubes(q)*.72; if(d<.003||t>6.) break; t+=d; }
  if(t>6.){ float f=length(p*vec2(1.,2.6)+vec2(0.,1.12)); return .30*(1.-smoothstep(.2,.75+.3*K,f)); }
  vec3 id=cId; vec2 h=vec2(.004,0.); vec3 g=normalize(vec3(dCubes(q+h.xyy)-dCubes(q-h.xyy),dCubes(q+h.yxy)-dCubes(q-h.yxy),dCubes(q+h.yyx)-dCubes(q-h.yyx)));
  vec3 l=normalize(vec3(-.55,.8,-.45)); l.yz=A*l.yz; l.xz=C*l.xz; vec3 w=vec3(mod(uN.w*2.,3.),mod(uN.w,3.),mod(uN.w+floor(uN.w/3.),3.))-1.;
  float lit=step(length(id-w),.1)*P; return max(.05+.95*sat(dot(g,l)),lit*1.6*step(.02,lit)); }`,
HORIZON: `
/* HORIZON: a black sea before a sun too large. K is the swell, S lightning, H rain, P slabs that rise out of the water */
float hB(vec3 q){ float d=9.; for(int k=0;k<4;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:k==2?uH[14]:uH[15]; if(m.x>9.) continue;
    float up=(1.-exp(-m.x*7.))*exp(-m.x*.35), hh=(1.1+1.5*m.y)*up; vec3 c=vec3(m.z*1.9+(h1(m.w)-.5)*1.6,hh*.5-.15,4.6+2.6*h1(m.w+9.));
    vec3 b=abs(q-c)-vec3(.17+.12*h1(m.w+3.),hh*.5+.15,.12); d=min(d,length(max(b,0.))+min(max(b.x,max(b.y,b.z)),0.)); } return d; }
float hW(vec2 q){ float h=.05*sin(q.y*2.3+B*1.1+sin(q.x*.9))+.035*sin(q.x*2.9-q.y*1.6+B*.8)+.018*sin(q.x*6.1+q.y*5.+B*1.7);
  for(int k=0;k<2;k++){ vec4 m=k==0?uH[0]:uH[1]; float x=q.y-8.5+m.x*5.2; h+=.42*m.y*exp(-x*x*1.6)*exp(-m.x*.35); } return h; }
float hSky(vec3 e){ vec2 c=vec2(e.x,e.y-.13+.045*K)/max(e.z,.05); float d=length(c),R=.30+.03*K; float v=.24*exp(-abs(e.y)*6.);
  v=max(v,(1.05-.55*smoothstep(.0,.30,-c.y+.02))*step(d,R)); v+=.30*exp(-max(0.,d-R)*7.);
  float bx=(h1(uN.y*3.1)-.5)*1.3,yy=floor(e.y/max(e.z,.05)*26.); float z=bx+(h1(yy+uN.y)-.5)*.13; float x=e.x/max(e.z,.05);
  return v+step(abs(x-z),.004+.03*S)*step(.04,S)+S*S*.55*exp(-abs(x-bx)*2.2); }
float horizon(vec2 p){
  vec3 ro=vec3(0.,.62,0.),rd=normalize(vec3(p.x,p.y+.02,.95)); float t=.2,d=9.,b=9.; bool on=false; vec3 q;
  for(int i=0;i<70;i++){ q=ro+rd*t; b=hB(q); float w=(q.y-hW(q.xz))*.62; d=min(b,w); if(d<.002*t){ on=true; break; } t+=max(d,.01); if(t>15.) break; }
  float v;
  if(!on) v=hSky(rd);
  else if(b<=d+.0001){ vec2 h=vec2(.004,0.); vec3 g=normalize(vec3(hB(q+h.xyy)-hB(q-h.xyy),hB(q+h.yxy)-hB(q-h.yxy),hB(q+h.yyx)-hB(q-h.yyx)));
    v=.015+.75*sat(g.y)+.85*S*sat(-g.z)+.30*sat(abs(g.x)*sign(g.x*(0.-q.x))); }
  else { vec2 h=vec2(.01*t,0.); vec3 g=normalize(vec3(hW(q.xz-h)-hW(q.xz+h),2.*h.x,hW(q.xz-h.yx)-hW(q.xz+h.yx))); vec3 e=reflect(rd,g); e.y=abs(e.y);
    float f=.10+.90*pow(1.-sat(-dot(g,rd)),2.4); v=hSky(e)*f*1.15; float dk=1.; for(int k=0;k<4;k++){ vec3 x=q+e*(1.2+float(k)*1.3); dk=min(dk,smoothstep(0.,.10,hB(x))); } v*=.15+.85*dk; }
  vec2 u=vec2(p.x*30.+p.y*5.,p.y*4.+B*3.4),id=floor(u),f=fract(u); if(H>.03&&h2(id+uN.z)<.05+.42*H&&abs(f.x-.5)<.10&&f.y<.25+.55*H) v=1.-step(.6,v);
  return v; }`,
LOOM: `
/* LOOM: the pattern as cloth. Sixteen warp threads are the steps, the bands across are K S H P; a note swells its knot.
   K punches the cloth from behind, S shears it, H roughens the yarn, P runs over it as a bead */
float lLit,lWp;
float lF(vec2 u){ return .13*sin(u.x*1.1+B*.35)+.11*sin(u.y*1.5-B*.27+u.x*.5)+.95*K*exp(-dot(u,u)*.75); }
float dCl(vec3 q){ q.x+=.34*S*sin(q.y*2.2+uN.y*2.); q.z+=lF(q.xy); float sp=.40; vec2 u=q.xy/sp,c=floor(u),f=(fract(u)-.5)*sp;
  float st=mod(c.x+8.,16.),tr=mod(-c.y-1.,4.); lLit=texture2D(uTx,vec2((st+.5)/16.,(tr+.5)/4.)).r; float g=mod(c.x+c.y,2.)*2.-1.,am=.115;
  float rg=.013*H*sin((q.x+q.y)*44.); float w=.135+.05*lLit;
  float a=length(vec2(f.x,q.z+g*am*cos(f.y/sp*3.14159)+.20*lLit*cos(f.y/sp*3.14159)))-w-rg; float b=length(vec2(f.y,q.z-g*am*cos(f.x/sp*3.14159)))-.135-rg; lWp=step(a,b); lLit*=lWp; return min(a,b); }
float dBe(vec3 q){ float d=9.; for(int k=0;k<3;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:uH[14]; if(m.x>2.4) continue; vec2 c=vec2((mod(m.w,2.)*2.-1.)*(3.6-m.x*3.4),m.z*1.5); float R=.26+.14*m.y; d=min(d,length(q-vec3(c,-lF(c)-.27-R))-R); } return d; }
float loom(vec2 p){
  mat2 A=rot(-.50+.10*sin(B*.09)),C=rot(.22+.10*sin(B*.061)); vec3 ro=vec3(0.,0.,-5.2),rd=normalize(vec3(p,1.18)); float t=2.6,d,e=9.; vec3 q; bool on=false;
  for(int i=0;i<72;i++){ q=ro+rd*t; q.yz=A*q.yz; q.xy=C*q.xy; e=dBe(q); d=min(dCl(q)*.6,e); if(d<.0035){ on=true; break; } t+=d; if(t>12.) break; }
  if(!on) return 0.; float lit=lLit,tone=mix(.30,1.,lWp); vec2 h=vec2(.005,0.); vec3 l=normalize(vec3(-.50,.45,-.80)); l.yz=A*l.yz; l.xy=C*l.xy;
  if(e<=d+.0001){ vec3 g=normalize(vec3(dBe(q+h.xyy)-dBe(q-h.xyy),dBe(q+h.yxy)-dBe(q-h.yxy),dBe(q+h.yyx)-dBe(q-h.yyx))); return .10+1.15*sat(dot(g,l)); }
  vec3 g=normalize(vec3(dCl(q+h.xyy)-dCl(q-h.xyy),dCl(q+h.yxy)-dCl(q-h.yxy),dCl(q+h.yyx)-dCl(q-h.yyx))); float s=sat(dot(g,l));
  float sh=smoothstep(-.02,.30,dBe(q+l*.18)); return (.01+.85*tone*pow(s,1.3)+lit*(.35+.9*s))*(.25+.75*sh)*exp(-max(0.,t-5.6)*.20); }`,
PIPE: `
/* PIPE: falling through a duct. K squeezes a ring towards you, S twists the wall, H lights its lamps, P drifts past as balls */
vec2 pC(float z){ return vec2(sin(z*.42)*.55,cos(z*.31)*.42); }
float pZ,pTw;
float dPipe(vec3 q){ float w=q.z-pZ; float rib=smoothstep(.10,.16,abs(fract(q.z*.8)-.5)); float r=1.02-.10*(1.-rib);
  for(int k=0;k<2;k++){ vec4 m=k==0?uH[0]:uH[1]; float x=w-(6.5-m.x*6.5); r-=.42*m.y*exp(-x*x*3.)*step(m.x,1.3); }
  return r-length(q.xy-pC(q.z)); }
float dBall(vec3 q){ float d=9.; for(int k=0;k<3;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:uH[14]; if(m.x>2.2) continue; float z=pZ+7.-m.x*3.; float a=m.w*2.4+m.x; vec3 c=vec3(pC(z)+.42*vec2(sin(a),cos(a)),z); d=min(d,length(q-c)-.13-.10*m.y); } return d; }
float pipe(vec2 p){
  pZ=B*1.1; pTw=(uN.y-exp(-uH[4].x*6.))*.7854; vec3 ro=vec3(pC(pZ),pZ); vec2 c1=pC(pZ+1.6)-pC(pZ); vec3 f=normalize(vec3(c1*.8,1.6)),rx=normalize(cross(vec3(0.,1.,0.),f)),up=cross(f,rx);
  vec3 rd=normalize(f*.72+rx*p.x+up*p.y); float t=.05,d,e=9.; vec3 q; for(int i=0;i<56;i++){ q=ro+rd*t; e=dBall(q); d=min(dPipe(q)*.8,e); if(d<.004||t>11.) break; t+=d; }
  float fog=exp(-t*.24); if(t>11.) return 0.;
  vec2 h=vec2(.008,0.);
  if(e<=d+.0001){ vec3 g=normalize(vec3(dBall(q+h.xyy)-e,dBall(q+h.yxy)-e,dBall(q+h.yyx)-e)); return .10+1.1*sat(dot(g,normalize(vec3(-.5,.6,-.6)))); }
  vec3 g=normalize(vec3(dPipe(q+h.xyy)-dPipe(q-h.xyy),dPipe(q+h.yxy)-dPipe(q-h.yxy),dPipe(q+h.yyx)-dPipe(q-h.yyx)));
  vec2 w=q.xy-pC(q.z); float a=(atan(w.x,w.y)+pTw+q.z*.12)/TAU*8.; vec2 cell=vec2(floor(a),floor(q.z*.8+.5)), u=vec2(fract(a),fract(q.z*.8+.5))-.5;
  float v=(.10+.95*sat(dot(g,-rd))*sat(.35+.75*dot(normalize(w),vec2(.5,-.8))))*fog*1.25;
  v*=1.-.85*step(.46,abs(u.x)); float on=step(.55,h2(cell+uN.z)); vec2 b=abs(u-vec2(0.))-vec2(.16,.13); if(max(b.x,b.y)<0.) v=max(v*.35,on*step(.04,H)*(.35+fog)); return v; }`,
WAVES: `
/* WAVES: the skin of a drum, seen close. K strikes the middle, S the edge, H is sand that jumps, P balls that dance on it */
float wF(vec2 u){ float h=0.; for(int k=0;k<2;k++){ vec4 m=k==0?uH[0]:uH[1]; float d=length(u),x=d-m.x*1.5; h+=.17*m.y*cos(x*8.5)*exp(-x*x*5.)*exp(-m.x*1.3);
    m=k==0?uH[4]:uH[5]; float a=m.w*2.4; d=length(u-vec2(sin(a),cos(a))*.95); x=d-m.x*2.1; h+=.075*m.y*cos(x*15.)*exp(-x*x*8.)*exp(-m.x*1.6);
    m=k==0?uH[12]:uH[13]; a=m.w*1.9+m.z*2.; d=length(u-vec2(sin(a),cos(a))*.62); x=d-m.x*1.3; h+=.035*m.y*cos(x*(17.+6.*m.z))*exp(-x*x*8.)*exp(-m.x*1.8); }
  return h*smoothstep(1.52,1.25,length(u)); }
float dDr(vec3 q){ float r=length(q.xz); float body=max(max(r-1.5,q.y-wF(q.xz)),-q.y-.62); float a=atan(q.x,q.z); vec2 lg=vec2((fract(a/TAU*10.)-.5)*TAU*.15,q.y+.30);
  float rim=length(vec2(r-1.52,q.y-.03))-.065, low=length(vec2(r-1.52,q.y+.60))-.055; vec3 b=abs(vec3(lg.x,lg.y,r-1.56))-vec3(.055,.20,.05); return min(min(body,min(rim,low)),max(b.x,max(b.y,b.z))); }
float dBa(vec3 q){ float d=9.; for(int k=0;k<4;k++){ vec4 m=k==0?uH[12]:k==1?uH[13]:k==2?uH[14]:uH[15]; if(m.x>3.) continue; float a=m.w*1.9+m.z*2.+m.x*.25,R=.10+.07*m.y; float y=(.75+.35*m.z)*abs(cos(1.5708+m.x*3.6))*exp(-m.x*.7);
    d=min(d,length(q-vec3(sin(a)*.62,y+R+.03,cos(a)*.62))-R*(1.-smoothstep(2.4,3.,m.x))); } return d; }
float waves(vec2 p){
  mat2 A=rot(-.62-.10*sin(B*.11)),C=rot(B*.07); vec3 ro=vec3(0.,.10,-4.9),rd=normalize(vec3(p,1.28)); float t=2.4,d,e=9.; vec3 q; bool on=false;
  for(int i=0;i<64;i++){ q=ro+rd*t; q.yz=A*q.yz; q.xz=C*q.xz; e=dBa(q); d=min(dDr(q)*.62,e); if(d<.003){ on=true; break; } t+=d; if(t>8.5) break; }
  if(!on) return .16*exp(-dot(p+vec2(0.,.30),p+vec2(0.,.30))*9.)*(.4+K);
  vec2 h=vec2(.005,0.); vec3 l=normalize(vec3(-.80,.42,-.35)); l.yz=A*l.yz; l.xz=C*l.xz;
  if(e<=d+.0001){ vec3 g=normalize(vec3(dBa(q+h.xyy)-dBa(q-h.xyy),dBa(q+h.yxy)-dBa(q-h.yxy),dBa(q+h.yyx)-dBa(q-h.yyx))); return .10+1.15*sat(dot(g,l)); }
  vec3 g=normalize(vec3(dDr(q+h.xyy)-dDr(q-h.xyy),dDr(q+h.yxy)-dDr(q-h.yxy),dDr(q+h.yyx)-dDr(q-h.yyx))); float s=sat(dot(g,l)),r=length(q.xz);
  if(r<1.45&&g.y>.2){ float sh=smoothstep(-.02,.22,dBa(q+l*.16)); float v=.03+1.1*pow(s,1.8); v*=.3+.7*sh; vec2 gr=q.xz*15.,gi=floor(gr); float gs=h2(gi+floor(uN.z)*7.); float sd=step(.93-.12*H,gs)*step(length(fract(gr)-.5),.26)*step(.04,H); return mix(v,1.-step(.55,v),sd); }
  return .04+.95*s*s+.35*pow(1.-abs(dot(g,normalize(q))),3.); }`,
};
const VIZ_SCENES = Object.keys(VIZ_GLSL);
const VIZ_MAIN = `
float bayer(vec2 c){ float v=0.,w=.25; for(int i=0;i<3;i++){ vec2 b=mod(c,2.); v+=w*(b.x<.5?(b.y<.5?0.:3.):(b.y<.5?2.:1.)); c=floor(c/2.); w*=.25; } return v+.008; }
void main(){
  vec2 c=floor(gl_FragCoord.xy/uPx); vec2 R=floor(uR/uPx); float m=min(R.x,R.y); vec2 p=(c+.5-R*.5)/m;
  vec2 o=p;
  p=rot(uC.y)*p/uC.x+uC.zw;                                    /* the shot (Visuals.direct) */
  p*=1.-.30*uD*exp(-abs(length(o)-1.3*(1.-uD))*3.);            /* the drop: a shock runs outwards */
  p/=1.+.35*F[14];                                             /* PITCH: closer */
  p.y-=F[18]*(fract(B*2.)*.12+.05*floor(mod(B*2.,4.)));        /* CLIMB: up in steps */
  p.y+=F[5]*.10*sin(p.y*3.+T*2.)*p.y; p.x+=F[5]*.12*sin(p.y*4.-T*1.3);     /* TAPE: the reel drags */
  p.x+=F[13]*.045*sin(p.y*34.+T*9.);                           /* FM: a fast wobble */
  if(F[12]>.01){ float r=length(p); p*=1.+F[12]*.16*sin(r*48.-T*7.); }        /* RING */
  if(F[7]>.01){ float r=length(p); p=rot(F[7]*(1.6*exp(-r*2.)+.4*sin(T)))*p; float a=mod(atan(p.x,p.y),TAU/6.); a=abs(a-TAU/12.); p=mix(p,vec2(sin(a),cos(a))*r,step(.5,F[7])); }  /* SPEW */
  if(F[0]>.5) { vec2 g=p*2.+.5; p=fract(g)-.5; }               /* REPEAT: the same again, four times */
  if(F[1]>.5) { p.y=fract(p.y*3.+.5)-.5; p.x*=1.5; }           /* ROLL: stacked */
  if(F[3]>.5 && h1(floor(p.x*9.)+floor(B*4.))<.42) p.x+=.31;   /* SKIP: strips jump */
  if(F[4]>.5) p.x=-abs(p.x);                                   /* REVERSE: folded */
  if(F[2]>.01) p.y*=1.-.35*F[2];                               /* HALF: heavy, tall */
  if(F[10]>.01){ float q=mix(120.,17.,F[10]); p=(floor(p*q)+.5)/q; }          /* CRUSH: coarse */
  if(uMix>0.&&h2(floor(o*28.)+3.)>=uMix) discard;               /* (over another scene: blocks of it) */
  float v=SCENE(p);
  if(F[6]>.01) for(int i=1;i<3;i++){ float k=float(i); v=max(v,SCENE(p*(1.+.16*k)+vec2(.05*k,0.))*F[6]*(.62-.2*k)); }   /* ECHO: ghosts */
  if(F[8]>.01) v=mix(v,.08+.42*SCENE(floor(p*46.+.5)/46.),F[8]);                /* FILTER: dull, far away */
  if(F[11]>.01) v+=F[11]*(h2(c+floor(T*14.))-.5)*1.3;          /* FUZZ: grain */
  if(F[9]>.01){ float w=fract(B*.25)*2.4-1.2; if(abs(o.x+o.y*.3-w)<.13) v=1.-v; }                /* SWEEP: a wiper */
  if(F[17]>.5){ if(fract(o.y*7.+B*.5)<.42) v=0.; }             /* GATE: a shutter, moving (never a strobe) */
  v=v*(1.-.38*uQ)+.35*uD*v;                                    /* the break holds back, the drop burns */
  v*=1.-F[16];                                                 /* MUTE: gone */
  float ink=step(bayer(c),v*1.01-.004);
  gl_FragColor=vec4(mix(uPaper,uInk,ink),1.); }`;

class Visuals {
  constructor(canvas) {
    this.cv = canvas; canvas.visuals = this;                          // (for tinkering: document.getElementById("viz").visuals)
    const gl = this.gl = canvas.getContext("webgl", { antialias: false, alpha: false, powerPreference: "high-performance" });
    if (!gl) throw new Error("no WebGL");
    this.hits = Array.from({ length: 16 }, () => [99, 0, 0, 0]);
    this.count = [0, 0, 0, 0]; this.last = [-1, -1, -1, -1]; this.cells = Array.from({ length: 16 }, () => [0, 0, 0, 0]);
    this.fx = new Float32Array(19); this.fxTo = new Float32Array(19);
    this.beat = 0; this.speed = 1; this.t = 0; this.bpm = 120; this.playing = false; this.step = 0; this.pattern = 0;
    this.scene = 0; this.prev = 0; this.mix = 0; this.auto = false;
    this.ink = [1, 1, 1]; this.paper = [0, 0, 0]; this.maxPx = 300; this.adapt = true;
    this.director = true; this.bars = 0; this.sinceKick = 0; this.hush = 0; this.drop = 0; this.cam = [1, 0, 0, 0]; this.phase = 0;
    this.build();
    canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); this.ready = false; });
    canvas.addEventListener("webglcontextrestored", () => this.build());
  }
  build() {
    const gl = this.gl;
    this.pr = {};                                                      // a program a scene, made when it is first shown
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.NEAREST], [gl.TEXTURE_MAG_FILTER, gl.NEAREST], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, k, v);
    this.ready = true;
  }
  program(i) {
    const name = VIZ_SCENES[i], gl = this.gl;
    if (this.pr[name]) return this.pr[name];
    const sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s);
      if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(name + ": " + gl.getShaderInfoLog(s)); return s; };
    const pr = gl.createProgram(), u = { pr };
    gl.attachShader(pr, sh(gl.VERTEX_SHADER, "attribute vec2 a; void main(){ gl_Position=vec4(a,0.,1.); }"));
    gl.attachShader(pr, sh(gl.FRAGMENT_SHADER, VIZ_HEAD + VIZ_GLSL[name] + VIZ_MAIN.replace(/SCENE/g, name.toLowerCase())));
    gl.bindAttribLocation(pr, 0, "a"); gl.linkProgram(pr);
    if (!gl.getProgramParameter(pr, gl.LINK_STATUS)) throw new Error(name + ": " + gl.getProgramInfoLog(pr));
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
    for (const n of ["uR", "uPx", "B", "ST", "PAT", "T", "uE", "uN", "uH", "F", "uL", "uInk", "uPaper", "uMix", "uC", "uD", "uQ"]) u[n] = gl.getUniformLocation(pr, n);
    return this.pr[name] = u;
  }
  colours(ink, paper) { this.ink = ink; this.paper = paper; }          // [r, g, b] 0..1
  hit(t, level, note) {                                                // track 0..3, level 0..1, MIDI note
    const h = this.hits;
    for (let k = 3; k > 0; k--) h[t * 4 + k] = h[t * 4 + k - 1];
    h[t * 4] = [0, Math.max(.25, level), Math.max(-1, Math.min(1, (note - 60) / 24)), ++this.count[t] % 256];
    this.cells[this.step][t] = Math.max(.35, level);
    if (t === 0) { if (this.sinceKick > 7.5 && this.director) this.drop = 1; this.sinceKick = 0; }
  }
  at16(step) {                                                         // the sixteenth that plays now; a wrap is a new bar
    if (step < this.step) { this.bars++; if (this.bars % 4 === 0) this.phase = 0; }
    this.step = step;
  }
  /* The director: four bars a shot, cut on the one; within it the camera creeps in. Two bars without a kick are a break: the
   * picture holds back and draws away. The kick that ends it is the drop. */
  direct(dt) {
    const beats = this.playing ? dt * this.bpm / 60 : 0, SHOTS = [[1, 0, 0, 0], [1.28, .09, .03, 0], [.90, -.06, 0, 0], [1.55, 0, -.07, .05], [1.08, -.12, 0, 0], [1.38, .05, .08, -.04]];
    this.sinceKick = Math.min(99, this.sinceKick + beats); this.phase = Math.min(16, this.phase + beats);
    const quiet = this.director && this.playing && this.sinceKick > 7.5 ? 1 : 0;
    this.hush += (quiet - this.hush) * (1 - Math.exp(-dt * (quiet ? .9 : 14)));
    this.drop *= Math.exp(-dt * 2.6); if (this.drop < .004) this.drop = 0;
    const s = this.director ? SHOTS[(this.bars >> 2) % SHOTS.length] : SHOTS[0], push = this.director ? 1 + .10 * this.phase / 16 : 1;
    this.cam = [s[0] * push * (1 - .22 * this.hush) * (1 + .22 * this.drop * this.drop), s[1], s[2], s[3]];
  }
  message(m) {                                                         // the FM-1's F0 7D 'F' 'V' 02 ..; true: it was one
    if (m.length !== 26 || m[0] !== 0xF0 || m[1] !== 0x7D || m[2] !== 0x46 || m[3] !== 0x56 || m[4] !== 2) return false;
    this.playing = !!m[5];
    if (m[6] !== this.pattern) { this.pattern = m[6]; if (this.auto) this.show(this.pattern % VIZ_SCENES.length); }
    this.bpm = m[7] | m[8] << 7; this.at16(m[9] & 15);
    const bits = m[10] | m[11] << 7 | m[12] << 14;
    for (let i = 0; i < 19; i++) this.fxTo[i] = bits >> i & 1;
    for (let t = 0; t < 4; t++) {
      const c = m[13 + t * 3] >> 2;
      if (this.last[t] >= 0 && c !== this.last[t]) this.hit(t, m[14 + t * 3] / 127, m[15 + t * 3]);
      this.last[t] = c;
    }
    return true;
  }
  show(i) { i = (i + VIZ_SCENES.length) % VIZ_SCENES.length; if (i === this.scene) return; this.prev = this.scene; this.scene = i; this.mix = 1; }
  draw(now) {
    const gl = this.gl, dt = Math.min(.1, Math.max(0, (now - (this.at || now)) / 1000)); this.at = now;
    if (!this.ready) return;
    const f = this.fx;
    for (let i = 0; i < 19; i++) f[i] += (this.fxTo[i] - f[i]) * (1 - Math.exp(-dt * (this.fxTo[i] > f[i] ? 26 : 12)));
    const want = this.fxTo[5] ? .12 : this.fxTo[2] ? .5 : 1;
    this.speed += (want * (this.fxTo[4] ? -1 : 1) - this.speed) * (1 - Math.exp(-dt * 7));
    this.t = (this.t + dt * Math.abs(this.speed)) % 3600;
    this.beat = (this.beat + dt * this.speed * (this.playing ? this.bpm / 60 : .25) + 4096) % 4096;
    for (const h of this.hits) h[0] = Math.min(99, h[0] + dt * Math.max(.12, Math.abs(this.speed)));
    for (const c of this.cells) for (let t = 0; t < 4; t++) c[t] *= Math.exp(-dt * [2.2, 2.8, 4, 1.4][t]);
    this.mix = Math.max(0, this.mix - dt * 2.2);
    this.direct(dt);
    const cssW = this.cv.clientWidth || 300, cssH = this.cv.clientHeight || 300;
    /* a device that can't keep up draws fewer, bigger pixels */
    this.load = (this.load || .016) * .97 + dt * .03; this.calm = (this.calm || 0) + 1;
    if (this.adapt && this.calm > 60 && this.load > .029 && this.maxPx > 150) { this.maxPx = Math.max(150, this.maxPx * .8); this.calm = 0; this.load = .016; }
    /* one ink pixel is one canvas pixel: the browser scales it up sharp */
    const px = Math.max(1, Math.round(Math.min(cssW, cssH) / this.maxPx * 2) / 2), w = Math.max(8, Math.round(cssW / px)), hh = Math.max(8, Math.round(cssH / px));
    if (this.cv.width !== w || this.cv.height !== hh) { this.cv.width = w; this.cv.height = hh; }
    gl.viewport(0, 0, w, hh);
    const tau = [4.2, 5.5, 13, 3], e = [0, 1, 2, 3].map((t) => { const h = this.hits[t * 4]; return h[1] * Math.exp(-h[0] * tau[t]); });
    const tx = this.tx || (this.tx = new Uint8Array(64)); for (let i = 0; i < 64; i++) tx[i] = Math.min(255, this.cells[i & 15][i >> 4] * 255);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.LUMINANCE, 16, 4, 0, gl.LUMINANCE, gl.UNSIGNED_BYTE, tx);
    const pass = (i, mix) => {
      const u = this.program(i); gl.useProgram(u.pr);
      gl.uniform2f(u.uR, w, hh); gl.uniform1f(u.uPx, 1); gl.uniform1f(u.uMix, mix);
      gl.uniform1f(u.B, this.beat); gl.uniform1f(u.T, this.t); gl.uniform1f(u.ST, this.step); gl.uniform1f(u.PAT, this.pattern);
      gl.uniform4fv(u.uE, e); gl.uniform4fv(u.uN, this.count); gl.uniform4fv(u.uH, this.hits.flat()); gl.uniform4fv(u.uL, this.cells.flat()); gl.uniform1fv(u.F, f);
      gl.uniform4fv(u.uC, this.cam); gl.uniform1f(u.uD, this.drop); gl.uniform1f(u.uQ, this.hush);
      gl.uniform3fv(u.uInk, this.ink); gl.uniform3fv(u.uPaper, this.paper);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    };
    pass(this.scene, 0);
    if (this.mix) pass(this.prev, this.mix);                           // the last scene leaves in blocks
    else if (f[15] > .01) pass((this.scene + 1) % VIZ_SCENES.length, f[15] * .5);   // MORPH: half in the next one
  }
}
