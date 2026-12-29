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
uniform vec4 uL[16]; uniform vec3 uInk, uPaper; uniform float uMix; uniform sampler2D uTx;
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
HORIZON: `
/* HORIZON: K is the ground that gives way, S lightning, H rain, P moons that rise where their pitch is */
float horizon(vec2 p){
  float hz=-.1-.13*K; float v=0.;
  if(p.y>hz){
    float y=(p.y-hz);
    v=.34*exp(-y*3.4);
    for(int k=0;k<4;k++){ vec4 m=hit(3,k); if(m.x>9.) continue; float e=exp(-m.x*.55);
      vec2 c=vec2((h1(m.w*1.7)-.5)*1.1,hz+.16+.12*(m.z+1.)+.05*sat(m.x)); float R=.035+.055*m.y;
      float d=length(p-c)-R*(.6+.4*e);
      if(d<0.) v=step(.0,length(p-c-vec2(.4,.25)*R)-R*(.3+.62*(1.-e)))*1.; else if(d<.012) v=0.; }
    vec4 s=hit(1,0); float e=exp(-s.x*7.)*s.y;
    float bx=(h1(s.w*3.1)-.5)*1.2, yy=floor(p.y*22.);
    float zig=bx+(h1(yy+s.w)-.5)*.16; float w=.004+.05*e;
    if(e>.04 && abs(p.x-zig)<w) v=1.;
    if(e>.04 && abs(p.x-bx)<.3*e && h2(vec2(floor(p.x*46.),yy))>.72) v=1.;
    vec2 g=vec2(p.x*34.+p.y*6.,p.y*5.+B*3.); vec2 id=floor(g), f=fract(g);
    if(H>.03 && h2(id+n(2))<.10+.55*H && abs(f.x-.5)<.09 && f.y<.25+.6*H) v=1.;
  } else {
    float z=.09/(hz-p.y+.012);
    float w=sin(z*9.-B*TAU*.25+sin(p.x*z*8.)*.6);
    float open=sat((hz-p.y)*2.6);
    v=step(w,.15-.9*open+1.1*K*(1.-open));
    for(int k=0;k<4;k++){ vec4 m=hit(3,k); if(m.x>9.) continue;
      float x=(h1(m.w*1.7)-.5)*1.1; if(abs(p.x-x+.02*sin(z*20.+B*4.))<(.03+.05*m.y)*exp(-m.x*.6)) v=1.-v; }
  }
  return v; }`,
ABYSS: `
/* ABYSS: frames that fall without end. K throws a heavy one, S turns the shaft, H dashes them, P drops a splinter */
float abyss(vec2 p){
  vec4 s=hit(1,0); float turn=(s.w-1.+1.-exp(-s.x*9.))*TAU/8.;
  float sq=.5+.5*cos(turn*4.);
  vec2 q=rot(turn*.5+B*.02)*p; float r=mix(length(q)*.86,max(abs(q.x),abs(q.y)),.35+.65*sq)+1e-4;
  float l=log(r)*2.2+B*.25, f=fract(l), id=floor(l);
  float a=atan(q.x,q.y)/TAU;
  float v=step(f,.16+.10*K);
  float dash=step(.5,fract(a*(24.+8.*mod(id,3.))+id*.25+n(2)*.5));
  v*=mix(1.,dash,step(.02,H)*step(mod(id+n(2),2.),.5));
  if(H>.02 && f>.5 && f<.5+.22*H) v=max(v,dash);
  for(int k=0;k<4;k++){ vec4 m=hit(0,k); float R=1.05*exp(-m.x*1.9); float w=R*(.05+.16*m.y*exp(-m.x*2.));
    if(R>.015 && m.x<4.){ if(abs(r-R)<w) v=1.; else if(abs(r-R)<w*1.5) v=0.; } }
  for(int k=0;k<4;k++){ vec4 m=hit(3,k); float R=.62*exp(-m.x*1.2); if(m.x>4.) continue;
    float an=m.z*2.+m.w*2.39996+m.x*.7; vec2 c=vec2(sin(an),cos(an))*R; float d=tri(rot(an+m.x*3.)*(p-c),.05+.24*R);
    if(d<.012) v=0.; if(d<0.) v=1.; }
  v*=smoothstep(.0,.07,r);
  return v; }`,
