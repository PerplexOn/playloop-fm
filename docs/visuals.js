/* PlayLoop FM: the viewer page's visuals. The FM-1 says what plays (F0 7D 'F' 'V' 02, app/pl_seq.c seq_viz); each scene
 * gives K, S, H and P a part of its own, and the punch-ins bend the picture as they bend the sound. Two inks, the
 * FM-1's own, and hard pixels. WebGL 1. GPL-3.0-only.
 *
 * A scene is one GLSL function, float name(vec2 p): p from the middle, the short side -.5 to .5, y up; it returns the ink,
 * 0 to 1 (between: dithered). What it can read:
 *   K S H P      0..1  each track's last note, falling
 *   n(t)         how many notes track t (0..3) has played; pit(t) its last pitch, -1..1; lev(t) its level
 *   hit(t, k)    the k-th last note of track t (k 0..3): x seconds ago, y level, z pitch -1..1, w its number
 *   B            the beat, running with the tempo (HALF slows it, REVERSE turns it)
 *   ST           the sixteenth, 0..15; PAT the pattern */
"use strict";
const VIZ_SCENES = ["MASS", "HORIZON", "ABYSS", "LOOM", "WAVES", "CELLS"];
const VIZ_FX = { REP: 0, ROLL: 1, HALF: 2, SKIP: 3, REV: 4, TAPE: 5, ECHO: 6, SPEW: 7, FILTER: 8, SWEEP: 9, CRUSH: 10, FUZZ: 11,
  RING: 12, FM: 13, PITCH: 14, MORPH: 15, MUTE: 16, GATE: 17, CLIMB: 18 };
const VIZ_FS = `
precision highp float;
uniform vec2 uR; uniform float uPx, B, ST, PAT, T; uniform vec4 uE, uN; uniform vec4 uH[16]; uniform float F[19];
uniform vec4 uL[16]; uniform vec3 uInk, uPaper; uniform float uA, uB, uMix;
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
  return mix(mix(h2(i),h2(i+vec2(1,0)),f.x),mix(h2(i+vec2(0,1)),h2(i+vec2(1,1)),f.x),f.y); }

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
  return v; }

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
  return v; }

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
  return v; }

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
  return v; }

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
  return sat(.5+v*1.5-.42*(1.-sat(abs(v)*6.))); }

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
  return v; }

float scene(float id, vec2 p){
  if(id<.5) return mass(p); if(id<1.5) return horizon(p); if(id<2.5) return abyss(p);
  if(id<3.5) return loom(p); if(id<4.5) return waves(p); return cells(p); }
float look(vec2 p){ float a=scene(uA,p); if(uMix>.001){ float m=step(h2(floor(p*28.)),uMix); if(m>.5) a=scene(uB,p); } return a; }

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
  float v=look(p);
  if(F[6]>.01) for(int i=1;i<3;i++){ float k=float(i); v=max(v,look(p*(1.+.16*k)+vec2(.05*k,0.))*F[6]*(.62-.2*k)); }   /* ECHO: ghosts */
  if(F[8]>.01){ float b=(look(p+vec2(.02,0.))+look(p-vec2(.02,0.))+look(p+vec2(0.,.02))+look(p-vec2(0.,.02)))*.25; v=mix(v,b*.55,F[8]); }  /* FILTER: dull */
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
    this.ink = [1, 1, 1]; this.paper = [0, 0, 0]; this.maxPx = 300; this.slow = 0;
    this.build();
    canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); this.u = null; });
    canvas.addEventListener("webglcontextrestored", () => this.build());
  }
  build() {
    const gl = this.gl, sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s);
      if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
    const pr = gl.createProgram();
    gl.attachShader(pr, sh(gl.VERTEX_SHADER, "attribute vec2 a; void main(){ gl_Position=vec4(a,0.,1.); }"));
    gl.attachShader(pr, sh(gl.FRAGMENT_SHADER, VIZ_FS));
    gl.linkProgram(pr);
    if (!gl.getProgramParameter(pr, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(pr));
    gl.useProgram(pr);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    const a = gl.getAttribLocation(pr, "a"); gl.enableVertexAttribArray(a); gl.vertexAttribPointer(a, 2, gl.FLOAT, false, 0, 0);
    this.u = {}; for (const n of ["uR", "uPx", "B", "ST", "PAT", "T", "uE", "uN", "uH", "F", "uL", "uInk", "uPaper", "uA", "uB", "uMix"]) this.u[n] = gl.getUniformLocation(pr, n);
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
    const gl = this.gl, u = this.u, dt = Math.min(.1, Math.max(0, (now - (this.at || now)) / 1000)); this.at = now;
    if (!u) return;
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
    /* one ink pixel is one canvas pixel: the browser scales it up sharp */
    const px = Math.max(1, Math.round(Math.min(cssW, cssH) / this.maxPx * 2) / 2), w = Math.max(8, Math.round(cssW / px)), hh = Math.max(8, Math.round(cssH / px));
    if (this.cv.width !== w || this.cv.height !== hh) { this.cv.width = w; this.cv.height = hh; }
    gl.viewport(0, 0, w, hh);
    gl.uniform2f(u.uR, w, hh); gl.uniform1f(u.uPx, 1);
    gl.uniform1f(u.B, this.beat); gl.uniform1f(u.T, this.t); gl.uniform1f(u.ST, this.step); gl.uniform1f(u.PAT, this.pattern);
    const tau = [4.2, 5.5, 13, 3], e = [0, 1, 2, 3].map((t) => { const h = this.hits[t * 4]; return h[1] * Math.exp(-h[0] * tau[t]); });
    gl.uniform4fv(u.uE, e); gl.uniform4fv(u.uN, this.count.map((c) => c % 256));
    gl.uniform4fv(u.uH, this.hits.flat()); gl.uniform4fv(u.uL, this.cells.flat()); gl.uniform1fv(u.F, f);
    gl.uniform3fv(u.uInk, this.ink); gl.uniform3fv(u.uPaper, this.paper);
    const mo = f[15] > .01 && !this.mix;                              // MORPH: half in the next scene
    gl.uniform1f(u.uA, this.scene); gl.uniform1f(u.uB, mo ? (this.scene + 1) % VIZ_SCENES.length : this.prev); gl.uniform1f(u.uMix, mo ? f[15] * .5 : this.mix);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
  }
}
