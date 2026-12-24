# 从参考图抠出每个数字 -> 透明PNG + Arduino头文件 digits_assets.h
# 用法: 在 tools 目录下运行  python gen_assets.py
import numpy as np, os
from PIL import Image
from scipy import ndimage as nd

SRC='reference.png'
OUT='..'
a=np.array(Image.open(SRC).convert('RGB')).astype(np.float64)
BG=np.array([1,14,36.])
CX,CY=512.0,505.5
S=238.0/503.0
SC=240.0
d=np.abs(a-BG).max(2)
lab,n=nd.label(d>30)

BIG={'12':[7,6],'1':[8],'2':[19],'3':[25],'4':[33],'5':[38],'6':[40],'7':[39],'8':[32],'9':[24],'10':[18,17],'11':[9,10]}
SMALL={'0':[2],'3':[3],'6':[11],'9':[14],'12':[20,21],'15':[27,28],'18':[31],'21':[36,37],'24':[42,43],'27':[45,47],
       '30':[48],'33':[44,46],'36':[41],'39':[34,35],'42':[29,30],'45':[26],'48':[22],'51':[15,16],'54':[12],'57':[4,5]}
FONT={'0':[17],'1':[8],'2':[19],'3':[25],'4':[33],'5':[38],'6':[40],'7':[39],'8':[32],'9':[24]}
POS_OVERRIDE={('big','2'):(375,126)}   # 参考图中大数字2偏离60°, 修正

def item_alpha(comps):
    m=np.isin(lab,comps)
    md=nd.binary_dilation(m,iterations=4)
    core=a[m]; L=core.sum(1); fg=np.median(core[L>np.percentile(L,40)],0)
    v=fg-BG
    al=np.clip(((a-BG)@v)/(v@v),0,1)*md
    al=np.clip((al-0.05)/0.95,0,1)
    ys,xs=np.nonzero(al>0)
    return al,fg,(xs.min(),ys.min(),xs.max()+1,ys.max()+1)

def to_screen(al,box,pad=1):
    x0,y0,x1,y1=box
    ox=int(np.floor(SC+(x0-CX)*S))-pad; oy=int(np.floor(SC+(y0-CY)*S))-pad
    W=int(np.ceil(SC+(x1-CX)*S))+pad-ox; H=int(np.ceil(SC+(y1-CY)*S))+pad-oy
    X0=CX+(ox-SC)/S; Y0=CY+(oy-SC)/S; X1=CX+(ox+W-SC)/S; Y1=CY+(oy+H-SC)/S
    r=np.array(Image.fromarray(al.astype(np.float32),'F').resize((W,H),Image.BOX,box=(X0,Y0,X1,Y1)))
    return np.clip(r,0,1),ox,oy

def circles_for(al8,big):
    H,W=al8.shape
    if not big:
        ys,xs=np.nonzero(al8>0.35)
        x0,x1,y0,y1=xs.min(),xs.max()+1,ys.min(),ys.max()+1
        w=x1-x0; h=y1-y0; r=h/2*0.92
        k=max(1,int(np.ceil((w-2*r)/(r*1.2)))+1)
        cx=np.linspace(x0+r,x1-r,k) if k>1 else [(x0+x1)/2]
        return [(c,(y0+y1)/2,r) for c in cx]
    up=4
    m=np.array(Image.fromarray(al8.astype(np.float32),'F').resize((W*up,H*up),Image.BILINEAR))>0.5
    dt=nd.distance_transform_edt(m)
    unc=m.copy(); tot=m.sum(); res=[]
    yy,xx=np.mgrid[0:H*up,0:W*up]
    while unc.sum()>0.025*tot and len(res)<22:
        cand=np.argwhere(unc & (dt>=2.0*up))
        if len(cand)==0: break
        best=None;bs=-1
        idx=cand[np.random.RandomState(1).choice(len(cand),min(400,len(cand)),replace=False)]
        for (y,x) in idx:
            r=dt[y,x]*1.15
            sl=(slice(max(0,int(y-r)),int(y+r)+1),slice(max(0,int(x-r)),int(x+r)+1))
            sc=(unc[sl] & (((yy[sl]-y)**2+(xx[sl]-x)**2)<=r*r)).sum()
            if sc>bs: bs=sc;best=(y,x,r)
        y,x,r=best
        unc&=~(((yy-y)**2+(xx-x)**2)<=r*r)
        res.append(((x+0.5)/up,(y+0.5)/up,r/up+0.4))
    return res