LOOM: `
/* LOOM: the pattern itself as cloth. Sixteen threads across, K S H P down; a note weaves its cell anew */
float loom(vec2 p){
  vec2 full=p*uR.y; vec2 asp=uR/min(uR.x,uR.y); vec2 u=p/asp+.5;
  float cols=asp.x>asp.y?16.:8.; float rows=32./cols*2.;
  if(u.x<0.||u.x>1.||u.y<0.||u.y>1.) return 0.;
  vec2 g=vec2(u.x*cols,(1.-u.y)*rows), id=floor(g), f=fract(g)-.5;
  float half_=cols<16.?mod(id.y,2.):0.; float t=cols<16.?floor(id.y/2.):id.y;
  float st=mod(id.x+half_*8.,16.); vec4 c=vec4(0.);
  for(int i=0;i<16;i++) if(float(i)==st) c=uL[i];
  float e=t<.5?c.x:t<1.5?c.y:t<2.5?c.z:c.w;
  float cur=step(abs(st-ST),.5), seed=h2(id+floor((t<.5?uN.x:t<1.5?uN.y:t<2.5?uN.z:uN.w)*cur)+PAT*3.);
  float k=e; vec2 q=f; float a=floor(seed*4.)*TAU/4.; q=rot(a)*q;
  float asp2=(uR.x/cols)/(uR.y/rows);
  float v;
  if(t<.5){ float d=min(length(q+.5),length(q-.5)); v=step(abs(d-.5),.05+.3*k); }
  else if(t<1.5){ v=step(fract((q.x+q.y)*2.+.25*0.+k),.12+.7*k); }
  else if(t<2.5){ vec2 z=fract(f*(k>.03?4.:2.))-.5; v=step(length(z*vec2(asp2,1.)),.07+.38*k); }
  else { v=step(abs(fract(q.x*3.+B*.25*step(.03,k))-.5),.06+.36*k); }
  if(cur>.5){ vec2 b=abs(f); if(max(b.x*min(asp2,1.),b.y)>.46*1.||b.x>.47) v=1.; }
  return v; }`,
WAVES: `
/* WAVES: four stones in one pond. Every note is a ring; where they meet they add or cancel */
float waves(vec2 p){
  float v=0.;
  for(int t=0;t<4;t++) for(int k=0;k<4;k++){ vec4 m=hit(t,k); if(m.x>5.) continue;
    float ft=float(t); vec2 c;
    if(t==0) c=vec2(0.); else if(t==1) c=vec2(mod(m.w,2.)*.7-.35,.0);
    else if(t==2) c=vec2((h1(m.w)-.5)*.9,.34); else c=vec2(m.z*.5,-.3);
    float d=length(p-c), sp=t==0?.55:t==1?.75:t==2?.9:.5, fr=t==0?26.:t==1?46.:t==2?120.:62.+24.*m.z;
    float w=t==0?.34:t==1?.2:t==2?.07:.22; float x=d-m.x*sp;
    float en=exp(-x*x/(w*w))*exp(-m.x*(t==0?.8:1.3))*m.y*(t==0?1.3:t==2?.45:1.);
    v+=sin(x*fr)*en; }
  float base=sin(length(p)*40.-B*TAU*.125)*.10;
  v+=base;
  return sat(.5+v*1.5-.42*(1.-sat(abs(v)*6.))); }`,
