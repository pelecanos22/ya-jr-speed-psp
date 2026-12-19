#!/usr/bin/env python3
"""Gera psp/src/tracks.h com a linha central de cada pista (mesmas formulas do jogo web)."""
import math, json, os
here = os.path.dirname(os.path.abspath(__file__))
TR = [  # c[3..8] do array tracks do index.html
 (1800.6,53.9,26,607.9,30.9,59.6),(1874.7,85,-88.8,679.1,-28.7,38.5),
 (1982,-36.6,-81,624.4,-34.3,54.4),(1838.5,82.8,-1.3,795.7,-4.8,43.2),
 (1893.7,-10.8,-37.2,598.6,47.2,41.7),(1730,5.7,-67.4,805.5,44.9,-8)]
HWX = [(37.6,33.7,4.9,2.5),(3.8,37.1,5.2,.9),(.3,29.1,5,2.5),(11.6,32.1,1.8,4.5),(13.8,24.8,5.7,2.3),(28.5,33.1,3.4,.3)]
SERRA = json.load(open(os.path.join(here,'serra.json')))
def formula(i,t):
    a=(t+.25)*2*math.pi; c=TR[i]; h=HWX[i]
    return (math.cos(a)*c[0]+math.sin(a*2)*c[1]+math.cos(a*3)*c[2]+math.sin(a*5+h[2])*h[0],
            math.sin(a)*c[3]+math.cos(a*2)*c[4]+math.sin(a*3)*c[5]+math.cos(a*7+h[3])*h[1])
def catmull(P,t):
    n=len(P); f=(t%1)*n; i=int(f); u=f-i
    p0,p1,p2,p3=P[(i-1)%n],P[i%n],P[(i+1)%n],P[(i+2)%n]
    return tuple(.5*((2*p1[k])+(-p0[k]+p2[k])*u+(2*p0[k]-5*p1[k]+4*p2[k]-p3[k])*u*u+(-p0[k]+3*p1[k]-3*p2[k]+p3[k])*u**3) for k in (0,1))
def dense(i,M=12000):
    return [formula(i,k/M) if i<6 else catmull(SERRA,k/M) for k in range(M)]
STEP=6.0
out=["/* GERADO por psp/tools/gen_tracks.py - nao editar */","#ifndef TRACKS_H","#define TRACKS_H",""]
cnt=[]
for i in range(7):
    d=dense(i); L=[0]
    for k in range(1,len(d)+1): L.append(L[-1]+math.dist(d[k%len(d)],d[k-1]))
    total=L[-1]; n=int(total/STEP); pts=[]; j=0
    for q in range(n):
        s=total*q/n
        while L[j+1]<s: j+=1
        u=(s-L[j])/(L[j+1]-L[j]); a=d[j]; b=d[(j+1)%len(d)]
        pts.append((a[0]+(b[0]-a[0])*u,a[1]+(b[1]-a[1])*u))
    cnt.append((n,total))
    out.append(f"static const float TRK{i}[{n*2}]={{"+",".join(f"{x:.1f}f,{z:.1f}f" for x,z in pts)+"};")
out.append("static const struct{const float*p;int n;float len;}TRACKDATA[7]={"+",".join(f"{{TRK{i},{cnt[i][0]},{cnt[i][1]:.1f}f}}" for i in range(7))+"};")
out.append("#endif")
open(os.path.join(here,'tracks.h'),'w').write("\n".join(out)+"\n")
print(cnt)