os.makedirs(f'{OUT}/digits_png/original',exist_ok=True)
os.makedirs(f'{OUT}/digits_png/screen480',exist_ok=True)
items=[]
def process(name,comps,big,prefix):
    al,fg,box=item_alpha(comps)
    x0,y0,x1,y1=box
    rgba=np.zeros((y1-y0,x1-x0,4),np.uint8); rgba[...,:3]=fg.round(); rgba[...,3]=(al[y0:y1,x0:x1]*255).round()
    Image.fromarray(rgba,'RGBA').save(f'{OUT}/digits_png/original/{prefix}_{name}.png')
    r,ox,oy=to_screen(al,box)
    a8=(r*255).round().astype(np.uint8)
    ys,xs=np.nonzero(a8>0)
    a8=a8[ys.min():ys.max()+1,xs.min():xs.max()+1]; ox+=xs.min(); oy+=ys.min()
    if (prefix,name) in POS_OVERRIDE: ox,oy=POS_OVERRIDE[(prefix,name)]
    rgba=np.zeros(a8.shape+(4,),np.uint8); rgba[...,:3]=fg.round(); rgba[...,3]=a8
    Image.fromarray(rgba,'RGBA').save(f'{OUT}/digits_png/screen480/{prefix}_{name}.png')
    w=a8.astype(float)/255; H,W=a8.shape
    yy,xx=np.mgrid[0:H,0:W]+0.5
    m=w.sum(); cx=(w*xx).sum()/m; cy=(w*yy).sum()/m
    I=(w*((xx-cx)**2+(yy-cy)**2)).sum()
    circ=circles_for(w,big)
    return dict(name=name,big=big,fg=[int(c) for c in fg.round()],a8=a8,ox=int(ox),oy=int(oy),W=W,H=H,cx=cx,cy=cy,mass=m,I=I,
                circles=[(c[0]-cx,c[1]-cy,c[2]) for c in circ])

for k,v in BIG.items(): items.append(process(k,v,True,'big'))
for k,v in SMALL.items(): items.append(process(k,v,False,'small'))
font=[]
for k,v in FONT.items():
    al,fg,box=item_alpha(v); r,ox,oy=to_screen(al,box)
    a8=(r*255).round().astype(np.uint8); ys,xs=np.nonzero(a8>0); font.append((k,a8[ys.min():ys.max()+1,xs.min():xs.max()+1]))

def rgb565(c): r,g,b=c; return ((r>>3)<<11)|((g>>2)<<5)|(b>>3)
L=['// 自动生成 (tools/gen_assets.py): 由参考图逐个抠出的数字 (alpha 抗锯齿蒙版), 请勿手改\n#pragma once\n#include <stdint.h>\n',
   'struct GCircle { float x, y, r; };',
   'struct Glyph {\n  const char* name; uint8_t big; uint16_t color; uint8_t r8,g8,b8;\n  int16_t w, h; int16_t ox, oy;\n  float cx, cy;\n  float mass, inertia;\n  uint8_t ncirc; const GCircle* circ; const uint8_t* alpha;\n};\n']
for i,it in enumerate(items):
    flat=it['a8'].flatten()
    L.append(f'static const uint8_t GA{i}[{len(flat)}] = {{ // {"big" if it["big"] else "small"} {it["name"]}')
    for j in range(0,len(flat),32): L.append('  '+','.join(str(x) for x in flat[j:j+32])+',')
    L.append('};')
    L.append(f'static const GCircle GC{i}[] = {{'+', '.join(f'{{{c[0]:.2f}f,{c[1]:.2f}f,{c[2]:.2f}f}}' for c in it['circles'])+'};')
L.append(f'\n#define GLYPH_COUNT {len(items)}')
L.append('static const Glyph GLYPHS[GLYPH_COUNT] = {')
for i,it in enumerate(items):
    c=it['fg']
    L.append(f'  {{"{it["name"]}", {1 if it["big"] else 0}, 0x{rgb565(c):04X}, {c[0]},{c[1]},{c[2]}, {it["W"]},{it["H"]}, {it["ox"]},{it["oy"]}, {it["cx"]:.3f}f,{it["cy"]:.3f}f, {it["mass"]:.1f}f,{it["I"]:.1f}f, {len(it["circles"])}, GC{i}, GA{i} }},')
L.append('};\n')
for k,a8 in font:
    flat=a8.flatten()
    L.append(f'static const uint8_t FA{k}[{len(flat)}] = {{')
    for j in range(0,len(flat),32): L.append('  '+','.join(str(x) for x in flat[j:j+32])+',')
    L.append('};')
L.append('struct FontGlyph { int16_t w,h; const uint8_t* a; };')
L.append('static const FontGlyph UIFONT[10] = {'+', '.join(f'{{{a8.shape[1]},{a8.shape[0]},FA{k}}}' for k,a8 in font)+'};')
open(f'{OUT}/GravityClock/digits_assets.h','w').write('\n'.join(L)+'\n')
print(len(items),'items', [(it['name'],it['ox'],it['oy'],len(it['circles'])) for it in items[:3]])