CELLS: `
/* CELLS: four organisms in one dish. K the big one breathes, S splits, H is the skin that bristles, P the nucleus */
float cells(vec2 p){
  float a=atan(p.x,p.y);
  float bris=H*.035*sin(a*46.+n(2)*2.)+.012*sin(a*5.+B*.7);
  vec2 q=p*(1.+bris*2.);
  float s1=.06+.24*S; float an=n(1)*2.39996;
  vec2 sp=vec2(sin(an),cos(an))*s1;
  float f=0.; f+=.026*(1.+1.5*K)/(dot(q,q)+.004);
  f+=.010/(dot(q-sp,q-sp)+.002); f+=.010/(dot(q+sp,q+sp)+.002);
  for(int k=0;k<4;k++){ vec4 m=hit(3,k); if(m.x>5.) continue; float b=m.w*1.7+m.z*2.; float R=.12+.2*sat(m.x*.6);
    vec2 c=vec2(sin(b+B*.1),cos(b+B*.1))*R; f+=.007*exp(-m.x*.5)*(1.+m.y)/(dot(q-c,q-c)+.0015); }
  float lv=log(f)*2.6;
  float v=0.;
  if(f>.62) { v=step(.30,abs(fract(lv-B*.125)-.5)*1.+.10*K); if(f>4.5) v=1.; }
  else if(f>.52) v=1.;
  else { vec2 g=floor(p*26.); v=.10*step(.93-.2*H,h2(g+floor(n(2))))*8.*step(length(fract(p*26.)-.5),.16+.25*H); }
  vec4 m=hit(3,0); float ns=.02+.045*P; if(length(p-vec2(m.z*.05,0.))<ns+.014) v=0.; if(length(p-vec2(m.z*.05,0.))<ns) v=1.;
  return v; }`,
};
const VIZ_SCENES = Object.keys(VIZ_GLSL);
const VIZ_MAIN = `
float bayer(vec2 c){ float v=0.,w=.25; for(int i=0;i<3;i++){ vec2 b=mod(c,2.); v+=w*(b.x<.5?(b.y<.5?0.:3.):(b.y<.5?2.:1.)); c=floor(c/2.); w*=.25; } return v+.008; }
void main(){
  vec2 c=floor(gl_FragCoord.xy/uPx); vec2 R=floor(uR/uPx); float m=min(R.x,R.y); vec2 p=(c+.5-R*.5)/m;
  vec2 o=p;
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
    for (const n of ["uR", "uPx", "B", "ST", "PAT", "T", "uE", "uN", "uH", "F", "uL", "uInk", "uPaper", "uMix"]) u[n] = gl.getUniformLocation(pr, n);
    return this.pr[name] = u;
  }
  colours(ink, paper) { this.ink = ink; this.paper = paper; }          // [r, g, b] 0..1
  hit(t, level, note) {                                                // track 0..3, level 0..1, MIDI note
    const h = this.hits;
    for (let k = 3; k > 0; k--) h[t * 4 + k] = h[t * 4 + k - 1];
    h[t * 4] = [0, Math.max(.25, level), Math.max(-1, Math.min(1, (note - 60) / 24)), ++this.count[t] % 256];
    this.cells[this.step][t] = Math.max(.35, level);
  }
  message(m) {                                                         // the FM-1's F0 7D 'F' 'V' 02 ..; true: it was one
    if (m.length !== 26 || m[0] !== 0xF0 || m[1] !== 0x7D || m[2] !== 0x46 || m[3] !== 0x56 || m[4] !== 2) return false;
    this.playing = !!m[5];
    if (m[6] !== this.pattern) { this.pattern = m[6]; if (this.auto) this.show(this.pattern % VIZ_SCENES.length); }
    this.bpm = m[7] | m[8] << 7; this.step = m[9] & 15;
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
      gl.uniform3fv(u.uInk, this.ink); gl.uniform3fv(u.uPaper, this.paper);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    };
    pass(this.scene, 0);
    if (this.mix) pass(this.prev, this.mix);                           // the last scene leaves in blocks
    else if (f[15] > .01) pass((this.scene + 1) % VIZ_SCENES.length, f[15] * .5);   // MORPH: half in the next one
  }
}
